// mkw100 debugging: a hardware write watch on one guest word, for stray writes (memory stomps).
//
// MKW100_WATCH_WRITE=<guest address> watches the aligned word there; MKW100_WATCH_ARM=<value> waits
// until the word holds that value (an object's vtable, say) before arming; MKW100_WATCH_RACE=<n>
// arms only in the series' n-th race. Checked once a race
// frame (race_oracle.cpp). Armed, every host thread gets the x64 debug registers on the word (and
// its uncached 0xC0000000 and physical 0x00000000 aliases); each write logs the new value and the
// host stack, named through the translated function registry ([write-watch] in the log). Without
// the variable nothing happens. Windows only.

#include "write_watch.h"

#include "abi_bridge.h"
#include "guest_abi/dispatch.h"
#include "guest_abi/flat_memory.h"
#include "memory.h"
#include "runtime_log.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#include <tlhelp32.h>
#endif

namespace write_watch {

uint32_t g_address = 0;   // the watched word, 0 when off
uint32_t g_arm = 0;
bool g_hasArm = false;
bool g_read = false;
bool g_armed = false;
uint32_t g_last = 0;
uint32_t g_changes = 0;
uint32_t g_onlyRace = 0;  // MKW100_WATCH_RACE: arm only in that race of the series (1 = first)
uint32_t g_race = 0;
uint32_t g_lastStage = 0xFFFFFFFF;
std::atomic<uint32_t> g_hits{0};
constexpr uint32_t kMaxHits = 64;

uint32_t ParseHex(const char* s) { return s ? uint32_t(std::strtoul(s, nullptr, 0)) : 0; }

#ifdef _WIN32
void* g_handler = nullptr;

void Name(uint64_t rip, char* out, size_t size) {
    if (auto info = FindTranslatedFunctionByHostAddress(uintptr_t(rip)); info && info->name && *info->name) {
        std::snprintf(out, size, "%s+0x%llX", info->name,
                      (unsigned long long)(rip - reinterpret_cast<uint64_t>(info->entryPoint)));
        return;
    }
    HMODULE module = nullptr;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(rip), &module) && module) {
        std::snprintf(out, size, "module %p+0x%llX", (void*)module,
                      (unsigned long long)(rip - reinterpret_cast<uint64_t>(module)));
        return;
    }
    std::snprintf(out, size, "0x%llX", (unsigned long long)rip);
}

LONG CALLBACK Handler(EXCEPTION_POINTERS* info) {
    if (info->ExceptionRecord->ExceptionCode != EXCEPTION_SINGLE_STEP) return EXCEPTION_CONTINUE_SEARCH;
    CONTEXT* c = info->ContextRecord;
    if ((c->Dr6 & 0x7) == 0) return EXCEPTION_CONTINUE_SEARCH;
    c->Dr6 = 0;
    const uint32_t hit = ++g_hits;
    if (hit > kMaxHits) return EXCEPTION_CONTINUE_EXECUTION;
    const uint32_t value = Memory::Read32(g_address);
    std::fprintf(stderr, "[write-watch] hit %u: word 0x%08X = 0x%08X (thread %lu)\n", hit, g_address, value,
                 GetCurrentThreadId());
    CONTEXT w = *c;
    const uint64_t rspHigh = w.Rsp + (uint64_t(8) << 20);
    for (int depth = 0; depth < 14 && w.Rip > 0x10000; ++depth) {
        char name[256];
        Name(w.Rip, name, sizeof(name));
        std::fprintf(stderr, "[write-watch]   #%d %s\n", depth, name);
        DWORD64 imageBase = 0;
        PRUNTIME_FUNCTION fn = RtlLookupFunctionEntry(w.Rip, &imageBase, nullptr);
        const uint64_t prevRsp = w.Rsp;
        if (fn == nullptr) {
            w.Rip = *reinterpret_cast<const uint64_t*>(w.Rsp);
            w.Rsp += 8;
        } else {
            void* handlerData = nullptr;
            DWORD64 establisher = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, imageBase, w.Rip, fn, &w, &handlerData, &establisher, nullptr);
        }
        if (w.Rsp <= prevRsp || w.Rsp >= rspHigh) break;
    }
    std::fflush(stderr);
    return EXCEPTION_CONTINUE_EXECUTION;
}

// Sets DR0-2 on every thread of the process but the one doing it (a helper, so the game thread
// is a waiting thread that can be suspended).
void ArmAllThreads() {
    const DWORD self = GetCurrentThreadId();
    const DWORD pid = GetCurrentProcessId();
    const uint64_t base = reinterpret_cast<uint64_t>(MKW_FLAT_GUEST_BASE);
    const uint32_t offset = g_address & 0x3FFFFFFF;
    const uint64_t addresses[3] = {base + g_address, base + (0xC0000000u | offset), base + offset};
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) return;
    THREADENTRY32 te{};
    te.dwSize = sizeof(te);
    uint32_t armed = 0;
    for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te)) {
        if (te.th32OwnerProcessID != pid || te.th32ThreadID == self) continue;
        HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_SET_CONTEXT, FALSE, te.th32ThreadID);
        if (h == nullptr) continue;
        if (SuspendThread(h) != DWORD(-1)) {
            CONTEXT c{};
            c.ContextFlags = CONTEXT_DEBUG_REGISTERS;
            if (GetThreadContext(h, &c)) {
                c.Dr0 = addresses[0];
                c.Dr1 = addresses[1];
                c.Dr2 = addresses[2];
                // L0-L2 on; RW = 01 (writes), LEN = 11 (4 bytes) for each.
                c.Dr7 = 0x15 | (0xDull << 16) | (0xDull << 20) | (0xDull << 24);
                armed += SetThreadContext(h, &c) ? 1 : 0;
            }
            ResumeThread(h);
        }
        CloseHandle(h);
    }
    CloseHandle(snap);
    std::fprintf(stderr, "[write-watch] armed on %u threads\n", armed);
    std::fflush(stderr);
}
#endif

} // namespace write_watch

namespace WriteWatch {
void RaceFrame(uint32_t raceinfo) {
    namespace ww = write_watch;
    if (!ww::g_read) {
        ww::g_read = true;
        ww::g_address = ww::ParseHex(std::getenv("MKW100_WATCH_WRITE")) & ~3u;
        if (const char* arm = std::getenv("MKW100_WATCH_ARM")) { ww::g_arm = ww::ParseHex(arm); ww::g_hasArm = true; }
        ww::g_onlyRace = ww::ParseHex(std::getenv("MKW100_WATCH_RACE"));
        if (ww::g_address) {
            std::fprintf(stderr, "[write-watch] watching 0x%08X%s\n", ww::g_address, ww::g_hasArm ? " (arms on value)" : "");
            ww::g_last = Memory::Read32(ww::g_address);
        }
    }
    if (ww::g_address == 0) return;
    const uint32_t stage = Memory::Read32(raceinfo + 0x28);
    if (stage < 2 && (ww::g_lastStage == 0xFFFFFFFF || ww::g_lastStage >= 2)) {
        ++ww::g_race;
        std::fprintf(stderr, "[write-watch] race %u begins\n", ww::g_race);
    }
    ww::g_lastStage = stage;
    const uint32_t value = Memory::Read32(ww::g_address);
    if (value != ww::g_last && ww::g_changes < 200) {
        ++ww::g_changes;
        std::fprintf(stderr, "[write-watch] frame %u stage %u: 0x%08X -> 0x%08X\n", Memory::Read32(raceinfo + 0x20),
                     Memory::Read32(raceinfo + 0x28), ww::g_last, value);
        std::fflush(stderr);
    }
    ww::g_last = value;
#ifdef _WIN32
    if (ww::g_armed || (ww::g_hasArm && value != ww::g_arm)) return;
    if (ww::g_onlyRace != 0 && ww::g_race != ww::g_onlyRace) return;
    ww::g_armed = true;
    if (ww::g_handler == nullptr) ww::g_handler = AddVectoredExceptionHandler(1, ww::Handler);
    std::thread(ww::ArmAllThreads).join();
#else
    (void)raceinfo;
#endif
}
} // namespace WriteWatch
