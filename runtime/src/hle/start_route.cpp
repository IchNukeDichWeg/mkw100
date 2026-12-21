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
// kart already stands past the nearest. ENPTController::Init (0x8073C644) works out the rest of
// the tracker from +8 (the points before and after it, the target position and its offset) right
// after the start point is set, so a new +8 alone left those on point 0 and the CPUs still drove
// straight at it (play-test 21.12.2026): Init runs again with its own arguments (r4, f1, recorded
// below) whenever +8 changes. Up to 255 racers nothing changes.

#include "start_route.h"

#include "abi_bridge.h"
#include "guest_function_imports.h"
#include "guest_abi/player_slots.h"
#include "guest_abi/wide_bytes.h"
#include "memory.h"
#include "runtime_log.h"

#include <array>
#include <cstdint>
#include <cmath>
#include <cstdlib>
#include <unordered_map>
#include <vector>

namespace StartGrid {
bool RoutePointAt(float x, float y, float z, uint32_t& point);  // start_grid.cpp
}

namespace start_route {

constexpr uint32_t kRacedata = 0x809BD728;     // scenario at +0x20: count (wbyte) at +0x24
constexpr uint32_t kKartManager = 0x809C18F8;  // Kart::Manager*: KartPlayer** at +0x20
constexpr uint32_t kKmpManager = 0x809BD6E8;   // KMP::Manager*: ENPH at +0xC, ENPT at +0x10
constexpr uint32_t kTrackerPoint = 0x8;        // u8: the ENPT point the CPU drives to
constexpr uint32_t kStageRace = 2;

std::unordered_map<uint32_t, uint32_t> g_trackers;  // racer -> route tracker
struct InitArgs { uint32_t r4; double f1; };
std::unordered_map<uint32_t, InitArgs> g_initArgs;  // tracker -> ENPTController::Init arguments
uint32_t g_setFor = 0;                              // Raceinfo the points were last set for
bool g_logged = false;

// MKW100_TEST_NO_START_ROUTE (tests): leave the game's start points alone.
bool Off() {
    static const bool off = std::getenv("MKW100_TEST_NO_START_ROUTE") != nullptr;
    return off;
}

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
    if (WideBytes::Enabled() && !start_route::Off()) start_route::g_trackers[racer] = tracker;
}
REGISTER_NATIVE_WRAPPER_AS(0x8073C5F8, StartRoute_SetStart_8073c5f8, "StartRoute_SetStart_8073c5f8");

// AI::ENPTController::Init(tracker r3, u8 r4, float f1).
extern "C" void StartRoute_Init_8073c644(CpuContext* ctx) {
    if (WideBytes::Enabled() && !start_route::Off()) start_route::g_initArgs[ctx->gpr[3]] = {ctx->gpr[4], ctx->fpr[1].d};
    MKW_GUEST_NEXT(8073C644)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x8073C644, StartRoute_Init_8073c644, "StartRoute_Init_8073c644");

namespace StartRoute {
void RaceFrame(CpuContext* ctx, uint32_t raceinfo) {
    namespace sr = start_route;
    if (!WideBytes::Enabled() || sr::g_trackers.empty()) return;
    const uint32_t stage = Memory::Read32(raceinfo + 0x28);
    if (stage >= sr::kStageRace) {
        // Racing: the next race records its own trackers (this race's are freed with its scene).
        sr::g_setFor = 0;
        sr::g_trackers.clear();
        sr::g_initArgs.clear();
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
    uint32_t moved = 0, unchanged = 0, badTracker = 0, noPosition = 0, reinit = 0;
    for (const auto& [racer, tracker] : sr::g_trackers) {
        // The first 12 grid slots are the game's own grid, right behind point 0.
        if (racer < 12 || racer >= racers) continue;
        if (!sr::Ram(tracker) || Memory::Read32(tracker + 0x30) != racer) { ++badTracker; continue; }
        // Chosen again every frame: the karts stand on the grid only once the intro has placed them
        // (on the first frames of the scene every CPU's point ahead was point 0).
        float x, y, z;
        if (!sr::KartPosition(racer, x, y, z)) { ++noPosition; continue; }
        uint32_t gridPoint = 0;
        const uint8_t point = uint8_t(StartGrid::RoutePointAt(x, y, z, gridPoint) && gridPoint < sr::g_route.x.size()
                                          ? gridPoint : sr::PointAhead(sr::g_route, x, y, z));
        if (point == sr::g_chosen[racer]) { ++unchanged; continue; }
        ++moved;
        sr::g_chosen[racer] = point;
        Memory::Write8(tracker + sr::kTrackerPoint, point);
        const auto args = sr::g_initArgs.find(tracker);
        if (args != sr::g_initArgs.end()) {
            const CpuContext saved = *ctx;
            ctx->gpr[3] = tracker;
            ctx->gpr[4] = args->second.r4;
            ctx->fpr[1].d = args->second.f1;
            ctx->lr = saved.lr;
            InvokeIndirectCpu(0x8073C644u, ctx);
            *ctx = saved;
            ++reinit;
        }
    }
    static uint32_t s_reports = 0, s_stage = 0xFFFFFFFF;
    if ((moved || badTracker || noPosition || stage != s_stage) && s_reports < 16) {
        ++s_reports;
        s_stage = stage;
        RT_LOGF("start-route", "stage %u: %u CPUs given another route point ahead (%u set up again), %u kept theirs, %u trackers not theirs, %u karts without a position\n",
                stage, moved, reinit, unchanged, badTracker, noPosition);
    }
}
} // namespace StartRoute

// Karts that start out of bounds: past 12 racers the grid (start_grid.cpp) keeps every slot inside
// the checkpoint quads, which are flat, so a slot can stand over a drop, water or a wall and the
// kart falls and respawns at the start line (seen at 1024 racers, GP race 2). For the first
// 20 seconds of a race past 12 racers, a kart that moves more than 1500 units in one frame is
// logged with its grid position; the count is logged at the end of that window.
namespace start_check {
constexpr uint32_t kWindow = 1200;   // race frames
constexpr float kJump = 1500.0f;
uint32_t g_raceinfo = 0, g_lastFrame = 0, g_count = 0, g_logged = 0;
bool g_done = false;
std::vector<std::array<float, 3>> g_last, g_first;
std::vector<uint8_t> g_jumped;
} // namespace start_check

namespace StartCheck {
void RaceFrame(uint32_t raceinfo) {
    namespace sc = start_check;
    namespace sr = start_route;
    const uint32_t stage = Memory::Read32(raceinfo + 0x28), frame = Memory::Read32(raceinfo + 0x20);
    if (stage < 2) { sc::g_raceinfo = 0; return; }
    const uint32_t racedata = Memory::Read32(sr::kRacedata);
    if (!sr::Ram(racedata)) return;
    const uint32_t racers = WideBytes::Read(racedata + 0x24);
    if (racers <= 12 || racers > PlayerSlots::kMaxPlayers) return;
    if (sc::g_raceinfo != raceinfo || frame < sc::g_lastFrame) {
        sc::g_raceinfo = raceinfo;
        sc::g_done = false;
        sc::g_count = 0;
        sc::g_logged = 0;
        sc::g_last.assign(racers, {0, 0, 0});
        sc::g_jumped.assign(racers, 0);
        sc::g_first.assign(racers, {0, 0, 0});
        for (uint32_t r = 0; r < racers; ++r) {
            float x, y, z;
            if (sr::KartPosition(r, x, y, z)) sc::g_last[r] = sc::g_first[r] = {x, y, z};
        }
    }
    sc::g_lastFrame = frame;
    if (sc::g_done) return;
    if (frame > sc::kWindow) {
        sc::g_done = true;
        RT_LOGF("start-check", "%u racers: %u respawned in the first %u frames\n", racers, sc::g_count, sc::kWindow);
        return;
    }
    // MKW100_START_TRACE: a few far-back karts' positions every 10 frames up to frame 460.
    static const bool trace = std::getenv("MKW100_START_TRACE") != nullptr;
    if (trace && frame % 10 == 0 && frame <= 460) {
        for (uint32_t r : {12u, 300u, 500u, 900u}) {
            float x, y, z;
            if (r < racers && sr::KartPosition(r, x, y, z)) RT_LOGF("start-trace", "f%u racer %u (%.0f, %.0f, %.0f)\n", frame, r, x, y, z);
        }
    }
    for (uint32_t r = 0; r < racers; ++r) {
        float x, y, z;
        if (!sr::KartPosition(r, x, y, z)) continue;
        auto& last = sc::g_last[r];
        const float dx = x - last[0], dy = y - last[1], dz = z - last[2];
        if (!sc::g_jumped[r] && std::sqrt(dx * dx + dy * dy + dz * dz) > sc::kJump) {
            sc::g_jumped[r] = 1;
            ++sc::g_count;
            if (sc::g_logged++ < 40) {
                const uint32_t player = PlayerSlots::PlayerAddress(racedata, racedata + 0x20, r);
                const auto& first = sc::g_first[r];
                RT_LOGF("start-check", "racer %u (grid %u) respawned at frame %u: from (%.0f, %.0f, %.0f) to (%.0f, %.0f, %.0f), started at (%.0f, %.0f, %.0f)\n",
                        r, sr::Ram(player) ? WideBytes::Read(player + 0xE1) : 0, frame, last[0], last[1], last[2], x, y, z,
                        first[0], first[1], first[2]);
            }
        }
        last = {x, y, z};
    }
}
} // namespace StartCheck

// Lakitu::Player::StartRespawnAction(this, ...): which code sends a kart back (start-check above
// saw 53 far-back karts at 1024 racers respawned together right after the start). Past 12 racers,
// the first 24 calls are logged with their guest call chain.
extern "C" void StartCheck_LakituStartRespawn_807223a4(CpuContext* ctx) {
    static uint32_t logged = 0;
    const uint32_t racedata = Memory::Read32(start_route::kRacedata);
    if (logged < 24 && start_route::Ram(racedata) && WideBytes::Read(racedata + 0x24) > 12) {
        ++logged;
        uint32_t chain[6] = {ctx->lr, 0, 0, 0, 0, 0};
        uint32_t sp = ctx->gpr[1];
        for (int i = 1; i < 6; ++i) {
            if (sp < 0x80000000u || sp >= 0x81800000u) break;
            sp = Memory::Read32(sp);
            if (sp < 0x80000000u || sp >= 0x81800000u) break;
            chain[i] = Memory::Read32(sp + 4);
        }
        RT_LOGF("start-check", "respawn: lakitu 0x%08X r4 0x%X r5 0x%X from %08X %08X %08X %08X %08X %08X\n", ctx->gpr[3],
                ctx->gpr[4], ctx->gpr[5], chain[0], chain[1], chain[2], chain[3], chain[4], chain[5]);
    }
    MKW_GUEST_NEXT(807223A4)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x807223A4, StartCheck_LakituStartRespawn_807223a4, "StartCheck_LakituStartRespawn_807223a4");

// Kart::Collision::ActivateOOB(this, ...) (0x80573B00): the kart is out of the course and goes back
// 90 frames later. Its callers tell why: Kart::Collision::CheckTriggersAndOOB (0x80571634, a fall
// floor of the course collision), 0x80571D04 (a fall boundary AREA), 0x80571D98, or
// Kart::Collision::UpdateRespawn. Past 12 racers the first 24 calls are logged with the caller and
// the kart's +0x6C AREA index.
extern "C" void StartCheck_ActivateOOB_80573b00(CpuContext* ctx) {
    static uint32_t logged = 0;
    const uint32_t racedata = Memory::Read32(start_route::kRacedata);
    if (logged < 24 && start_route::Ram(racedata) && WideBytes::Read(racedata + 0x24) > 12) {
        ++logged;
        const uint32_t self = ctx->gpr[3];
        uint32_t caller = 0;
        const uint32_t sp = ctx->gpr[1];
        if (sp >= 0x80000000u && sp < 0x81800000u) {
            const uint32_t back = Memory::Read32(sp);
            if (back >= 0x80000000u && back < 0x81800000u) caller = Memory::Read32(back + 4);
        }
        RT_LOGF("start-check", "out of course: collision 0x%08X r4 0x%X r5 0x%X lr %08X caller %08X area %d\n", self,
                ctx->gpr[4], ctx->gpr[5], ctx->lr, caller,
                start_route::Ram(self) ? int(int16_t(Memory::Read16(self + 108))) : -2);
    }
    MKW_GUEST_NEXT(80573B00)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x80573B00, StartCheck_ActivateOOB_80573b00, "StartCheck_ActivateOOB_80573b00");
