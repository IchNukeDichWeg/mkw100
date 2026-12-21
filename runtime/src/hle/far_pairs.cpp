// mkw100 EXPERIMENT: no kart-vs-kart collision between two karts both far from every camera.
//
// MKW100_TEST_FAR_PAIRS=<distance>: Kart::Collision::CheckKartCollision (0x8056F7F0, through
// teams.cpp's wrapper) is skipped for a pair when both karts are farther than <distance> from every
// screen's camera (ClipInfo per-screen squared distance, Player +0x6C, +0xC + 4 * screen), in races
// of more than 12. Everything else (driving, the course, items, AI) stays simulated, so far karts
// only lose bumping each other. Kart-vs-kart is the one cost that grows with the square of the racer
// count (fps-limits.md), and at large counts most pairs are far from the camera.

#include "abi_bridge.h"
#include "guest_abi/wide_bytes.h"
#include "local_vs.h"
#include "memory.h"
#include "runtime_log.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <unordered_set>

namespace {

bool Pair_InRam(uint32_t a) { return (a >= 0x80000000u && a < 0x81800000u) || (a >= 0x90000000u && a < 0x94000000u); }

float Pair_Distance() {
    static const float d = [] {
        const char* v = std::getenv("MKW100_TEST_FAR_PAIRS");
        return v ? float(std::atof(v)) : 0.0f;
    }();
    return d;
}

std::unordered_set<uint32_t> g_farPointers;  // Kart pointers (Player +0) of karts far from every camera
uint64_t g_pairCalls = 0, g_pairSkipped = 0;

}  // namespace

// From far_cpu.cpp's Kart::Manager::Update wrapper, before the karts update.
void FarPairs_Frame(uint32_t mgr) {
    const float D = Pair_Distance();
    g_farPointers.clear();
    if (D <= 0 || !Pair_InRam(mgr)) return;
    const uint32_t rd = Memory::Read32(0x809BD728);
    if (!Pair_InRam(rd) || WideBytes::Read(rd + 0x24) <= 12) return;
    const uint32_t players = Memory::Read32(mgr + 0x20);
    const uint32_t count = WideBytes::Read(mgr + 0x24);
    const uint32_t screens = std::clamp<uint32_t>(LocalVs::LocalPlayers(), 1, 4);
    // How far the karts are, for choosing <distance>: counts past 3000 / 6000 / 10000 / 20000.
    static uint32_t frame = 0;
    uint32_t past[4] = {}, seen = 0;
    const float marks[4] = {3000, 6000, 10000, 20000};
    for (uint32_t i = 0; i < std::min<uint32_t>(count, 4096); ++i) {
        const uint32_t player = Memory::Read32(players + 4 * i);
        if (!Pair_InRam(player)) continue;
        const uint32_t clip = Memory::Read32(player + 0x6C);
        if (!Pair_InRam(clip)) continue;
        float d2 = 1e30f;
        for (uint32_t s = 0; s < screens; ++s) d2 = std::min(d2, Memory::ReadFloat32(clip + 0xC + 4 * s));
        ++seen;
        for (int k = 0; k < 4; ++k) past[k] += d2 > marks[k] * marks[k];
        if (d2 > D * D) g_farPointers.insert(Memory::Read32(player));
    }
    if (++frame % 600 == 0) {
        RT_LOGF("far-pairs", "karts %u, far %zu; past 3000/6000/10000/20000: %u/%u/%u/%u; pair checks %llu, skipped %llu (%.1f%%)\n",
                seen, g_farPointers.size(), past[0], past[1], past[2], past[3], (unsigned long long)g_pairCalls,
                (unsigned long long)g_pairSkipped, g_pairCalls ? 100.0 * double(g_pairSkipped) / double(g_pairCalls) : 0.0);
    }
}

// From teams.cpp's CheckKartCollision wrapper: r3 Kart::Collision (own kart pointers +4), r4 the
// other kart (its pointers +0). True: skip the check.
bool FarPairs_Skip(uint32_t collision, uint32_t other) {
    if (g_farPointers.empty()) return false;
    ++g_pairCalls;
    if (!Pair_InRam(collision) || !Pair_InRam(other)) return false;
    const bool skip = g_farPointers.count(Memory::Read32(collision + 4)) && g_farPointers.count(Memory::Read32(other));
    g_pairSkipped += skip;
    return skip;
}
