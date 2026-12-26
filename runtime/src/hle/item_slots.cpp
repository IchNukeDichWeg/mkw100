// mkw100: item probabilities for races of more than 12 players.
//
// ItemSlot.bin holds one row of item weights per race position, 12 rows (0x26 bytes: 19 items x
// u16). The item table object (global 0x809C3670) loads it into `new u16[rows][19]` tables
// (0x807BA9D8; {rows, table*} pairs at +0x10 and +0x18), then 0x807BAD20 remaps each table in
// place to one row per player: row i = file row map[playerCount][i] - 1, from a static map at
// 0x808A6338 that covers player counts 1..12 only. With more players it reads past the map and
// writes rows 12.. past the 12-row allocation (it broke the next heap block at 24 players).
//
// For more than 12 players the remap is done here instead: the table becomes a game-allocated
// `count`-row table, and position i (0-based) gets the file row LocalVs::ItemRowFor picks for the
// "item_distribution" setting (default "generous"), for the player table only; the CPU table
// always uses "even": i * rows / count, the 12 rows spread evenly over the field (positions 1-2 of
// 24 share row 1, 23-24 share row 12). A gameplay choice,
// not a reconstruction: the game has no data for 13+ players. Up to 12 players the game's own remap
// runs unchanged.

#include "kart_workers.h"
#include "abi_bridge.h"
#include "hle/knockout.h"
#include "hle/mod_build.h"
#include "hle/netplay.h"
#include "local_vs.h"
#include "guest_function_imports.h"
#include "memory.h"
#include "runtime_log.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr uint32_t kItemMapPlayers = 12;  // the static remap covers 1..12 players
constexpr uint32_t kPlayerCountOffset = 0x44;  // u32, the item table object's player count
constexpr uint32_t kRowBytes = 0x26;      // 19 items x u16
constexpr uint32_t kFeverRowBytes = 0x56; // Item Fever's 43 items x u16 (its patches: mulli 0x56 at 0x807BAD5C)
constexpr uint32_t kCloudColumn = 14 * 2;  // Thunder Cloud (ItemId 14), u16, same column with Item Fever
constexpr uint32_t kCpuTableOffset = 0x18;  // {rows, table*} of the CPU table; the player table is at +0x10
constexpr uint32_t kNewArray = 0x80229DF0;     // operator new[](size), the current heap
constexpr uint32_t kDeleteArray = 0x80229EE0;  // operator delete[](void*)

uint32_t CallGuest(CpuContext* ctx, uint32_t function, uint32_t argument) {
    ctx->gpr[3] = argument;
    InvokeIndirectCpu(function, ctx);
    return ctx->gpr[3];
}

// --item-odds=bullet:3,star:0.5,...: that much more or less often than usual, in every place that can get the item.
constexpr std::array<const char*, 19> kOddsNames{{"green", "red", "banana", "fakebox", "mushroom", "triplemushroom", "bomb", "blueshell",
    "lightning", "star", "golden", "mega", "blooper", "pow", "cloud", "bullet", "triplegreen", "triplered", "triplebanana"}};
std::array<double, 19> g_itemOdds{};
bool g_itemOddsOn = false;

void ApplyItemOdds(uint32_t table, uint32_t places, uint32_t rowBytes) {
    if (!g_itemOddsOn || Netplay::Active()) return;
    const uint32_t weights = Memory::Read32(table + 4);
    for (uint32_t place = 0; place < places; ++place) {
        uint32_t sum = 0;  // the game counts it in 16 bits: at most 19 x 3000 here, 24 more items as they are with Item Fever
        for (uint32_t i = 0; i < rowBytes / 2; ++i) {
            const uint32_t at = weights + place * rowBytes + 2 * i, usual = Memory::Read16(at);
            uint32_t weight = usual;
            if (i < g_itemOdds.size() && usual != 0 && g_itemOdds[i] != 1.0) {
                weight = g_itemOdds[i] == 0.0 ? 0 : uint32_t(std::clamp(usual * g_itemOdds[i] + 0.5, 1.0, 3000.0));
                Memory::Write16(at, uint16_t(weight));
            }
            sum += weight;
        }
        if (sum == 0) Memory::Write16(weights + place * rowBytes + 2 * 4, 1);  // nothing left: a mushroom
    }
}

} // namespace

bool ItemSlots_ParseArgument(std::string_view arg) {
    constexpr std::string_view kOdds = "--item-odds=";
    if (!arg.starts_with(kOdds)) return false;
    g_itemOdds.fill(1.0);
    std::string_view rest = arg.substr(kOdds.size());
    do {
        const size_t comma = rest.find(',');
        const std::string_view one = rest.substr(0, comma);
        rest = comma == std::string_view::npos ? std::string_view{} : rest.substr(comma + 1);
        const size_t colon = one.find(':');
        const auto name = std::find_if(kOddsNames.begin(), kOddsNames.end(), [&](const char* n) { return one.substr(0, colon) == n; });
        double times = -1;
        if (colon != std::string_view::npos) {
            const std::string_view number = one.substr(colon + 1);
            const auto [end, ec] = std::from_chars(number.data(), number.data() + number.size(), times);
            if (ec != std::errc{} || end != number.data() + number.size()) times = -1;
        }
        if (name == kOddsNames.end() || !(times >= 0 && times <= 100)) {
            std::string names;
            for (const char* n : kOddsNames) names += std::string(names.empty() ? "" : ", ") + n;
            throw std::invalid_argument("--item-odds expects item:times,... with times from 0 to 100, for example bullet:3,star:0.5. Items: " + names);
        }
        g_itemOdds[size_t(name - kOddsNames.begin())] = times;
    } while (!rest.empty());
    g_itemOddsOn = true;
    return true;
}

// void ItemSlotTable::remap(ItemSlotTable* this, {u32 rows; u16* table;}* table)
extern "C" void ItemSlotTable_Remap_807bad20(CpuContext* ctx) {
    const uint32_t self = ctx->gpr[3];
    const uint32_t table = ctx->gpr[4];
    const uint32_t count = Memory::Read32(self + kPlayerCountOffset);
    if (count <= kItemMapPlayers) {
        MKW_GUEST_NEXT(807BAD20)(ctx);
        ApplyItemOdds(table, count, ModBuild::HasKnownItemFeverCode() ? kFeverRowBytes : kRowBytes);
        return;
    }
    // Item Fever (alone or in Retro Rewind) widens every row to its 43 items. A 0x26-byte remap
    // there took each position's weights from the wrong bytes (Mega Mushrooms up front) and made a
    // table Item Fever then read and wrote past, into the next heap block (garbage item objects:
    // crashes in Item::PlayerObj::UseItem at 24 racers with some items).
    const uint32_t rowBytes = ModBuild::HasKnownItemFeverCode() ? kFeverRowBytes : kRowBytes;
    const uint32_t rows = Memory::Read32(table);
    const uint32_t source = Memory::Read32(table + 4);
    if (rows == 0 || source == 0) {
        throw std::runtime_error("mkw100 item slots: empty item table");
    }
    std::vector<uint8_t> file(rows * rowBytes);
    for (uint32_t i = 0; i < file.size(); ++i) {
        file[i] = Memory::Read8(source + i);
    }

    const CpuContext saved = *ctx;
    const uint32_t remapped = CallGuest(ctx, kNewArray, count * rowBytes);
    if (remapped == 0) {
        throw std::runtime_error("mkw100 item slots: out of memory for the item table");
    }
    // The setting is for human racers (the player table, +0x10). The CPU table (+0x18) stays Even:
    // Generous for 250 CPUs meant more strong items in play, 12% fewer FPS at 255 racers.
    const bool cpuTable = table == self + kCpuTableOffset;
    const auto distribution = cpuTable ? LocalVs::ItemDistribution::Even : LocalVs::CurrentItemDistribution();
    // Generous moves the back rows forward so more racers get the strong items, but it moved the
    // Thunder Cloud, the one item that hurts its holder, forward too (2nd of 24 got the 12-player
    // 3rd-place odds). There a position's cloud weight is the lower of its Generous and its Even
    // row's: never more than Even gives, never more than before, and the first four of 24 get none.
    const bool stingyCloud = distribution == LocalVs::ItemDistribution::Generous;
    for (uint32_t position = 0; position < count; ++position) {
        const uint32_t row = LocalVs::ItemRowFor(position, count, rows, distribution);
        for (uint32_t i = 0; i < rowBytes; ++i) {
            Memory::Write8(remapped + position * rowBytes + i, file[row * rowBytes + i]);
        }
        if (stingyCloud) {
            const uint32_t even = LocalVs::ItemRowFor(position, count, rows, LocalVs::ItemDistribution::Even);
            const auto weight = [&](uint32_t r) {
                return uint16_t(file[r * rowBytes + kCloudColumn] << 8 | file[r * rowBytes + kCloudColumn + 1]);
            };
            Memory::Write16(remapped + position * rowBytes + kCloudColumn, std::min(weight(row), weight(even)));
        }
    }
    static bool logged[2] = {};
    if (!logged[cpuTable]) {
        logged[cpuTable] = true;
        std::string clouds;  // "place:weight" for the places that can roll a Thunder Cloud
        for (uint32_t position = 0; position < count; ++position) {
            if (const uint32_t w = Memory::Read16(remapped + position * rowBytes + kCloudColumn)) {
                clouds += " " + std::to_string(position + 1) + ":" + std::to_string(w);
            }
        }
        RT_LOGF("item-slots", "%s item table: %u rows for %u racers, distribution %u; cloud /200 by place:%s\n",
                cpuTable ? "CPU" : "player", rows, count, uint32_t(distribution), clouds.c_str());
    }
    Memory::Write32(table + 4, remapped);
    ApplyItemOdds(table, count, rowBytes);
    CallGuest(ctx, kDeleteArray, source);
    *ctx = saved;
}
REGISTER_NATIVE_WRAPPER_AS(0x807BAD20, ItemSlotTable_Remap_807bad20, "ItemSlotTable_Remap_807bad20");

// Retro Rewind overlays ItemSlotTable::DecideRouletteItem (0x807BB8D0): it reads the roulette list
// of the racer's position from a 12-row table (+0x2C, 0x50 per row) that its own build code makes,
// so position 13+ read past it (24 racers: a garbage list, then a garbage item count crashed).
// Under a mod overlay, past 12 players the position is mapped to the row the item tables use for
// it. The base game's own function is left alone.
extern "C" void ItemSlotTable_DecideRouletteItem_807bb8d0(CpuContext* ctx) {
    KartWorkers::WaitForEarlier();  // karts may run on several threads (kart_loops.cpp): in the game's order
    static const bool overlaid = GuestFunctions::NextTranslation(MKW_GADDR(807BB8D0)) !=
                                 GuestFunctions::BaseTranslation(MKW_GADDR(807BB8D0));
    const uint32_t count = Memory::Read32(ctx->gpr[3] + kPlayerCountOffset);
    const uint32_t position = Knockout::PlaceInField(ctx->gpr[5], count);  // as ItemSlot_DecideItem (item_limits.cpp)
    if (overlaid && count > kItemMapPlayers && position > kItemMapPlayers && position <= count) {
        ctx->gpr[5] = LocalVs::ItemRowFor(position - 1, count, kItemMapPlayers) + 1;
    }
    MKW_GUEST_NEXT(807BB8D0)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x807BB8D0, ItemSlotTable_DecideRouletteItem_807bb8d0,
                           "ItemSlotTable_DecideRouletteItem_807bb8d0");

// Item::SlotData::Init (0x807BAF48) loads the player and CPU item tables (+0x10, +0x18) three ways:
// online (0x809C38B9 set) and offline with 0x809C38BA set (VS, battle) remap them to one row per
// player (0x807BAD20 above); offline with 0x809C38BA clear (Grand Prix) leaves them as the file's
// 12 rows, so past 12 players a position read past the table (100 racers, last place: green
// shells). There the remap is run after Init, as the other paths do.
extern "C" void ItemSlotData_Init_807baf48(CpuContext* ctx) {
    const uint32_t self = ctx->gpr[3];
    MKW_GUEST_NEXT(807BAF48)(ctx);
    if (Memory::Read32(self + kPlayerCountOffset) <= kItemMapPlayers) return;
    if (Memory::Read8(0x809C38B9) != 0 || Memory::Read8(0x809C38BA) != 0) return;  // already remapped
    const CpuContext saved = *ctx;
    for (const uint32_t table : {0x10u, 0x18u}) {
        *ctx = saved;
        ctx->gpr[3] = self;
        ctx->gpr[4] = self + table;
        InvokeIndirectCpu(MKW_GADDR(807BAD20), ctx);
    }
    *ctx = saved;
}
REGISTER_NATIVE_WRAPPER_AS(0x807BAF48, ItemSlotData_Init_807baf48, "ItemSlotData_Init_807baf48");
