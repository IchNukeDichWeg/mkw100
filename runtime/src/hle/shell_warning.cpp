// mkw100: the warning beep of a blue or red shell for an online player who is not the host.
//
// A shell on its way to a racer beeps (Audio::ItemWarningMgr::PlayTargetedWarning 0x806F7828, sound 0x118, from 6000 units on, louder
// and faster as it comes closer) if that racer has a screen: ObjKouraTogezo::Update (0x807AD118) and ObjKouraRed::Update (0x807AA87C)
// ask Racedata for the racer's local player number, -1 for a computer. Online every client has racer 0 as the real local racer
// (netplay.h), so a joiner heard the shells after the host's racer and none after their own.
//
// Here a joiner's game leaves out the beep for racer 0, and plays it after the shell's update when the shell is after the joiner's own
// racer, by the game's own conditions. Only sound: nothing the race reads is written, so all clients stay the same. Offline and on the
// host both functions run as they are.

#include "abi_bridge.h"
#include "guest_abi/wide_bytes.h"
#include "guest_function_imports.h"
#include "hle/netplay.h"
#include "memory.h"
#include "runtime_log.h"

#include <cmath>
#include <cstdint>
#include <cstdlib>

namespace {

constexpr uint32_t kWarnMgr = 0x809C2320;          // Audio::ItemWarningMgr*: warnings from +0x14, one a screen
constexpr uint32_t kWarnKartManager = 0x809C18F8;  // Kart::Manager*: karts +0x20
constexpr uint32_t kWarnPosition = 0x44;           // Item::Obj
constexpr uint32_t kWarnTargetItems = 0x280;       // the Item::Player it follows, or 0; its racer +0x18
constexpr uint32_t kWarnTargetFound = 0x2A8;       // u8
constexpr uint32_t kWarnBlueTargetAt = 0x29C;      // where the followed racer is
constexpr uint32_t kWarnRedDistance = 0x284;       // float
constexpr uint32_t kWarnBlueState = 0x2C0;         // u16: 6 is the explosion
constexpr uint32_t kWarnBlueTarget = 0x2EC;        // the racer it flies to along the course

bool g_warnOwn = false;  // the beep comes from here; game thread only

// Whether this game shows a racer who is not the race's real local one.
bool WarnJoiner() {
    return Netplay::Active() && Netplay::OwnView() && Netplay::LocalSlot() != Netplay::LocalRacer();
}

struct WarnPoint { float x, y, z; };
WarnPoint WarnRead(uint32_t a) { return {Memory::ReadFloat32(a), Memory::ReadFloat32(a + 4), Memory::ReadFloat32(a + 8)}; }

bool WarnKartPosition(uint32_t racer, WarnPoint& out) {
    const uint32_t manager = Memory::Read32(kWarnKartManager);
    const uint32_t karts = Memory::IsObjectRam(manager) ? Memory::Read32(manager + 0x20) : 0;
    uint32_t p = Memory::IsObjectRam(karts) ? Memory::Read32(karts + 4 * racer) : 0;
    for (const uint32_t next : {0x0u, 0x8u, 0x90u, 0x4u}) {  // kart, its parts, body, physics holder, physics
        if (!Memory::IsObjectRam(p)) return false;
        p = Memory::Read32(p + next);
    }
    if (!Memory::IsObjectRam(p)) return false;
    out = WarnRead(p + 0x68);
    return true;
}

// The racer whose items the shell follows, or -1.
int64_t WarnFollowed(uint32_t shell) {
    const uint32_t items = Memory::Read32(shell + kWarnTargetItems);
    return Memory::IsObjectRam(items) ? int64_t(WideBytes::Read(items + 0x18)) : -1;
}

void WarnPlay(CpuContext* ctx, float distance, const char* what) {
    const uint32_t manager = Memory::Read32(kWarnMgr);
    if (!Memory::IsObjectRam(manager)) return;
    CpuContext call = *ctx;
    call.gpr[3] = manager + 0x14;  // screen 0: the only one
    call.fpr[1].d = distance;
    g_warnOwn = true;
    InvokeIndirectCpu(0x806F7828, &call);  // PlayTargetedWarning(this, distance): checks the distance and whether the racer has finished
    g_warnOwn = false;
    static uint32_t frames = 0;
    if (distance < 6000.0f && (frames++ & 255) == 0) RT_LOGF("shell-warning", "a %s shell comes for racer %u\n", what, Netplay::LocalSlot());
}

// MKW100_TRACE_SOUND=1: what becomes of the beep. The handle (+0x8) holds the sound while it plays; a sound that is pushed out of its
// place leaves it empty, and the next call starts it again.
void WarnTrace(uint32_t warning, uint32_t before, float distance) {
    static const bool on = [] { const char* v = std::getenv("MKW100_TRACE_SOUND"); return v && *v && *v != '0'; }();
    if (!on || !(distance < 6000.0f)) return;
    static uint32_t calls = 0, silent = 0, starts = 0;
    ++calls;
    const uint32_t after = Memory::Read32(warning + 0x8);
    if (after == 0) ++silent;
    else if (before == 0) ++starts;
    if (before == 0 || after == 0 || calls % 30 == 0) {
        RT_LOGF("shell-warning", "call %u, distance %.0f: %s (so far %u starts, %u calls without a sound)\n", calls, double(distance),
                after == 0 ? "NO SOUND" : before == 0 ? "starts" : "plays on", starts, silent);
    }
}

} // namespace

extern "C" void ShellWarning_PlayTargeted_806f7828(CpuContext* ctx) {
    if (!g_warnOwn && WarnJoiner()) return;  // racer 0's
    const uint32_t warning = ctx->gpr[3], before = Memory::Read32(warning + 0x8);
    const float distance = float(ctx->fpr[1].d);
    MKW_GUEST_NEXT(806F7828)(ctx);
    WarnTrace(warning, before, distance);
}
REGISTER_NATIVE_WRAPPER_AS(0x806F7828, ShellWarning_PlayTargeted_806f7828, "ShellWarning_PlayTargeted_806f7828");

// Item::ObjKouraTogezo::Update(this)
extern "C" void ShellWarning_Blue_807ad118(CpuContext* ctx) {
    const uint32_t shell = ctx->gpr[3];
    MKW_GUEST_NEXT(807AD118)(ctx);
    if (!WarnJoiner() || Memory::Read16(shell + kWarnBlueState) == 6) return;
    const uint32_t own = Netplay::LocalSlot();
    const WarnPoint at = WarnRead(shell + kWarnPosition);
    WarnPoint to{};
    const int64_t followed = Memory::Read8(shell + kWarnTargetFound) != 0 ? WarnFollowed(shell) : -1;
    if (followed >= 0) {
        if (followed != own) return;
        to = WarnRead(shell + kWarnBlueTargetAt);
    } else {  // still along the course: within 8000 units on the map and 1000 in height
        if (WideBytes::Read(shell + kWarnBlueTarget) != own || !WarnKartPosition(own, to)) return;
        if (std::hypot(at.x - to.x, at.z - to.z) >= 8000.0f || std::fabs(at.y - to.y) >= 1000.0f) return;
    }
    WarnPlay(ctx, std::hypot(at.x - to.x, at.y - to.y, at.z - to.z), "blue");
}
REGISTER_NATIVE_WRAPPER_AS(0x807AD118, ShellWarning_Blue_807ad118, "ShellWarning_Blue_807ad118");

// Item::ObjKouraRed::Update(this)
extern "C" void ShellWarning_Red_807aa87c(CpuContext* ctx) {
    const uint32_t shell = ctx->gpr[3];
    MKW_GUEST_NEXT(807AA87C)(ctx);
    if (!WarnJoiner() || WarnFollowed(shell) != Netplay::LocalSlot()) return;
    WarnPlay(ctx, Memory::ReadFloat32(shell + kWarnRedDistance), "red");
}
REGISTER_NATIVE_WRAPPER_AS(0x807AA87C, ShellWarning_Red_807aa87c, "ShellWarning_Red_807aa87c");
