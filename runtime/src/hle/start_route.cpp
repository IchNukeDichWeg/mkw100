// mkw100 racers-1024: CPUs start towards the route point ahead of their own grid slot.
//
// KartAIController's setup (0x8072A21C) gives its route tracker (controller +0x3C -> +0x14) the
// start route point through 0x8073C5F8: a u8 at tracker +8 (the CPU route point, ENPT, it drives
// to) from Raceinfo::GetStartENPT (0x80536828; 0 in every race), and the racer at +0x30. With 12
// karts the grid sits right behind point 0. Past 255 racers the grid (start_grid.cpp) reaches far
// back, round the last bends, and those CPUs first drove across the infield towards point 0, then
// turned round once they noticed (seen at 1024 racers on Luigi Circuit).
//
// Here, past 255 racers, the trackers are recorded as the game sets them up, and while the race
// has not started (Raceinfo stage below 2: karts stand on the grid) each CPU's +8 is set to the
// route point ahead of its kart: the nearest point, or the next one along the route (ENPH) when the
// kart already stands past the nearest. Up to 255 racers nothing changes.

#include "start_route.h"

#include "abi_bridge.h"
#include "guest_function_imports.h"
#include "guest_abi/wide_bytes.h"
#include "memory.h"
#include "runtime_log.h"

#include <cstdint>
#include <unordered_map>
#include <vector>

namespace start_route {

constexpr uint32_t kRacedata = 0x809BD728;     // scenario at +0x20: count (wbyte) at +0x24
constexpr uint32_t kKartManager = 0x809C18F8;  // Kart::Manager*: KartPlayer** at +0x20
constexpr uint32_t kKmpManager = 0x809BD6E8;   // KMP::Manager*: ENPH at +0xC, ENPT at +0x10
constexpr uint32_t kTrackerPoint = 0x8;        // u8: the ENPT point the CPU drives to
constexpr uint32_t kStageRace = 2;

std::unordered_map<uint32_t, uint32_t> g_trackers;  // racer -> route tracker
uint32_t g_setFor = 0;                              // Raceinfo the points were last set for
bool g_logged = false;

bool Ram(uint32_t a) { return (a >= 0x80000000u && a < 0x81800000u) || (a >= 0x90000000u && a < Memory::kMem2CachedEnd); }
uint32_t Raw(uint32_t section, uint32_t index) { return Memory::Read32(Memory::Read32(Memory::Read32(section) + index * 4)); }

bool KartPosition(uint32_t racer, float& x, float& y, float& z) {
    const uint32_t manager = Memory::Read32(kKartManager);
    if (!Ram(manager)) return false;
    const uint32_t karts = Memory::Read32(manager + 0x20);
    if (!Ram(karts)) return false;
    const uint32_t kart = Memory::Read32(karts + 4 * racer);
    if (!Ram(kart)) return false;
    const uint32_t pointers = Memory::Read32(kart);
    if (!Ram(pointers)) return false;
    const uint32_t body = Memory::Read32(pointers + 8);
    if (!Ram(body)) return false;
    const uint32_t holder = Memory::Read32(body + 0x90);
    if (!Ram(holder)) return false;
    const uint32_t physics = Memory::Read32(holder + 4);
    if (!Ram(physics)) return false;
    x = Memory::ReadFloat32(physics + 0x68);
    y = Memory::ReadFloat32(physics + 0x6C);
    z = Memory::ReadFloat32(physics + 0x70);
    return true;
}

struct Route {
    std::vector<float> x, y, z;
    std::vector<uint32_t> next;  // the point after each one (first next path for a path's last point)
};

bool LoadRoute(Route& route) {
    const uint32_t kmp = Memory::Read32(kKmpManager);
    if (!Ram(kmp)) return false;
    const uint32_t points = Memory::Read32(kmp + 0x10), paths = Memory::Read32(kmp + 0xC);
    if (!Ram(points) || !Ram(paths)) return false;
    const uint32_t count = Memory::Read16(points + 4), groups = Memory::Read16(paths + 4);
    if (count == 0 || count > 255 || groups == 0) return false;
    route.x.resize(count); route.y.resize(count); route.z.resize(count); route.next.assign(count, 0);
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t raw = Raw(points, i);
        route.x[i] = Memory::ReadFloat32(raw);
        route.y[i] = Memory::ReadFloat32(raw + 4);
        route.z[i] = Memory::ReadFloat32(raw + 8);
        route.next[i] = i + 1 < count ? i + 1 : 0;
    }
    for (uint32_t g = 0; g < groups; ++g) {
        const uint32_t group = Raw(paths, g);
        const uint32_t start = Memory::Read8(group), length = Memory::Read8(group + 1);
        if (length == 0 || start + length > count) continue;
        const uint32_t to = Memory::Read8(group + 8);  // first next path, 0xFF for none
        route.next[start + length - 1] = to < groups ? Memory::Read8(Raw(paths, to)) : 0;
    }
    return true;
}

uint32_t PointAhead(const Route& route, float x, float y, float z) {
    uint32_t nearest = 0;
    float best = 3.4e38f;
    for (uint32_t i = 0; i < route.x.size(); ++i) {
        const float dx = route.x[i] - x, dy = route.y[i] - y, dz = route.z[i] - z;
        const float d = dx * dx + dy * dy + dz * dz;
        if (d < best) { best = d; nearest = i; }
    }
    // Past the nearest point (towards the next one) already: drive to the next.
    const uint32_t n = route.next[nearest];
    const float ax = route.x[n] - route.x[nearest], az = route.z[n] - route.z[nearest];
    const float kx = x - route.x[nearest], kz = z - route.z[nearest];
    return ax * kx + az * kz > 0 ? n : nearest;
}

Route g_route;
std::vector<uint8_t> g_chosen;  // per racer, 0xFF: not chosen yet

} // namespace start_route

// The route tracker's start point (tracker r3, racer r4).
extern "C" void StartRoute_SetStart_8073c5f8(CpuContext* ctx) {
    const uint32_t tracker = ctx->gpr[3], racer = ctx->gpr[4];
    MKW_GUEST_NEXT(8073C5F8)(ctx);
    if (WideBytes::Enabled()) start_route::g_trackers[racer] = tracker;
}
REGISTER_NATIVE_WRAPPER_AS(0x8073C5F8, StartRoute_SetStart_8073c5f8, "StartRoute_SetStart_8073c5f8");

namespace StartRoute {
void RaceFrame(uint32_t raceinfo) {
    namespace sr = start_route;
    if (!WideBytes::Enabled() || sr::g_trackers.empty()) return;
    const uint32_t stage = Memory::Read32(raceinfo + 0x28);
    if (stage >= sr::kStageRace) {
        // Racing: the next race records its own trackers (this race's are freed with its scene).
        sr::g_setFor = 0;
        sr::g_trackers.clear();
        return;
    }
    const uint32_t racedata = Memory::Read32(sr::kRacedata);
    if (!sr::Ram(racedata)) return;
    const uint32_t racers = WideBytes::Read(racedata + 0x24);
    if (racers <= 0xFF) return;
    if (sr::g_setFor != raceinfo) {
        sr::g_route = sr::Route{};
        if (!sr::LoadRoute(sr::g_route)) return;
        sr::g_chosen.assign(racers, 0xFF);
        sr::g_setFor = raceinfo;
        RT_LOGF("start-route", "past 255 racers: %zu route trackers, %zu route points\n", sr::g_trackers.size(),
                sr::g_route.x.size());
    }
    uint32_t moved = 0;
    for (const auto& [racer, tracker] : sr::g_trackers) {
        // The first 12 grid slots are the game's own grid, right behind point 0.
        if (racer < 12 || racer >= racers || !sr::Ram(tracker) || Memory::Read32(tracker + 0x30) != racer) continue;
        if (sr::g_chosen[racer] == 0xFF) {
            float x, y, z;
            if (!sr::KartPosition(racer, x, y, z)) continue;
            sr::g_chosen[racer] = uint8_t(sr::PointAhead(sr::g_route, x, y, z));
            moved += sr::g_chosen[racer] != Memory::Read8(tracker + sr::kTrackerPoint);
        }
        Memory::Write8(tracker + sr::kTrackerPoint, sr::g_chosen[racer]);
    }
    if (moved && !sr::g_logged) {
        sr::g_logged = true;
        RT_LOGF("start-route", "past 255 racers: %u CPUs start towards the route point ahead of their grid slot\n", moved);
    }
}
} // namespace StartRoute
