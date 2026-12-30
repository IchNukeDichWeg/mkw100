// mkw100: see rivals.h.

#include "hle/rivals.h"

#include "hle/mixed_karts.h"
#include "hle/netplay.h"
#include "local_vs.h"
#include "runtime_config.h"
#include "runtime_log.h"
#include "teams.h"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cstdint>
#include <mutex>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

constexpr int kRivalAny = -1;
constexpr int kRivalLight = -2, kRivalHeavy = -4;  // any character of a weight: -2 - its class (kRivalClass)
constexpr uint32_t kRivalKinds = 12;      // in one mix
constexpr uint32_t kRivalShare = 10240;   // the biggest

constexpr std::array<const char*, 24> kRivalCharacters{{"Mario", "Baby Peach", "Waluigi", "Bowser", "Baby Daisy", "Dry Bones", "Baby Mario",
    "Luigi", "Toad", "Donkey Kong", "Yoshi", "Wario", "Baby Luigi", "Toadette", "Koopa Troopa", "Daisy", "Peach", "Birdo", "Diddy Kong",
    "King Boo", "Bowser Jr.", "Dry Bowser", "Funky Kong", "Rosalina"}};
// 0 small, 1 medium, 2 large. A vehicle is for the class its id gives divided by 3 as the rest.
constexpr std::array<int, 24> kRivalClass{{1, 0, 2, 2, 0, 0, 0, 1, 0, 2, 1, 2, 0, 0, 0, 1, 1, 1, 1, 2, 1, 2, 2, 2}};
// The American names, and in brackets the PAL ones where they differ.
constexpr std::array<const char*, 36> kRivalVehicles{{"Standard Kart S", "Standard Kart M", "Standard Kart L", "Booster Seat (Baby Booster)", "Classic Dragster (Nostalgia 1)", "Offroader",
    "Mini Beast (Concerto)", "Wild Wing", "Flame Flyer", "Cheep Charger", "Super Blooper (Turbo Blooper)", "Piranha Prowler",
    "Tiny Titan (Rally Romper)", "Daytripper (Royal Racer)", "Jetsetter (Aero Glider)", "Blue Falcon", "Sprinter (B Dasher Mk. 2)",
    "Honeycoupe (Dragonetti)", "Standard Bike S", "Standard Bike M", "Standard Bike L", "Bullet Bike", "Mach Bike",
    "Flame Runner (Bowser Bike)", "Bit Bike (Nanobike)", "Sugarscoot (Bon Bon)", "Wario Bike", "Quacker", "Zip Zip (Rapide)",
    "Shooting Star (Twinkle Star)", "Magikruiser", "Sneakster (Nitrocycle)", "Spear (Torpedo)", "Jet Bubble (Bubble Bike)",
    "Dolphin Dasher", "Phantom"}};

constexpr std::array<const char*, 3> kRivalWeights{{"light", "medium", "heavy"}};
constexpr std::array<const char*, 3> kRivalAnyOf{{"Any light one", "Any medium one", "Any heavy one"}};
// The order in which kinds get a team colour of their own: red, blue, yellow, green, orange, and the rest as in teams.cpp.
constexpr std::array<uint32_t, Teams::kMaxTeams> kRivalTeamOrder{{0, 4, 2, 3, 1, 5, 6, 7, 8, 9, 10, 11}};
struct RivalKind { int character = kRivalAny, vehicle = kRivalAny; uint32_t share = 1, team = Teams::kNoTeam; };
struct RivalMix { std::vector<RivalKind> kinds; bool together = false; };

bool RivalsAreTeams(const RivalMix& mix) {  // two colours at least
    for (const RivalKind& kind : mix.kinds) if (kind.team < Teams::kMaxTeams && kind.team != mix.kinds.front().team) return true;
    return false;
}
// Every kind without a colour gets the next free one.
void RivalsGiveTeams(RivalMix& mix) {
    for (RivalKind& kind : mix.kinds) {
        if (kind.team < Teams::kMaxTeams) continue;
        for (const uint32_t colour : kRivalTeamOrder) {
            if (std::any_of(mix.kinds.begin(), mix.kinds.end(), [&](const RivalKind& k) { return k.team == colour; })) continue;
            kind.team = colour;
            break;
        }
        if (kind.team >= Teams::kMaxTeams) kind.team = 0;
    }
}

bool RivalFits(int character, int vehicle) {
    if (character == kRivalAny || vehicle == kRivalAny) return true;
    return (character <= kRivalLight ? kRivalLight - character : kRivalClass[size_t(character)]) == vehicle % 3;
}

// Nothing if `text` is no mix. `anyVehicle`: also characters in vehicles of another class (--race-any-vehicle).
std::optional<RivalMix> RivalsRead(std::string_view text, bool anyVehicle = false) {
    RivalMix mix;
    bool teams = false;
    const auto number = [](std::string_view part, int most, int& value) {
        const auto [end, ec] = std::from_chars(part.data(), part.data() + part.size(), value);
        return !part.empty() && ec == std::errc{} && end == part.data() + part.size() && value >= 0 && value <= most;
    };
    while (!text.empty()) {
        const std::string_view one = text.substr(0, text.find(','));
        text.remove_prefix(std::min(text.size(), one.size() + 1));
        if (one == "together") { mix.together = true; continue; }
        if (one == "teams") { teams = true; continue; }
        const size_t first = one.find(':'), second = first == std::string_view::npos ? first : one.find(':', first + 1);
        if (second == std::string_view::npos) return std::nullopt;
        const std::string_view character = one.substr(0, first), vehicle = one.substr(first + 1, second - first - 1);
        std::string_view many = one.substr(second + 1);
        RivalKind kind;
        int share = 0;
        if (const size_t third = many.find(':'); third != std::string_view::npos) {
            int team = 0;
            if (!number(many.substr(third + 1), int(Teams::kMaxTeams), team) || team == 0) return std::nullopt;
            kind.team = uint32_t(team - 1);
            many = many.substr(0, third);
            teams = true;
        }
        const auto weight = std::find(kRivalWeights.begin(), kRivalWeights.end(), character);
        if (weight != kRivalWeights.end()) kind.character = kRivalLight - int(weight - kRivalWeights.begin());
        else if (character != "any" && !number(character, int(kRivalCharacters.size()) - 1, kind.character)) return std::nullopt;
        if (vehicle != "any" && !number(vehicle, int(kRivalVehicles.size()) - 1, kind.vehicle)) return std::nullopt;
        if (!number(many, int(kRivalShare), share) || share == 0 || (!anyVehicle && !RivalFits(kind.character, kind.vehicle))) return std::nullopt;
        kind.share = uint32_t(share);
        if (mix.kinds.size() == kRivalKinds) return std::nullopt;
        mix.kinds.push_back(kind);
    }
    if (teams) RivalsGiveTeams(mix);
    return mix;
}

std::string RivalsWrite(const RivalMix& mix) {
    std::string text;
    const auto id = [](int value) { return value <= kRivalLight ? std::string(kRivalWeights[size_t(kRivalLight - value)]) : value == kRivalAny ? std::string("any") : std::to_string(value); };
    for (const RivalKind& kind : mix.kinds) {
        text += (text.empty() ? "" : ",") + id(kind.character) + ":" + id(kind.vehicle) + ":" + std::to_string(kind.share);
        if (kind.team < Teams::kMaxTeams) text += ":" + std::to_string(kind.team + 1);
    }
    if (mix.together && !text.empty()) text += ",together";
    return text;
}

RivalMix g_rivalsRun;  // --race-rivals
std::mutex g_rivalsMutex;
RivalMix& RivalsSetting() {  // g_rivalsMutex held
    static RivalMix mix = RivalsRead(RuntimeConfigFile::Get().localVsRivals.value_or("")).value_or(RivalMix{});
    return mix;
}

// How many of `racers` each kind gets: its share, and what rounding leaves over to those it cut the most from.
std::vector<uint32_t> RivalsCount(const RivalMix& mix, uint32_t racers) {
    uint64_t all = 0;
    for (const RivalKind& kind : mix.kinds) all += kind.share;
    std::vector<uint32_t> many(mix.kinds.size(), 0);
    if (all == 0) return many;
    std::vector<std::pair<uint64_t, size_t>> cut;
    uint32_t given = 0;
    for (size_t i = 0; i < many.size(); ++i) {
        const uint64_t exact = uint64_t(mix.kinds[i].share) * racers;
        many[i] = uint32_t(exact / all);
        given += many[i];
        cut.push_back({exact % all, i});
    }
    std::stable_sort(cut.begin(), cut.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (size_t k = 0; given < racers; ++k, ++given) ++many[cut[k % cut.size()].second];
    return many;
}

uint32_t RivalsTeamOf(const RivalMix& mix, uint32_t player, uint32_t character) {
    const uint32_t wanted = Teams::PlayerColour(player);
    for (const RivalKind& kind : mix.kinds) if (kind.team == wanted) return wanted;
    for (const RivalKind& kind : mix.kinds) if (kind.character == int(character)) return kind.team;
    for (const RivalKind& kind : mix.kinds) if (character < kRivalClass.size() && kind.character == kRivalLight - kRivalClass[character]) return kind.team;
    return mix.kinds.front().team;
}
// The same for teams: the shares are those of the whole field, and a player takes a place in their own team.
std::vector<uint32_t> RivalsCountTeams(const RivalMix& mix, uint32_t racers, const std::vector<uint8_t>& players) {
    std::vector<uint32_t> many = RivalsCount(mix, racers + uint32_t(players.size()));
    for (const uint8_t team : players) {
        size_t from = many.size();
        for (size_t i = 0; i < many.size(); ++i) if (mix.kinds[i].team == team && many[i] != 0 && (from == many.size() || many[i] > many[from])) from = i;
        if (from == many.size()) from = size_t(std::max_element(many.begin(), many.end()) - many.begin());
        if (many[from] != 0) --many[from];
    }
    return many;
}

std::string RivalsName(const RivalKind& kind) {
    if (kind.character <= kRivalLight) {
        return std::string("any ") + kRivalWeights[size_t(kRivalLight - kind.character)] + " one" + (kind.vehicle == kRivalAny ? "" : std::string(" on ") + kRivalVehicles[size_t(kind.vehicle)]);
    }
    if (kind.character == kRivalAny) return kind.vehicle == kRivalAny ? "anybody" : std::string("anybody on ") + kRivalVehicles[size_t(kind.vehicle)];
    return std::string(kRivalCharacters[size_t(kind.character)]) + (kind.vehicle == kRivalAny ? "" : std::string(" on ") + kRivalVehicles[size_t(kind.vehicle)]);
}

std::string RivalsSay(const RivalMix& mix, const std::vector<uint32_t>& many) {
    std::string text;
    for (size_t i = 0; i < many.size(); ++i) text += (text.empty() ? "" : ", ") + std::to_string(many[i]) + " " + RivalsName(mix.kinds[i]) + (mix.kinds[i].team < Teams::kMaxTeams ? std::string(" (") + Teams::ColourByIndex(mix.kinds[i].team).name + ")" : "");
    return text;
}

std::vector<uint8_t> g_rivalsTeams;  // of the last deal: a colour for each racer of the field, the players first; empty: no teams

std::vector<uint8_t> RivalsPlayers(const RivalMix& mix, const std::vector<uint32_t>& characters) {
    std::vector<uint8_t> teams;
    for (uint32_t p = 0; p < characters.size(); ++p) teams.push_back(uint8_t(RivalsTeamOf(mix, p, characters[p])));
    return teams;
}

std::vector<Rivals::Pick> RivalsDeal(const RivalMix& mix, uint32_t racers, uint32_t seed, const std::vector<uint32_t>& players, bool anyVehicle = false) {
    std::vector<Rivals::Pick> picks;
    g_rivalsTeams.clear();
    if (mix.kinds.empty() || racers == 0) return picks;
    const bool teams = RivalsAreTeams(mix);
    if (teams) g_rivalsTeams = RivalsPlayers(mix, players);
    const std::vector<uint32_t> many = teams ? RivalsCountTeams(mix, racers, g_rivalsTeams) : RivalsCount(mix, racers);
    std::vector<uint32_t> given(many.size(), 0);
    std::vector<std::vector<uint32_t>> who(many.size());  // the characters of each kind, in turn
    std::mt19937 random(seed);
    for (size_t i = 0; i < many.size(); ++i) {
        for (uint32_t c = 0; c < kRivalCharacters.size(); ++c) {
            if ((mix.kinds[i].character == kRivalAny || mix.kinds[i].character == int(c) || mix.kinds[i].character == kRivalLight - kRivalClass[c]) && (anyVehicle || RivalFits(int(c), mix.kinds[i].vehicle))) who[i].push_back(c);
        }
        if (seed != 0) std::shuffle(who[i].begin(), who[i].end(), random);
    }
    const uint32_t shift = seed == 0 ? 0 : random() % 12;
    std::vector<size_t> order;  // the kind of each racer, all over the grid at random
    for (size_t i = 0; i < many.size(); ++i) order.insert(order.end(), many[i], i);
    if (!mix.together) std::shuffle(order.begin(), order.end(), random);
    picks.reserve(racers);
    for (uint32_t k = 0; k < racers; ++k) {
        const size_t kind = order[racers - 1 - k];  // the last slot starts in front
        const uint32_t n = given[kind]++, all = uint32_t(who[kind].size()), character = who[kind][n % all];
        // Every character once, then again on the next vehicle of its class. A single character goes through all 12 by itself: with the
        // step of the others it got 6 further each time, so only the standard kart and the standard bike.
        const int vehicle = mix.kinds[kind].vehicle;
        const uint32_t any = uint32_t(kRivalClass[character]) + 3 * ((n * 5 + (all == 1 ? 0 : n / all) + shift) % 12);
        picks.push_back({character, vehicle == kRivalAny ? any : uint32_t(vehicle)});
        if (teams) g_rivalsTeams.push_back(uint8_t(mix.kinds[kind].team));
    }
    uint64_t vehicles = 0;
    for (const Rivals::Pick& pick : picks) vehicles |= uint64_t(1) << pick.vehicle;
    RT_LOGF("rivals", "%u computer racers: %s%s; %d different vehicles\n", racers, RivalsSay(mix, many).c_str(), mix.together && many.size() > 1 ? ", each kind together" : "", std::popcount(vehicles));
    return picks;
}

} // namespace

bool Rivals::ParseArgument(std::string_view arg) {
    constexpr std::string_view kStart = "--race-rivals=";
    if (!arg.starts_with(kStart)) return false;
    const std::optional<RivalMix> mix = RivalsRead(arg.substr(kStart.size()), MixedKarts::On());
    if (!mix || mix->kinds.empty()) {
        throw std::invalid_argument("--race-rivals expects <character 0 to 23, any, light, medium or heavy>:<vehicle 0 to 35 or any>:<share>,... with vehicles that fit (or --race-any-vehicle before it), and together; for teams a colour 1 to 12 behind the share, or the word teams");
    }
    g_rivalsRun = *mix;
    for (const RivalKind& kind : mix->kinds) MixedKarts::Use(kind.character, kind.vehicle);
    return true;
}

std::vector<Rivals::Pick> Rivals::DealForStartedRace(uint32_t racers, const std::vector<uint32_t>& players) {
    return RivalsDeal(g_rivalsRun, racers, 0, players, MixedKarts::On());
}

std::vector<Rivals::Pick> Rivals::DealForMenuRace(uint32_t racers, uint32_t seed, const std::vector<uint32_t>& players) {
    RivalMix mix;
    {
        std::lock_guard lock(g_rivalsMutex);
        mix = RivalsSetting();
    }
    return RivalsDeal(mix, racers, seed | 1u, players);
}

std::vector<uint8_t> Rivals::TeamColours(uint32_t racers, bool menu) {
    if (Netplay::Active()) return {};
    if (!menu) return g_rivalsTeams.size() == racers ? g_rivalsTeams : std::vector<uint8_t>{};
    RivalMix mix;
    {
        std::lock_guard lock(g_rivalsMutex);
        mix = RivalsSetting();
    }
    const std::vector<uint32_t> characters = LocalVs::PlayerCharacters();
    if (!RivalsAreTeams(mix) || racers <= characters.size()) return {};
    std::vector<uint8_t> teams = RivalsPlayers(mix, characters);
    const std::vector<uint32_t> many = RivalsCountTeams(mix, racers - uint32_t(characters.size()), teams);
    for (size_t i = 0; i < many.size(); ++i) teams.insert(teams.end(), many[i], uint8_t(mix.kinds[i].team));
    teams.resize(racers, uint8_t(mix.kinds.front().team));
    return teams;
}

bool Rivals::TeamsInMenuRaces() {
    std::lock_guard lock(g_rivalsMutex);
    return RivalsAreTeams(RivalsSetting());
}

void Rivals::DrawSetting() {
    std::lock_guard lock(g_rivalsMutex);
    RivalMix& mix = RivalsSetting();
    bool changed = false, on = !mix.kinds.empty();
    if (ImGui::Checkbox("Choose who the computer racers are", &on)) {
        mix.kinds.assign(on ? 1 : 0, RivalKind{});
        changed = true;
    }
    if (mix.kinds.empty()) {
        if (changed) RuntimeConfigFile::WriteSetting("local_vs", "rivals", RuntimeConfigFile::FormatString(""));
        return;
    }
    const bool teams = mix.kinds.front().team < Teams::kMaxTeams;
    size_t gone = mix.kinds.size();
    for (size_t i = 0; i < mix.kinds.size(); ++i) {
        RivalKind& kind = mix.kinds[i];
        ImGui::PushID(int(i) + 1000);
        ImGui::SetNextItemWidth(170);
        const auto whoName = [](int c) { return c == kRivalAny ? "Any character" : c <= kRivalLight ? kRivalAnyOf[size_t(kRivalLight - c)] : kRivalCharacters[size_t(c)]; };
        if (ImGui::BeginCombo("##character", whoName(kind.character))) {
            constexpr int kBefore = kRivalAny - kRivalHeavy + 1;  // any, light, medium, heavy, then the characters
            for (int entry = 0; entry < kBefore + int(kRivalCharacters.size()); ++entry) {
                const int c = entry < kBefore ? kRivalAny - entry : entry - kBefore;
                if (!ImGui::Selectable(whoName(c), c == kind.character)) continue;
                kind.character = c;
                if (!RivalFits(kind.character, kind.vehicle)) kind.vehicle = kRivalAny;
                changed = true;
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(180);
        if (ImGui::BeginCombo("##vehicle", kind.vehicle == kRivalAny ? "Any vehicle" : kRivalVehicles[size_t(kind.vehicle)])) {
            for (int v = kRivalAny; v < int(kRivalVehicles.size()); ++v) {
                if (!RivalFits(kind.character, v) || !ImGui::Selectable(v == kRivalAny ? "Any vehicle" : kRivalVehicles[size_t(v)], v == kind.vehicle)) continue;
                kind.vehicle = v;
                changed = true;
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(110);
        int share = int(kind.share);
        if (ImGui::InputInt("share", &share)) {
            kind.share = uint32_t(std::clamp(share, 1, int(kRivalShare)));
            changed = true;
        }
        if (teams) {
            ImGui::SameLine();
            ImGui::SetNextItemWidth(110);
            if (ImGui::BeginCombo("team", Teams::ColourByIndex(kind.team).name)) {
                for (uint32_t t = 0; t < Teams::kMaxTeams; ++t) {
                    if (!ImGui::Selectable(Teams::ColourByIndex(t).name, t == kind.team)) continue;
                    kind.team = t;
                    changed = true;
                }
                ImGui::EndCombo();
            }
        }
        if (mix.kinds.size() > 1) {
            ImGui::SameLine();
            if (ImGui::Button("Remove")) gone = i;
        }
        ImGui::PopID();
    }
    if (gone < mix.kinds.size()) {
        mix.kinds.erase(mix.kinds.begin() + ptrdiff_t(gone));
        changed = true;
    }
    if (mix.kinds.size() < kRivalKinds && ImGui::Button("One more kind")) {
        mix.kinds.push_back(RivalKind{});
        if (teams) RivalsGiveTeams(mix);
        changed = true;
    }
    if (mix.kinds.size() > 1) {
        ImGui::SameLine();
        changed |= ImGui::Checkbox("Each kind starts together, the first in front", &mix.together);
    }
    if (mix.kinds.size() > 1) {
        bool on2 = teams;
        if (ImGui::Checkbox("Each has a team, in Team VS with more than 12 racers", &on2)) {
            if (on2) RivalsGiveTeams(mix); else for (RivalKind& kind : mix.kinds) kind.team = Teams::kNoTeam;
            changed = true;
        }
        if (on2) ImGui::TextWrapped("Such as 1000 Marios in red against 1000 Luigis in green. The shares are the team sizes, and kinds with the same colour are one team. You are in the team of the colour you chose for yourself below, else in the one with your character, else in the first.");
    }
    const uint32_t others = uint32_t(std::max(LocalVs::DesiredCount() - 1, 0));
    ImGui::TextWrapped("From the next series on. Against one player: %s.", RivalsSay(mix, RivalsCount(mix, others)).c_str());
    if (changed) RuntimeConfigFile::WriteSetting("local_vs", "rivals", RuntimeConfigFile::FormatString(RivalsWrite(mix)));
}
