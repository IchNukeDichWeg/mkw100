// mkw100 tests: MKW100_TEST_FALLS=<steps> logs every fall out of the course: the steps of the fall, of the respawn and of the landing,
// and how long each effect of the racer that ran at the respawn goes on after it (at most <steps>, 600 if less than 60). Only reads.
// MKW100_TEST_FALL_AT=<racer>,<race step>,<again after> sends that racer off the course, in an online race the same on every PC that has it set.
//
// The game (Effects::Player, "holder" here): Kart::Collision::ActivateOOB (0x80573B00) asks 0x806AB6B0 for the fall's effect. By the kind
// of floor that is a splash, or the counter +0x64 goes from -1 to 0 and UpdateValues counts it up to +0x60; from there Create228Effect
// (0x8069E8AC) runs the effect +0x228 while the kart is far enough below the height +0x70 of its fall. Kart::Movement::DoRespawn
// (0x80584334) sets the mark +0x69: the holder's next update ends the effect, sets +0x70 to 0 and clears the mark. The counter goes back to
// -1, and the marks +0x79 to +0x7C to 0, only after the landing (0x806B2964).

#include "fall_trace.h"
#include "guest_abi/wide_bytes.h"
#include "abi_bridge.h"
#include "guest_function_imports.h"
#include "memory.h"
#include "runtime_log.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

constexpr uint32_t kFallRaceinfo = 0x809BD730, kFallCollision = 0x809C3BDC;  // Raceinfo*: race step +0x20, stage +0x28; the last floor hit: u16 kind +4
constexpr uint32_t kFallSlots = 92, kFallFirstSlot = 0x1F0;                  // the holder's effects, one pointer each, up to +0x360
constexpr uint32_t kFallBurn = (0x228 - kFallFirstSlot) / 4;

enum FallPhase : uint8_t { kFallNone, kFallFalling, kFallBack };
struct FallAsk { uint32_t calls = 0, leftOut = 0; uint16_t kind = 0; bool mark = false; };  // 0x806AB6B0 since the last step
struct Fall {
    FallPhase phase = kFallNone;
    bool oob = false, hiddenFall = false, hiddenBack = false, clippedBack = false, markLast = false, kept = false;
    bool running[kFallSlots] = {}, follow[kFallSlots] = {}, began[kFallSlots] = {};
    uint16_t active[kFallSlots] = {}, fading[kFallSlots] = {};  // steps after the respawn in which it still emits; in which only its particles are left
    uint32_t fallStep = 0, backStep = 0, landStep = 0, hiddenSteps = 0, markSteps = 0;
    uint32_t burnFirst = 0, burnSteps = 0, burnLast = 0, burnAgain = 0, burnAgainLast = 0, seenBurn = 0;  // +0x228 before the respawn; anew after it; after it while in view
    int32_t counterFall = -1, counterBack = -1;
    float yFall = 0, yBack = 0, startBack = 0;
    FallAsk ask;
};
std::vector<Fall> g_falls;
std::unordered_map<uint32_t, FallAsk> g_fallAsks;  // by holder
std::mutex g_fallLock;                             // karts ask from several threads
uint32_t g_fallLast = 0;

// Every burn effect ever lit, by its own nw4r object and number, whether its racer still points to it or not.
struct Fire { uint32_t object, id, racer, born, lost = 0, put = 0; float y = 0; };  // lost: first step without its racer's handle; put: respawn of its racer since
std::vector<Fire> g_fires;
uint32_t g_firesLit = 0, g_firesMost = 0;

uint32_t FallSteps() {
    static const uint32_t steps = [] {
        const char* v = std::getenv("MKW100_TEST_FALLS");
        const int n = v ? std::atoi(v) : 0;
        return n <= 0 ? 0u : n < 60 ? 600u : uint32_t(std::min(n, 60000));
    }();
    return steps;
}

// 0: does not run, 1: emits, 2: has ended, its last particles are still there
uint32_t FallEffect(uint32_t holder, uint32_t slot) {
    const uint32_t effect = Memory::Read32(holder + kFallFirstSlot + 4 * slot);
    if (!Memory::IsObjectRam(effect)) return 0;
    const uint32_t object = Memory::Read32(effect + 0x78);
    if (!Memory::IsObjectRam(object) || Memory::Read32(object + 8) != Memory::Read32(effect + 0x74)) return 0;
    const uint32_t state = Memory::Read32(object + 0xC);
    return state == 1 || state == 2 ? state : 0;
}

struct FallKart { uint32_t flags4 = 0, flagsC = 0; float y = 0; bool clipped = false; };
bool FallLook(uint32_t holder, FallKart& k) {
    const uint32_t link = Memory::Read32(holder + 0x118), parts = Memory::IsObjectRam(link) ? Memory::Read32(link) : 0;
    if (!Memory::IsObjectRam(parts)) return false;
    const uint32_t status = Memory::Read32(parts + 4), body = Memory::Read32(Memory::Read32(Memory::Read32(parts + 8) + 0x90) + 4);
    k.flags4 = Memory::Read32(status + 4);
    k.flagsC = Memory::Read32(status + 0xC);
    k.y = Memory::ReadFloat32(body + 0x6C);
    k.clipped = (Memory::Read8(Memory::Read32(parts + 0x50) + 0x20) & 1) != 0;
    return true;
}

void FireEnd(const Fire& f, uint32_t step, const char* how) {
    RT_LOGF("falls", "fire of r%u lit %u %s %u: lived %u | racer put back %u, lived %u after it | without a handle from %u, for %u | at %.0f %.0f %.0f\n", f.racer, f.born,
            how, step, step - f.born, f.put, f.put ? step - f.put : 0, f.lost, f.lost ? step - f.lost : 0, Memory::ReadFloat32(f.object + 0x60), f.y, Memory::ReadFloat32(f.object + 0x80));
}

// After the racers' effects of a step: new fires, and what became of the others.
void FireStep(uint32_t holders, uint32_t count, uint32_t step) {
    for (std::size_t n = 0; n < g_fires.size();) {
        Fire& f = g_fires[n];
        const uint32_t state = Memory::Read32(f.object + 0xC);
        if (Memory::Read32(f.object + 8) != f.id || (state != 1 && state != 2)) {
            FireEnd(f, step, "gone");
            f = g_fires.back();
            g_fires.pop_back();
            continue;
        }
        const uint32_t effect = Memory::Read32(Memory::Read32(holders + 4 * f.racer) + 0x228);
        const bool held = Memory::Read32(effect + 0x78) == f.object && Memory::Read32(effect + 0x74) == f.id;
        if (!held && f.lost == 0) f.lost = step;
        f.y = Memory::ReadFloat32(f.object + 0x70);
        ++n;
    }
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t h = Memory::Read32(holders + 4 * i);
        if (!Memory::IsObjectRam(h) || FallEffect(h, kFallBurn) == 0) continue;
        const uint32_t effect = Memory::Read32(h + 0x228), object = Memory::Read32(effect + 0x78), id = Memory::Read32(effect + 0x74);
        if (std::any_of(g_fires.begin(), g_fires.end(), [&](const Fire& f) { return f.object == object && f.id == id; })) continue;
        g_fires.push_back({object, id, i, step});
        ++g_firesLit;
    }
    g_firesMost = std::max(g_firesMost, uint32_t(g_fires.size()));
    if (step % 600 == 0) {
        uint32_t lost = 0, old = 0;
        for (const Fire& f : g_fires) {
            lost += f.lost != 0;
            old += f.put != 0;
            if (f.put != 0) RT_LOGF("falls", "still burns: fire of r%u lit %u, racer put back %u, %u steps ago, at %.0f %.0f %.0f\n", f.racer, f.born, f.put, step - f.put,
                                    Memory::ReadFloat32(f.object + 0x60), f.y, Memory::ReadFloat32(f.object + 0x80));
        }
        RT_LOGF("falls", "fires at step %u: %u burn now, %u without a handle, %u of racers already put back; lit so far %u, most at once %u\n", step,
                uint32_t(g_fires.size()), lost, old, g_firesLit, g_firesMost);
    }
}

void FallReport(uint32_t racer, Fall& f, uint32_t step, const char* why) {
    std::string slots;
    char text[64];
    for (uint32_t s = 0; s < kFallSlots; ++s) {
        if (!f.running[s]) continue;
        std::snprintf(text, sizeof text, " %s0x%X:%u+%u", f.began[s] ? "*" : "", kFallFirstSlot + 4 * s, f.active[s], f.fading[s]);
        slots += text;
    }
    RT_LOGF("falls", "r%u fall %u back %u land %u end %u (%s) | asked %u leftout %u kind 0x%X mark %d | hidden %d/%d clipped %d hiddensteps %u | counter %d/%d "
                     "y %.0f/%.0f start %.0f | markwaited %u | burn first %u steps %u last %u again %u last %u inview %u | after%s\n",
            racer, f.fallStep, f.backStep, f.landStep, step, why, f.ask.calls, f.ask.leftOut, f.ask.kind, f.ask.mark ? 1 : 0, f.hiddenFall, f.hiddenBack, f.clippedBack,
            f.hiddenSteps, f.counterFall, f.counterBack, f.yFall, f.yBack, f.startBack, f.markSteps, f.burnFirst, f.burnSteps, f.burnLast, f.burnAgain, f.burnAgainLast,
            f.seenBurn, slots.empty() ? " nothing" : slots.c_str());
}

}  // namespace

bool FallTrace_On() { return FallSteps() != 0; }

void FallTrace_RaceFrame(CpuContext* ctx, uint32_t raceinfo) {
    static const struct At { unsigned racer = 0, first = 0, again = 0; bool on = false; } at = [] {
        At a;
        const char* v = std::getenv("MKW100_TEST_FALL_AT");
        a.on = v && std::sscanf(v, "%u,%u,%u", &a.racer, &a.first, &a.again) == 3 && a.again != 0;
        return a;
    }();
    if (!at.on || Memory::Read32(raceinfo + 0x28) != 2) return;
    const uint32_t step = Memory::Read32(raceinfo + 0x20), racers = Memory::Read32(0x809C18F8);  // Kart::Manager*: karts +0x20, how many +0x24
    if (step < at.first || (step - at.first) % at.again != 0 || !Memory::IsObjectRam(racers) || at.racer >= Memory::Read8(racers + 0x24)) return;
    const uint32_t kart = Memory::Read32(Memory::Read32(racers + 0x20) + 4 * at.racer), parts = Memory::IsObjectRam(kart) ? Memory::Read32(kart) : 0;
    const uint32_t collision = Memory::IsObjectRam(parts) ? Memory::Read32(parts + 0x30) : 0;
    if (!Memory::IsObjectRam(collision)) return;
    RT_LOGF("falls", "race step %u: racer %u is sent off the course (test)\n", step, at.racer);
    const CpuContext saved = *ctx;
    ctx->gpr[1] -= 0x40;
    ctx->gpr[3] = collision;
    ctx->gpr[4] = ctx->gpr[5] = ctx->gpr[6] = ctx->gpr[7] = 0;
    InvokeIndirectCpu(0x80573B00, ctx);  // Kart::Collision::ActivateOOB
    *ctx = saved;
}

// 0x806AB6B0 was called for this holder; leftOut: the gate did not pass it on.
void FallTrace_Asked(uint32_t holder, bool leftOut) {
    if (FallSteps() == 0) return;
    const uint32_t floor = Memory::Read32(kFallCollision);
    const uint16_t kind = Memory::IsObjectRam(floor) ? Memory::Read16(floor + 4) : 0;
    const std::lock_guard<std::mutex> lock(g_fallLock);
    FallAsk& a = g_fallAsks[holder];
    ++a.calls;
    a.leftOut += leftOut;
    a.kind = kind;
}

// Around Effects::Mgr::Update (manager: racers +0x0, holders +0x68).
void FallTrace_Step(uint32_t manager, bool begins) {
    const uint32_t most = FallSteps(), info = most != 0 ? Memory::Read32(kFallRaceinfo) : 0;
    if (!Memory::IsObjectRam(info) || Memory::Read32(info + 0x28) < 1) return;
    const uint32_t step = Memory::Read32(info + 0x20), count = Memory::Read32(manager), holders = Memory::Read32(manager + 0x68);
    if (!Memory::IsObjectRam(holders)) return;
    if (g_falls.size() != count || step < g_fallLast) {
        g_falls.assign(count, Fall{});
        g_fires.clear();
        const uint32_t h = Memory::Read32(holders);
        RT_LOGF("falls", "%u racers, step %u, course 0x%X: kinds splash %u 0x14D %u burn %u, +0x14A %u +0x14B %u, counter up to %d, burn effect %s\n", count, step,
                Memory::Read32(Memory::Read32(0x809BD728) + 0xB68), Memory::Read8(h + 0x14C), Memory::Read8(h + 0x14D), Memory::Read8(h + 0x14E), Memory::Read8(h + 0x14A),
                Memory::Read8(h + 0x14B), int(Memory::Read32(h + 0x60)), Memory::Read32(h + 0x228) != 0 ? "there" : "none");
    }
    g_fallLast = step;
    std::unordered_map<uint32_t, FallAsk> asks;
    if (begins) {
        const std::lock_guard<std::mutex> lock(g_fallLock);
        asks.swap(g_fallAsks);
    }
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t h = Memory::Read32(holders + 4 * i);
        FallKart k;
        Fall& f = g_falls[i];
        if (!Memory::IsObjectRam(h) || !FallLook(h, k)) continue;
        const bool mark = Memory::Read8(h + 0x69) != 0, hidden = Memory::Read8(h + 7) != 0;
        if (begins) {
            const bool oob = (k.flags4 & 0x10) != 0;
            if (oob && !f.oob) {
                if (f.phase == kFallBack) FallReport(i, f, step, "next fall");
                f = Fall{};
                f.phase = kFallFalling;
                f.fallStep = step;
                f.hiddenFall = hidden;
                f.yFall = k.y;
                f.counterFall = int32_t(Memory::Read32(h + 0x64));
                for (uint32_t s = 0; s < kFallSlots; ++s) f.follow[s] = FallEffect(h, s) != 0;  // ran before the fall
            }
            if (const auto a = asks.find(h); a != asks.end() && f.phase == kFallFalling) {
                if (f.ask.calls == 0) f.ask.kind = a->second.kind;
                f.ask.calls += a->second.calls;
                f.ask.leftOut += a->second.leftOut;
            }
            if (f.phase == kFallFalling && (Memory::Read8(h + 0x79) != 0 || Memory::Read8(h + 0x7A) != 0)) f.ask.mark = true;
            f.oob = oob;
            if (mark && !f.markLast) {  // DoRespawn since the last step
                if (f.phase != kFallFalling) { f.markLast = mark; continue; }
                f.phase = kFallBack;
                f.backStep = step;
                f.yBack = k.y;
                f.startBack = Memory::ReadFloat32(h + 0x70);
                f.counterBack = int32_t(Memory::Read32(h + 0x64));
                f.clippedBack = k.clipped;
                for (Fire& fire : g_fires) {
                    if (fire.racer == i && fire.put == 0) fire.put = step;
                }
                for (uint32_t s = 0; s < kFallSlots; ++s) {
                    f.running[s] = FallEffect(h, s) != 0;
                    f.began[s] = f.running[s] && f.fallStep != 0 && !f.follow[s];
                    f.follow[s] = f.running[s];
                }
            }
            f.markLast = mark;
            continue;
        }
        f.markLast = mark;  // still set: this step left the holder out
        if (f.phase == kFallNone) continue;
        const uint32_t burn = FallEffect(h, kFallBurn);
        f.hiddenSteps += hidden;
        if (f.phase == kFallFalling) {
            if (burn != 0) { if (f.burnSteps++ == 0) f.burnFirst = step; f.burnLast = step; }
            continue;
        }
        if (step == f.backStep) f.hiddenBack = hidden;  // as the manager has just found it
        f.markSteps += mark;
        f.seenBurn += burn != 0 && !hidden && !k.clipped;
        if (f.landStep == 0 && (k.flagsC & 0x6000) == 0) f.landStep = step;
        bool any = false;
        for (uint32_t s = 0; s < kFallSlots; ++s) {
            if (!f.follow[s]) continue;
            const uint32_t state = FallEffect(h, s);
            if (state == 0) { f.follow[s] = false; continue; }
            ++(state == 1 ? f.active : f.fading)[s];
            any = any || f.began[s];
        }
        if (burn != 0 && !f.follow[kFallBurn]) { ++f.burnAgain; f.burnAgainLast = step; any = true; }
        if (step - f.backStep >= most || (!any && f.landStep != 0 && step - f.landStep >= 120)) {
            FallReport(i, f, step, any ? "still running" : "ended");
            f.phase = kFallNone;
        }
    }
    if (!begins) FireStep(holders, count, step);
}
