// mkw100: position icons for 13th and up on the race HUD's position counter (CtrlRaceRankNum).
//
// The game's counter only has pictures for 1st..12th. The later ones (180x128 like the game's own) are
// drawn from rank_icons/rank_glyphs.bin next to the executable by rank_compose.cpp, coloured by how
// far up the field the place is. That takes about 0.1 s a place, so a worker thread does it: a place
// asked for is composed first, then the places round it (the next ones a racer passes). Until a place
// is ready the counter keeps the picture it shows, 1st..12th's included (with none yet in this race it is
// hidden), so the race never waits for it. The starting place is asked for while the race
// loads, and 13th while a player is 1st..12th (Expect). The same way with the racer count under the
// place (local_vs.cpp's setting, past 255 racers). The HUD overlay's vector digits are only for a race without
// pictures: the glyph file is missing, or there is no memory for them.
//
// Each race keeps a few buffers (kSlots) in the race scene's structsDebug heap (MEM2): a place shown
// is copied into one and bound as TPLBind does, then handed to the counter's own texture pattern
// animation (see Show). A buffer goes to another place once no counter shows it and it has not been
// shown for kReuseAfter (the GX layer is told its bytes changed), so a race needs a few hundred KB
// however many places a player passes. Textures must sit in MEM1/MEM2: the GX layer rejects texture
// data outside them (a fixed runtime span gave "GXLoadTexObj rejected data-out-of-range").

#include "rank_icons.h"
#include "local_vs.h"
#include "rank_compose.h"
#include "save_state.h"
#include "hle/race_display.h"

#include "abi_bridge.h"
#include "guest_abi/player_slots.h"
#include "gx_guest_write.h"
#include "memory.h"
#include "runtime_config.h"
#include "runtime_log.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <unordered_map>
#include <vector>

namespace {

constexpr uint32_t kFirstPlace = 13;
constexpr uint32_t kLastPlace = PlayerSlots::kMaxPlayers;
constexpr uint32_t kMaxTplBytes = 0xB440;  // a 180x128 RGB5A3 TPL is 0xB440 bytes (64x64 RGBA8: 0x4040)
constexpr uint32_t kIconRkSystem = 0x802A4080;
constexpr uint32_t kIconSceneManager = 0x54;    // EGG::SceneManager*: current scene at +0xC
constexpr uint32_t kIconStructsDebug = 0xC90;   // GameScene: EGG::ExpHeap* (MEM2; see race_heap.cpp)
constexpr uint32_t kIconRvlHeap = 0x10;
constexpr uint32_t kIconAllocFromExpHeap = 0x80198D88;  // MEMAllocFromExpHeapEx(heap, size, align)

// This race's buffers: the bound copy of `place` at `tpl` (0: not allocated yet).
constexpr uint32_t kSlots = 12;
constexpr auto kReuseAfter = std::chrono::milliseconds(250);
constexpr auto kHoldPlace = std::chrono::milliseconds(100);  // ShowIcon
// An icon: the place, the racer count (it decides the colour), and whether the count is drawn too.
constexpr uint32_t kIdBits = 14, kIdMask = (1u << kIdBits) - 1;
static_assert(kLastPlace <= kIdMask);
constexpr uint32_t IconId(uint32_t place, uint32_t racers, bool showRacers) {
    return uint32_t(showRacers) << (2 * kIdBits) | racers << kIdBits | place;
}
constexpr uint32_t IdPlace(uint32_t icon) { return icon & kIdMask; }
constexpr uint32_t IdRacers(uint32_t icon) { return icon >> kIdBits & kIdMask; }
constexpr bool IdShowRacers(uint32_t icon) { return (icon >> (2 * kIdBits) & 1) != 0; }
struct IconSlot {
    uint32_t tpl = 0, icon = 0;
    std::chrono::steady_clock::time_point shown{};
    MKW_SAVE_STATE_FIELDS(tpl, icon, shown)
};
std::array<IconSlot, kSlots> g_slots{};
MKW_SAVE_STATE(g_slots);

// Composed places (rank_compose.cpp), filled by the worker thread.
namespace composer {
constexpr uint32_t kAround = 8;  // places either side composed ahead of time,
constexpr uint32_t kWholeField = 255;  // or the whole field up to this many racers: a place can change every frame
constexpr size_t kMostReady = 256;  // pictures kept, about (46 KB each; a 10240-racer race has 470 MB of them)
std::mutex g_mutex;
std::condition_variable g_wake;
std::unordered_map<uint32_t, std::vector<uint8_t>> g_ready;
// The icons asked for last (IconId), newest first: one per split-screen counter, which ask in turn each
// frame. With only the newest kept, the worker could miss the other players' for good.
std::array<uint32_t, 4> g_wanted{};
bool g_started = false, g_glyphs = false;

// Of the race on screen now, and that one small enough to have all its places composed.
bool WholeField(uint32_t icon) { return IdRacers(icon) <= kWholeField && icon >> kIdBits == g_wanted[0] >> kIdBits; }

void Worker() {
    for (;;) {
        uint32_t icon = 0;
        {
            std::unique_lock lock(g_mutex);
            for (;;) {
                for (uint32_t wanted : g_wanted)
                    if (wanted && !icon && !g_ready.count(wanted)) icon = wanted;
                // Then the places round them, nearest first.
                for (uint32_t wanted : g_wanted) {
                    if (!wanted) continue;
                    const uint32_t place = IdPlace(wanted), last = IdRacers(wanted);
                    for (uint32_t d = 1, around = WholeField(wanted) ? last : kAround; d <= around && !icon; ++d) {
                        if (place + d <= last && !g_ready.count(wanted + d)) icon = wanted + d;
                        else if (place >= kFirstPlace + d && !g_ready.count(wanted - d)) icon = wanted - d;
                    }
                }
                if (icon) break;
                g_wake.wait(lock);
            }
        }
        std::vector<uint8_t> tpl = RankCompose::Tpl(IdPlace(icon), IdRacers(icon), IdShowRacers(icon));
        std::lock_guard lock(g_mutex);
        g_ready[icon] = std::move(tpl);
        // Never a wanted one: the game thread may be copying it.
        if (g_ready.size() > kMostReady) {
            std::erase_if(g_ready, [](const auto& e) {
                if (WholeField(e.first)) return false;
                for (uint32_t wanted : g_wanted)
                    if ((e.first > wanted ? e.first - wanted : wanted - e.first) <= 4 * kAround) return false;
                return true;
            });
        }
    }
}

// Asks for an icon; true once it is composed. Loads the glyphs and starts the worker the first time.
bool Want(uint32_t icon) {
    if (!g_started) {
        g_started = true;
        const auto dir = RuntimeConfigFile::ExecutableDirectory();
        std::vector<uint8_t> bytes;
        if (dir) {
            std::ifstream file(*dir / "rank_icons" / "rank_glyphs.bin", std::ios::binary);
            bytes.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
        }
        g_glyphs = RankCompose::LoadGlyphs(bytes);
        if (g_glyphs) RT_LOGF("rank-icons", "position icons past 12th are composed from rank_icons/rank_glyphs.bin\n");
        else RT_LOGF("rank-icons", "rank_icons/rank_glyphs.bin missing or invalid: using the overlay counter\n");
        if (g_glyphs) std::thread(Worker).detach();
    }
    if (!g_glyphs) return false;
    std::lock_guard lock(g_mutex);
    if (g_wanted[0] != icon) {
        const auto at = std::find(g_wanted.begin(), g_wanted.end(), icon);
        const bool asked = at != g_wanted.end();
        std::rotate(g_wanted.begin(), asked ? at : g_wanted.end() - 1, asked ? at + 1 : g_wanted.end());
        g_wanted[0] = icon;
        if (!asked) g_wake.notify_one();
    }
    return g_ready.count(icon) != 0;
}

// The picture of the icon asked for last.
const std::vector<uint8_t>& Bytes(uint32_t icon) {
    std::lock_guard lock(g_mutex);
    return g_ready.at(icon);
}
} // namespace composer

// The icon's TPL bytes (nullptr while it is being composed, or without the glyph file).
const std::vector<uint8_t>* IconBytes(uint32_t icon) {
    if (!composer::Want(icon)) return nullptr;
    return &composer::Bytes(icon);
}

uint32_t AllocBuffer(CpuContext* ctx) {
    const uint32_t manager = Memory::Read32(kIconRkSystem + kIconSceneManager);
    const uint32_t scene = manager ? Memory::Read32(manager + 0xC) : 0;
    const uint32_t debug = scene ? Memory::Read32(scene + kIconStructsDebug) : 0;
    const uint32_t heap = debug ? Memory::Read32(debug + kIconRvlHeap) : 0;
    if (heap < 0x80000000u) return 0;
    const CpuContext entry = *ctx;
    ctx->gpr[3] = heap;
    ctx->gpr[4] = kMaxTplBytes;
    ctx->gpr[5] = 32;
    InvokeIndirectCpu(kIconAllocFromExpHeap, ctx);
    const uint32_t tpl = ctx->gpr[3];
    *ctx = entry;
    return tpl >= 0x80000000u ? tpl : 0;
}

// This race's bound copy of the icon's TPL: a buffer that holds it already, else a new one, else
// the one shown longest ago that no counter shows (`shown`: the copies the counters hold now).
// 0 when every buffer was just shown: 12 places in 15 frames, in a big pack.
uint32_t GuestCopy(CpuContext* ctx, uint32_t icon, const std::array<uint32_t, 4>& shown) {
    const auto now = std::chrono::steady_clock::now();
    for (IconSlot& s : g_slots) {
        if (s.tpl != 0 && s.icon == icon) { s.shown = now; return s.tpl; }
    }
    IconSlot* pick = nullptr;
    for (IconSlot& s : g_slots) {
        if (s.tpl == 0) {
            if ((s.tpl = AllocBuffer(ctx)) == 0) break;  // the heap is full: one of the buffers there are
            pick = &s;
            break;
        }
        bool held = false;
        for (uint32_t t : shown) held |= t == s.tpl;
        if (held || now - s.shown < kReuseAfter) continue;
        if (!pick || s.shown < pick->shown) pick = &s;
    }
    if (!pick) return 0;
    const uint32_t tpl = pick->tpl;
    const std::vector<uint8_t>* picture = IconBytes(icon);
    if (!picture) return 0;
    const auto& bytes = *picture;
    std::memcpy(Memory::GetPointer(tpl, bytes.size()), bytes.data(), bytes.size());
    // Bind as TPLBind does: the game's texture tables hold bound TPLs, whose offsets are pointers.
    // Header: version, image count, descriptor table offset; descriptor: image header, palette
    // header; image header +0x8 data, +0x23 "unpacked".
    const uint32_t descriptors = tpl + Memory::Read32(tpl + 8);
    Memory::Write32(tpl + 8, descriptors);
    const uint32_t header = tpl + Memory::Read32(descriptors);
    Memory::Write32(descriptors, header);
    if (Memory::Read32(descriptors + 4) != 0) Memory::Write32(descriptors + 4, tpl + Memory::Read32(descriptors + 4));
    Memory::Write32(header + 8, tpl + Memory::Read32(header + 8));
    Memory::Write8(header + 0x23, 1);
    GxGuestWrite::NotifyWrite(tpl, uint32_t(bytes.size()));  // a reused buffer: re-read the texture
    pick->icon = icon;
    pick->shown = now;
    return tpl;
}

} // namespace

namespace RankIcons {

bool Available(uint32_t place, uint32_t racers, bool showRacers) {
    return place >= kFirstPlace && place <= kLastPlace && racers <= kLastPlace &&
           IconBytes(IconId(place, racers, showRacers)) != nullptr;
}

namespace {
// CtrlRaceRankNum's three pictures (position_sha, position, position_l_00 in Race_E.szs
// game_image_position.brlyt) are switched by a texture pattern, animation group 0 (eRank), whose
// AnimTransformBasic keeps the 12 textures it applies in a table (+0x14). Past 12th the game
// already holds that animation on its last frame (12th); its table entry 11 is pointed at the
// place's icon instead, so the game's own animation draws it, and put back for 1st..12th.
// (Replacing the panes' textures directly lost to the animation, which re-applies the table.)
constexpr uint32_t kAnimator = 0x98;      // UIAnimator: AnimationGroup* groups (0x44 each)
constexpr uint32_t kAnimations = 0x0;     // AnimationGroup: Animation* (0x10 each)
constexpr uint32_t kTransform = 0x0;      // Animation: AnimTransformBasic*
constexpr uint32_t kTextureTable = 0x14;  // AnimTransformBasic: TPL* per pattern texture
constexpr uint32_t kLastStock = 11;       // the 12th place's entry

// One per local player's counter (split screen: up to 4): its table entry and original TPL, and
// whether Show hid it (no icon for its place), and whether it has shown 1st..12th in this race (without an
// entry of ours the game's animation then stands on one of those pictures).
struct IconCounter {
    uint32_t control = 0, entry = 0, stock = 0;
    bool hidden = false, stockShown = false;
    uint32_t held = 0;                                  // past kWholeField racers: the place it is on, see ShowIcon
    std::chrono::steady_clock::time_point heldSince{};
    MKW_SAVE_STATE_FIELDS(control, entry, stock, hidden, stockShown, held, heldSince)
};
constexpr uint32_t kControlHidden = 0x80;  // LayoutUIControl: hidden
std::array<IconCounter, 4> g_counters{};
uint32_t g_race = 0;  // races begun, for the test log
MKW_SAVE_STATE(g_counters);

IconCounter& CounterFor(uint32_t control) {
    for (auto& c : g_counters) if (c.control == control) return c;
    for (auto& c : g_counters) if (c.control == 0) { c.control = control; return c; }
    g_counters[0] = IconCounter{control};
    return g_counters[0];
}

// Past 4096 racers the counter's objects can be above MEM2, in the second extra RAM (memory.h).
bool RankInRam(uint32_t a) { return (a >= 0x80000000u && a < Memory::kMem2CachedEnd) || Memory::IsObjectRam(a); }

uint32_t TableEntry(uint32_t control) {
    const uint32_t groups = Memory::Read32(control + kAnimator);
    if (!RankInRam(groups)) return 0;
    const uint32_t animations = Memory::Read32(groups + kAnimations);
    if (!RankInRam(animations)) return 0;
    const uint32_t transform = Memory::Read32(animations + kTransform);
    if (!RankInRam(transform)) return 0;
    const uint32_t table = Memory::Read32(transform + kTextureTable);
    return RankInRam(table) ? table + kLastStock * 4 : 0;
}
} // namespace

// The lap counter (Race_E.szs game_image_lap.brlyt): two texture patterns, group 0 this lap (pane race_null) and group 1 the race's
// laps (lap_riight, at half size after a slash), with the digits 0 to 8, 64x64 RGB5A3 each. The clock's pattern has all ten. A number
// past 8 is a picture of its own in entry 8, which the counter is then told to show; with two digits the pane is wider, and the
// parts beside it make room. This lap's pane stays in the middle: the others hang on it, and the game puts it back to its own place.
namespace {
constexpr uint32_t kLapGroupSize = 0x44, kLapStock = 8, kLapDigit = 64, kLapPitch = 48;
constexpr uint32_t kLapPlayAtFrame = 0x8063CB20;  // AnimationGroup::PlayAnimationAtFrameAndDisable(group, id, frame)
constexpr uint32_t kLapGetPaneByName = 0x805E8368;  // Layout::GetPaneByName(layout, name)
constexpr uint32_t kLapLayout = 0xA8;             // LayoutUIControl::layout
constexpr uint32_t kLapPaneX = 0x2C, kLapPaneWidth = 0x4C;
constexpr std::array<const char*, 4> kLapPanes{{"race_null", "slash", "lap_riight", "lap_text"}};

struct LapCounter {
    uint32_t control = 0;
    std::array<uint32_t, 2> number{}, tpl{}, stock{};  // by group: the number shown (0: the counter's own picture), its picture's memory
    std::array<uint32_t, 4> pane{};
    std::array<float, 4> x{};                          // where the panes were
    bool failed = false;
};
std::array<LapCounter, 4> g_lapCounters{};
MKW_SAVE_STATE(g_lapCounters);

// A pane of the control's layout by its name.
uint32_t LapPane(CpuContext* ctx, uint32_t control, const char* name) {
    const CpuContext saved = *ctx;
    const uint32_t text = (saved.gpr[1] - 0x200) & ~0xFu;  // below the caller's stack
    uint32_t i = 0;
    do Memory::Write8(text + i, uint8_t(name[i])); while (name[i++] != 0);
    ctx->gpr[1] = text - 0x80;
    ctx->gpr[3] = control + kLapLayout;
    ctx->gpr[4] = text;
    InvokeIndirectCpu(kLapGetPaneByName, ctx);
    const uint32_t pane = ctx->gpr[3];
    *ctx = saved;
    return RankInRam(pane) ? pane : 0;
}

// The table of pictures of a control's texture pattern.
uint32_t LapTable(uint32_t control, uint32_t group) {
    const uint32_t groups = Memory::Read32(control + kAnimator);
    const uint32_t animations = RankInRam(groups) ? Memory::Read32(groups + group * kLapGroupSize + kAnimations) : 0;
    const uint32_t transform = RankInRam(animations) ? Memory::Read32(animations + kTransform) : 0;
    const uint32_t table = RankInRam(transform) ? Memory::Read32(transform + kTextureTable) : 0;
    return RankInRam(table) ? table : 0;
}

// Where the texels of a 64x64 RGB5A3 picture are, 0 when it is something else.
uint32_t LapTexels(uint32_t tpl) {
    if (!RankInRam(tpl) || Memory::Read32(tpl) != 0x0020AF30) return 0;
    const auto at = [tpl](uint32_t offset) { return offset >= 0x80000000u ? offset : tpl + offset; };  // bound: pointers
    const uint32_t descriptors = at(Memory::Read32(tpl + 8));
    if (!RankInRam(descriptors)) return 0;
    const uint32_t header = at(Memory::Read32(descriptors));
    if (!RankInRam(header) || Memory::Read32(header) != (kLapDigit << 16 | kLapDigit) || Memory::Read32(header + 4) != 5) return 0;
    const uint32_t data = at(Memory::Read32(header + 8));
    return RankInRam(data) ? data : 0;
}

struct LapTexel { uint32_t r, g, b, a; };  // 0..255
LapTexel LapUnpack(uint32_t v) {
    if (v & 0x8000) return {(v >> 10 & 31) * 255 / 31, (v >> 5 & 31) * 255 / 31, (v & 31) * 255 / 31, 255};
    return {(v >> 8 & 15) * 17, (v >> 4 & 15) * 17, (v & 15) * 17, (v >> 12 & 7) * 255 / 7};
}
uint16_t LapPack(const LapTexel& t) {
    const auto to = [](uint32_t v, uint32_t most) { return (v * most + 127) / 255; };
    if (t.a >= 0xE0) return uint16_t(0x8000 | to(t.r, 31) << 10 | to(t.g, 31) << 5 | to(t.b, 31));
    return uint16_t(to(t.a, 7) << 12 | to(t.r, 15) << 8 | to(t.g, 15) << 4 | to(t.b, 15));
}

uint32_t LapWidth(uint32_t number) { return number > 9 ? kLapDigit + kLapPitch : kLapDigit; }

// The number's picture in `tpl`, bound as TPLBind does. False when the clock has no such digits.
bool LapDraw(uint32_t tpl, uint32_t number, uint32_t clockTable) {
    const uint32_t width = LapWidth(number);
    std::vector<LapTexel> picture(size_t(width) * kLapDigit, LapTexel{});
    const std::array<uint32_t, 2> digits{number > 9 ? number / 10 % 10 : number, number % 10};
    for (uint32_t d = 0; d < (number > 9 ? 2u : 1u); ++d) {
        const uint32_t texels = LapTexels(Memory::Read32(clockTable + 4 * digits[d]));
        if (texels == 0) return false;
        for (uint32_t y = 0; y < kLapDigit; ++y)
            for (uint32_t x = 0; x < kLapDigit; ++x) {
                const uint32_t block = y / 4 * (kLapDigit / 4) + x / 4;
                const LapTexel t = LapUnpack(Memory::Read16(texels + 2 * (block * 16 + y % 4 * 4 + x % 4)));
                LapTexel& to = picture[size_t(y) * width + d * kLapPitch + x];
                if (t.a > to.a) to = t;  // a digit's empty edge does not cut into the one beside it
            }
    }
    for (uint32_t i = 0; i < 0x40; i += 4) Memory::Write32(tpl + i, 0);
    Memory::Write32(tpl, 0x0020AF30);
    Memory::Write32(tpl + 0x04, 1);
    Memory::Write32(tpl + 0x08, tpl + 0x0C);
    Memory::Write32(tpl + 0x0C, tpl + 0x14);
    Memory::Write32(tpl + 0x14, kLapDigit << 16 | width);
    Memory::Write32(tpl + 0x18, 5);
    Memory::Write32(tpl + 0x1C, tpl + 0x40);
    Memory::Write32(tpl + 0x28, 1);
    Memory::Write32(tpl + 0x2C, 1);
    Memory::Write8(tpl + 0x14 + 0x23, 1);
    uint32_t at = tpl + 0x40;
    for (uint32_t by = 0; by < kLapDigit; by += 4)
        for (uint32_t bx = 0; bx < width; bx += 4)
            for (uint32_t y = by; y < by + 4; ++y)
                for (uint32_t x = bx; x < bx + 4; ++x, at += 2) Memory::Write16(at, LapPack(picture[size_t(y) * width + x]));
    GxGuestWrite::NotifyWrite(tpl, at - tpl);
    return true;
}
} // namespace

void ShowLaps(CpuContext* ctx, uint32_t control, uint32_t lap, uint32_t laps) {
    LapCounter* counter = nullptr;
    for (LapCounter& c : g_lapCounters) if (c.control == control) counter = &c;
    if (counter == nullptr) {
        for (LapCounter& c : g_lapCounters) if (c.control == 0 && counter == nullptr) counter = &c;
        if (counter == nullptr) return;
        *counter = LapCounter{};
        counter->control = control;
    }
    LapCounter& c = *counter;
    const std::array<uint32_t, 2> wanted{lap > kLapStock ? lap : 0, laps > kLapStock ? laps : 0};
    if (c.failed || wanted == c.number) return;
    const uint32_t clock = RaceDisplay::ClockControl();
    if (clock == 0) return;  // its first update comes in this frame or the next
    const uint32_t digits = LapTable(clock, 0);
    const auto fail = [&c](const char* why) {
        c.failed = true;
        RT_LOGF("rank-icons", "lap counter: no use (%s), it stays at the game's own numbers\n", why);
    };
    if (digits == 0) return fail("the clock has no digits");
    if (c.pane[0] == 0) {
        for (uint32_t i = 0; i < 4; ++i) {
            c.pane[i] = LapPane(ctx, control, kLapPanes[i]);
            if (c.pane[i] == 0) return fail(kLapPanes[i]);
            c.x[i] = std::bit_cast<float>(Memory::Read32(c.pane[i] + kLapPaneX));
        }
    }
    for (uint32_t g = 0; g < 2; ++g) {
        if (wanted[g] == c.number[g]) continue;
        const uint32_t table = LapTable(control, g);
        if (table == 0) return fail("it has no pictures");
        const uint32_t entry = table + 4 * kLapStock;
        if (c.stock[g] == 0) c.stock[g] = Memory::Read32(entry);
        if (wanted[g] == 0) {
            Memory::Write32(entry, c.stock[g]);
        } else {
            if (c.tpl[g] == 0 && (c.tpl[g] = AllocBuffer(ctx)) == 0) return fail("no memory");
            if (!LapDraw(c.tpl[g], wanted[g], digits)) return fail("the clock's digits are not as expected");
            Memory::Write32(entry, c.tpl[g]);
            const CpuContext saved = *ctx;
            ctx->gpr[3] = Memory::Read32(control + kAnimator) + g * kLapGroupSize;
            ctx->gpr[4] = 0;
            ctx->fpr[1].d = double(kLapStock);
            InvokeIndirectCpu(kLapPlayAtFrame, ctx);
            *ctx = saved;
        }
        c.number[g] = wanted[g];
    }
    const auto put = [&c](uint32_t i, uint32_t at, float value) { Memory::Write32(c.pane[i] + at, std::bit_cast<uint32_t>(value)); };
    const float lapWidth = float(LapWidth(c.number[0])), lapsWidth = float(LapWidth(c.number[1]));
    const float lapsMore = (lapsWidth - float(kLapDigit)) * 0.5f, lapMore = lapWidth - float(kLapDigit);  // the race's laps are at half size
    put(0, kLapPaneWidth, lapWidth);
    put(1, kLapPaneX, c.x[1] + lapMore * 0.5f);
    put(2, kLapPaneWidth, lapsWidth);
    put(2, kLapPaneX, c.x[2] + lapMore * 0.5f + lapsMore * 0.5f);
    put(3, kLapPaneX, c.x[3] - lapMore * 0.5f);
    RT_LOGF("rank-icons", "lap counter: %u of %u\n", lap, laps);
}

// A new race: its scene heaps hold none of our copies, and its counters are new. Split screen has
// a counter per player, which share the copies (one set per race). Called from Raceinfo's
// constructor: the Raceinfo address alone did not tell races apart, as a restarted scene (the
// course intro, then the race; the next race of a series) builds it at the same address, and the
// last race's buffers, freed with its heaps, were handed to the counter (a TPLBind panic, "invalid
// version number for texture palette", on the position counter).
void NewRace() {
    ++g_race;
    g_counters.fill(IconCounter{});
    g_lapCounters.fill(LapCounter{});
    g_slots.fill(IconSlot{});
}

namespace {
// A counter without a picture is hidden; the next place with a picture shows it again (only if
// hidden here). Play-test 09.12: a stage with three unreadable icons (rank030..032.tpl) started on
// one, and the counter stayed hidden for every other place.
Counter Shown(IconCounter& counter, Counter state) {
    if (state != Counter::Picture) {
        Memory::Write8(counter.control + kControlHidden, 1);
        counter.hidden = true;
    } else if (counter.hidden) {
        Memory::Write8(counter.control + kControlHidden, 0);
        counter.hidden = false;
    }
    return state;
}

// Whether the counter has a picture of a place shown a moment ago, to keep until the right one can be shown.
bool HasPicture(const IconCounter& counter) {
    return counter.stockShown || (counter.entry != 0 && Memory::Read32(counter.entry) != counter.stock);
}
} // namespace

// `place` is about to be shown: have its picture composed, and up to 12th the ones from 13th on.
// One icon per counter, as Show asks for: g_wanted has room for one each.
void Expect(uint32_t place, uint32_t racers, bool showRacers) {
    if (racers < kFirstPlace || racers > kLastPlace || place > racers) return;
    composer::Want(IconId(std::max(place, kFirstPlace), racers, showRacers));
}

static Counter ShowIcon(CpuContext* ctx, uint32_t control, uint32_t place, uint32_t racers, bool showRacers) {
    IconCounter& counter = CounterFor(control);
    if (place < kFirstPlace) {
        counter.held = 0;
        if (counter.entry) Memory::Write32(counter.entry, counter.stock);
        counter.entry = 0;
        counter.stockShown = true;
        Expect(place, racers, showRacers);  // a hit can drop the player past 12th at any time
        return Shown(counter, Counter::Picture);
    }
    if (place > kLastPlace) return Shown(counter, Counter::NoPicture);
    // Among many racers the place is another one nearly every step. Nobody can read that, and each new picture is composed and copied to
    // the graphics card (a tenth of the frame time at 1,000 racers, by patchzyy's measuring). So the counter stays on a place until its
    // picture has been ready and kHoldPlace is over, and then takes the one of that moment.
    if (racers > composer::kWholeField) {
        const auto now = std::chrono::steady_clock::now();
        if (counter.held >= kFirstPlace && counter.held <= racers && counter.held != place &&
            (now - counter.heldSince < kHoldPlace || !Available(counter.held, racers, showRacers))) {
            place = counter.held;
        } else if (counter.held != place) {
            counter.held = place;
            counter.heldSince = now;
        }
    }
    if (!Available(place, racers, showRacers)) {
        // Being composed: keep the picture this counter shows until it is ready. Without one, nothing: the overlay
        // digits here were a flash of one or two frames at the start of a race (play-test 28.12., 50 to 100 racers).
        if (!composer::g_glyphs) return Shown(counter, Counter::NoPicture);
        return Shown(counter, HasPicture(counter) ? Counter::Picture : Counter::Waiting);
    }
    const uint32_t entry = TableEntry(control);
    if (!entry) return Shown(counter, Counter::NoPicture);
    if (!counter.entry) {
        counter.entry = entry;
        counter.stock = Memory::Read32(entry);
    }
    // The copies the other counters hold (split screen) stay put; this counter's own may be reused.
    std::array<uint32_t, 4> shown{};
    for (size_t i = 0; i < g_counters.size(); ++i) {
        const IconCounter& c = g_counters[i];
        if (&c != &counter && c.entry) shown[i] = Memory::Read32(c.entry);
    }
    const uint32_t tpl = GuestCopy(ctx, IconId(place, racers, showRacers), shown);
    // No buffer free this frame: keep the picture. No buffer at all (the heap is full): the overlay digits.
    if (!tpl) {
        if (g_slots[0].tpl == 0) return Shown(counter, Counter::NoPicture);
        return Shown(counter, HasPicture(counter) ? Counter::Picture : Counter::Waiting);
    }
    Memory::Write32(entry, tpl);
    return Shown(counter, Counter::Picture);
}

namespace {
// MKW100_TEST_RANK_ICONS=1: each counter's place every 60 frames, and how often and how long it did not show the right picture.
// Also what it shows at each of its first 10 frames of a race, and every frame with the overlay digits.
struct IconWatch { uint32_t race = 0, frames = 0, digits = 0, late = 0, run = 0, longest = 0, hidden = 0; double longestMs = 0; std::chrono::steady_clock::time_point since{}; };
std::array<IconWatch, 4> g_watch{};

void WatchIcon(size_t index, const IconCounter& counter, uint32_t place, uint32_t racers, bool showRacers, Counter state) {
    IconWatch& w = g_watch[index];
    if (w.race != g_race) w = IconWatch{g_race};
    const auto now = std::chrono::steady_clock::now();
    bool right = place < kFirstPlace;
    if (!right && counter.entry && !counter.hidden) {
        const uint32_t tpl = Memory::Read32(counter.entry);
        for (const IconSlot& s : g_slots) right |= s.tpl != 0 && s.tpl == tpl && s.icon == IconId(place, racers, showRacers);
    }
    ++w.frames;
    w.hidden += counter.hidden;
    if (right) {
        w.run = 0;
    } else {
        if (w.run++ == 0) w.since = now;
        ++w.late;
        const double ms = std::chrono::duration<double, std::milli>(now - w.since).count();
        if (w.run > w.longest) { w.longest = w.run; w.longestMs = ms; }
    }
    const uint32_t info = Memory::Read32(0x809BD730), frame = info ? Memory::Read32(info + 0x20) : 0;
    w.digits += state == Counter::NoPicture;
    if (w.frames <= 10 || state == Counter::NoPicture) {
        RT_LOGF("rank-icons", "race %u counter %zu, its frame %u (race frame %u): place %u of %u, %s\n", w.race, index, w.frames, frame, place,
                racers, state == Counter::NoPicture ? "DIGITS" : state == Counter::Waiting ? "hidden" : right ? "right" : "an earlier picture");
    }
    if (w.frames % 60 == 0) {
        RT_LOGF("rank-icons", "counter %zu frame %u: place %u of %u, %s; %u of %u frames late, longest %u (%.0f ms), hidden %u, digits %u\n", index, frame,
                place, racers, right ? "right" : "late", w.late, w.frames, w.longest, w.longestMs, w.hidden, w.digits);
    }
}
} // namespace

Counter Hide(uint32_t control) { return Shown(CounterFor(control), Counter::NoPicture); }

Counter Show(CpuContext* ctx, uint32_t control, uint32_t place, uint32_t racers, bool showRacers) {
    const Counter state = ShowIcon(ctx, control, place, racers, showRacers);
    static const bool watch = std::getenv("MKW100_TEST_RANK_ICONS") != nullptr;
    if (watch) {
        const IconCounter& counter = CounterFor(control);
        WatchIcon(size_t(&counter - g_counters.data()), counter, place, racers, showRacers, state);
    }
    return state;
}

} // namespace RankIcons
