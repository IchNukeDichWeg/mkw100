// mkw100: more rows of item boxes on the track (chaos.h: extra_boxes, rows a lap), five boxes across the road each, evenly round the
// lap and away from the track's own boxes.
//
// ObjectsMgr::CreateInstance makes the objects of a track from the entries of its course file (KMP, GOBJ): KMP::Manager +0x28 is
// the section, an array of holders (4 bytes: a pointer to the raw entry) and a u16 count. Here that array is replaced by a longer
// one with entries of our own at its end, copies of one of the track's own item boxes in another place. The course's collision is
// loaded by then, so the road can be looked for like the start grid does it (start_grid.cpp). A track without item boxes gets none:
// their model comes with the track.

#include "hle/extra_boxes.h"

#include "abi_bridge.h"
#include "guest_function_imports.h"
#include "hle/chaos.h"
#include "memory.h"
#include "runtime_log.h"
#include "start_grid.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace {

constexpr uint32_t kBoxesKmp = 0x809BD6E8;       // KMP::Manager*
constexpr uint32_t kBoxesRacedata = 0x809BD728;  // Racedata*: the race's mode +0xB70 (0 Grand Prix, 1 VS)
constexpr uint32_t kBoxesNew = 0x80229DCC, kBoxesNewArray = 0x80229DF0;
constexpr uint32_t kBoxesEntry = 0x3C;           // a raw entry: id u16, position +4, rotation, scale, route s16 +0x28, 8 settings, players u16 +0x3A
constexpr uint32_t kBoxesId = 0x65;              // itembox
constexpr uint32_t kBoxesAcross = 5;

uint32_t g_boxesAdded = 0;
uint32_t g_boxesArray = 0;  // the array made last: the course file stays when a race is started again

uint32_t BoxesNew(CpuContext* ctx, uint32_t function, uint32_t bytes) {
    const CpuContext saved = *ctx;
    ctx->gpr[3] = bytes;
    InvokeIndirectCpu(function, ctx);
    const uint32_t made = ctx->gpr[3];
    *ctx = saved;
    return Memory::IsObjectRam(made) ? made : 0;
}

void AddBoxes(CpuContext* ctx, uint32_t rows) {
    const uint32_t kmp = Memory::Read32(kBoxesKmp);
    const uint32_t section = Memory::IsObjectRam(kmp) ? Memory::Read32(kmp + 0x28) : 0;
    if (!Memory::IsObjectRam(section)) return;
    const uint32_t holders = Memory::Read32(section), count = Memory::Read16(section + 4);
    if (g_boxesArray != 0 && holders == g_boxesArray) return;  // they are there already
    g_boxesAdded = 0;
    // The track's own boxes, and how far above the road they are.
    uint32_t pattern = 0;
    std::vector<StartGrid::Place> own;
    std::vector<float> heights;
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t holder = Memory::Read32(holders + 4 * i), raw = Memory::IsObjectRam(holder) ? Memory::Read32(holder) : 0;
        if (!Memory::IsObjectRam(raw) || Memory::Read16(raw) != kBoxesId) continue;
        const StartGrid::Place at{Memory::ReadFloat32(raw + 4), Memory::ReadFloat32(raw + 8), Memory::ReadFloat32(raw + 0xC)};
        own.push_back(at);
        if (Memory::Read16(raw + 0x28) != 0xFFFF) continue;  // moves about
        if (pattern == 0) pattern = raw;
        float floor = 0;
        if (StartGrid::FloorBelow(ctx, at.x, at.y + 300.0f, at.z, 1000.0f, floor)) heights.push_back(at.y - floor);
    }
    if (pattern == 0) {
        RT_LOGF("chaos", "extra item boxes: this track has none of its own to copy\n");
        return;
    }
    std::sort(heights.begin(), heights.end());
    const float height = heights.empty() ? 0.0f : heights[heights.size() / 2];
    const std::vector<StartGrid::Place> places = StartGrid::AcrossRoad(ctx, rows, kBoxesAcross, own);
    const uint32_t more = uint32_t(places.size());
    if (more == 0) {
        RT_LOGF("chaos", "extra item boxes: no room found on the road\n");
        return;
    }
    const uint32_t array = BoxesNew(ctx, kBoxesNewArray, 4 * (count + more)), entries = BoxesNew(ctx, kBoxesNewArray, kBoxesEntry * more);
    if (array == 0 || entries == 0) return;
    for (uint32_t i = 0; i < count; ++i) Memory::Write32(array + 4 * i, Memory::Read32(holders + 4 * i));
    for (uint32_t i = 0; i < more; ++i) {
        const uint32_t holder = BoxesNew(ctx, kBoxesNew, 4), raw = entries + kBoxesEntry * i;
        if (holder == 0) return;
        for (uint32_t k = 0; k < kBoxesEntry; k += 4) Memory::Write32(raw + k, Memory::Read32(pattern + k));
        Memory::WriteFloat32(raw + 4, places[i].x);
        Memory::WriteFloat32(raw + 8, places[i].y + height);
        Memory::WriteFloat32(raw + 0xC, places[i].z);
        Memory::Write16(raw + 0x3A, uint16_t(Memory::Read16(raw + 0x3A) | 7));  // for any number of players
        Memory::Write32(holder, raw);
        Memory::Write32(array + 4 * (count + i), holder);
    }
    Memory::Write32(section, array);
    Memory::Write16(section + 4, uint16_t(count + more));
    g_boxesArray = array;
    g_boxesAdded = more;
    RT_LOGF("chaos", "extra item boxes: %u on top of the track's %zu, %.0f above the road\n", more, own.size(), height);
}

} // namespace

uint32_t ExtraBoxes::Added() { return g_boxesAdded; }

// ObjectsMgr::CreateInstance()
extern "C" void ExtraBoxes_CreateObjects_8082a784(CpuContext* ctx) {
    const uint32_t racedata = Memory::Read32(kBoxesRacedata), rows = uint32_t(Chaos::Value(Chaos::kExtraBoxes));
    if (rows != 0 && Memory::IsObjectRam(racedata) && Memory::Read32(racedata + 0xB70) <= 1) AddBoxes(ctx, rows);
    else g_boxesAdded = g_boxesArray = 0;
    MKW_GUEST_NEXT(8082A784)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x8082A784, ExtraBoxes_CreateObjects_8082a784, "ExtraBoxes_CreateObjects_8082a784");
