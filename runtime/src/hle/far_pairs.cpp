// mkw100: no kart-vs-kart collision between two karts both far from every camera.
//
// MKW100_TEST_FAR_PAIRS=<distance>: Kart::Collision::CheckKartCollision (0x8056F7F0, through
// teams.cpp's wrapper) is skipped for a pair when both karts are farther than <distance> from every
// screen's camera (ClipInfo per-screen squared distance, Player +0x6C, +0xC + 4 * screen), in races
// of more than 12. Everything else (driving, the course, items, AI) stays simulated, so far karts
// only lose bumping each other. A kart in a star, a mega mushroom or a Bullet Bill never counts as
// far: this check is also what makes those hit, and far CPUs' stars did not (r1k-star-w45). Kart-vs-kart is the one cost that grows with the square of the racer
// count (fps-limits.md), and at large counts most pairs are far from the camera.
//
// On by default (distance 3000) in races of more than 255, where it saves 8-10% of the game
// thread at 1024 (nothing measurable at 512). MKW100_TEST_FAR_PAIRS=0 turns it off; any other value sets the distance and
// applies past 12. Never online: each PC's camera differs, so lockstep peers would skip
// different pairs and desync.
//
// The search for the karts near a kart (entity_manager.cpp, FarPairs_Units) leaves those pairs out itself. Skipping them one by
// one in the wrapper cost more than everything else in a crowd: of the 14.7 million pairs a frame of 10240 racers in one heap, 98%
// were far from the camera, and they took 5 of the 5.5 seconds of that frame (23.12.2026).

#include "abi_bridge.h"
#include "guest_abi/array_overflow.h"
#include "guest_abi/player_slots.h"
#include "guest_abi/wide_bytes.h"
#include "local_vs.h"
#include "memory.h"
#include "netplay.h"
#include "runtime_log.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace {

bool Pair_InRam(uint32_t a) { return Memory::IsObjectRam(a); }

// Distance for a race of `racers`; 0: off.
float Pair_Distance(uint32_t racers) {
    static const char* const v = std::getenv("MKW100_TEST_FAR_PAIRS");
    if (Netplay::Active()) return 0.0f;
    if (v) return racers > 12 ? float(std::atof(v)) : 0.0f;
    return racers > 255 ? 3000.0f : 0.0f;
}

// 1 for a kart far from every camera, by its unit in the EntityManager's pool (entity_manager.cpp), which its pointers have at +0x4C.
std::vector<uint8_t> g_farUnits(65536);
std::vector<uint32_t> g_farSet;  // the units set in it
uint64_t g_pairCalls = 0, g_pairSkipped = 0, g_pairLeftOut = 0;

uint32_t Pair_Unit(uint32_t pointers) {
    const uint32_t unit = (Memory::Read32(pointers + 0x4C) - ArrayOverflow::kEntityUnits) / 0x20;
    return std::min<uint32_t>(unit, 65535);  // no kart has the last one
}

// In a star (state +8), a mega mushroom or a Bullet Bill (+0xC), as CheckKartCollision reads them.
bool Pair_Hits(uint32_t pointers) {
    if (!Pair_InRam(pointers)) return false;
    const uint32_t state = Memory::Read32(pointers + 4);
    if (!Pair_InRam(state)) return false;
    return (Memory::Read32(state + 8) & 0x80000000u) != 0 || (Memory::Read32(state + 0xC) & 0x08008000u) != 0;
}

}  // namespace

// Also for a new EntityManager, whose units start over.
void FarPairs_Reset() {
    for (const uint32_t unit : g_farSet) g_farUnits[unit] = 0;
    g_farSet.clear();
}

// From far_cpu.cpp's Kart::Manager::Update wrapper, before the karts update.
void FarPairs_Frame(uint32_t mgr) {
    FarPairs_Reset();
    if (!Pair_InRam(mgr)) return;
    const uint32_t rd = Memory::Read32(0x809BD728);
    if (!Pair_InRam(rd)) return;
    const float D = Pair_Distance(WideBytes::Read(rd + 0x24));
    if (D <= 0) return;
    const uint32_t players = Memory::Read32(mgr + 0x20);
    const uint32_t count = WideBytes::Read(mgr + 0x24);
    const uint32_t screens = std::clamp<uint32_t>(LocalVs::LocalPlayers(), 1, 4);
    // How far the karts are, for choosing <distance>: counts past 3000 / 6000 / 10000 / 20000.
    static uint32_t frame = 0;
    uint32_t past[4] = {}, seen = 0;
    const float marks[4] = {3000, 6000, 10000, 20000};
    for (uint32_t i = 0; i < std::min<uint32_t>(count, PlayerSlots::kMaxPlayers); ++i) {
        const uint32_t player = Memory::Read32(players + 4 * i);
        if (!Pair_InRam(player)) continue;
        const uint32_t clip = Memory::Read32(player + 0x6C);
        if (!Pair_InRam(clip)) continue;
        float d2 = 1e30f;
        for (uint32_t s = 0; s < screens; ++s) d2 = std::min(d2, Memory::ReadFloat32(clip + 0xC + 4 * s));
        ++seen;
        for (int k = 0; k < 4; ++k) past[k] += d2 > marks[k] * marks[k];
        const uint32_t pointers = Memory::Read32(player);
        if (d2 > D * D && Pair_InRam(pointers) && !Pair_Hits(pointers) && Pair_Unit(pointers) < 65535) {
            g_farSet.push_back(Pair_Unit(pointers));
            g_farUnits[g_farSet.back()] = 1;
        }
    }
    if (++frame % 600 == 0) {
        RT_LOGF("far-pairs", "karts %u, far %zu; past 3000/6000/10000/20000: %u/%u/%u/%u; pair checks %llu, skipped %llu (%.1f%%); %llu left out of the search\n",
                seen, g_farSet.size(), past[0], past[1], past[2], past[3], (unsigned long long)g_pairCalls,
                (unsigned long long)g_pairSkipped, g_pairCalls ? 100.0 * double(g_pairSkipped) / double(g_pairCalls) : 0.0, (unsigned long long)g_pairLeftOut);
    }
}

// For the search from a kart's unit: 1 by unit number for the far karts, null if this kart is not one (it gets all of them then).
const uint8_t* FarPairs_Units(uint32_t unit) { return unit < g_farUnits.size() && g_farUnits[unit] ? g_farUnits.data() : nullptr; }

void FarPairs_LeftOut(uint32_t pairs) { g_pairLeftOut += pairs; }

// From teams.cpp's CheckKartCollision wrapper: r3 Kart::Collision (own kart pointers +4), r4 the
// other kart (its pointers +0). True: skip the check.
bool FarPairs_Skip(uint32_t collision, uint32_t other) {
    if (g_farSet.empty()) return false;
    ++g_pairCalls;
    if (!Pair_InRam(collision) || !Pair_InRam(other)) return false;
    const uint32_t own = Memory::Read32(collision + 4), its = Memory::Read32(other);
    const bool skip = Pair_InRam(own) && Pair_InRam(its) && g_farUnits[Pair_Unit(own)] && g_farUnits[Pair_Unit(its)];
    g_pairSkipped += skip;
    return skip;
}
