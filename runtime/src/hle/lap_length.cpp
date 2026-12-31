// mkw100: the length of a lap, calculated once a step instead of once for every racer.
//
// AI::Manager::Update (0x8073942C) goes through all racers, and for each one 0x8073F43C turns the part of the lap it has driven into a
// distance: that part times KMP::CKPTSection::CalcTotalDistance (0x80512370). That function adds up the distances between all the
// checkpoints of the course, with every branch, each time it is asked. Nothing changes a checkpoint after the course is loaded, so
// within one update it always returns the same number. Here the first racer's answer serves for the others too. It is thrown away at
// the end of the update, so it cannot outlive the course.
//
// With 1,000 racers on an M5 Pro, six kart threads: Coconut Mall 37.7 -> 40.9 steps a second, Luigi Circuit 39.4 -> 40.7.
//
// Most of what is left of 0x8073F43C is waiting for memory: its racer's number is behind four pointers. The wrapper below remembers for
// each racer where they lie and asks for those of the one kAheadPlaces further on. With 10,000 racers that takes the update from 2.6 to
// 1.6 ms. What it remembers is only a hint: where it is out of date, that costs time.
//
// Tests: MKW100_TEST_OLD_LOOPS=1 leaves both out. MKW100_TEST_VERIFY_LOOPS=1 asks the game every time as well and reports a difference.

#include "abi_bridge.h"
#include "guest_flat_memory.h"
#include "guest_function_imports.h"
#include "runtime_log.h"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {
bool g_lapLengthOn = false;       // inside AI::Manager::Update, on the game's thread
uint32_t g_lapLengthSection = 0;  // the CKPTSection whose length is known; 0: none
double g_lapLength = 0.0;

constexpr size_t kAheadPlaces = 10, kAheadMost = 0x100000;
constexpr uint32_t kAheadAgain = 32;  // steps after which a racer's pointers are looked up again
struct LapAhead {
    uint32_t object = 0;
    const uint8_t* lines[5]{};

    // The kart's link, its pointers, its settings and the racer's number there. Nothing in guest memory is trusted.
    void Look() {
        uint32_t address = object + 4;
        for (const uint8_t*& line : lines) {
            line = address != 0 && (address & 3) == 0 ? GuestFlat::HostPointer(address) : nullptr;
            const uint32_t next = line == nullptr ? 0 : uint32_t(line[0]) << 24 | uint32_t(line[1]) << 16 | uint32_t(line[2]) << 8 | line[3];
            address = next == 0 ? 0 : &line == &lines[3] ? next + 0x10 : next;
        }
    }
};
std::vector<LapAhead> g_lapAhead;  // by place in the update
size_t g_lapPlace = 0;
uint32_t g_lapStep = 0;
}  // namespace

// AI::Manager::Update(this), once a step
extern "C" void LapLength_AiManagerUpdate_8073942c(CpuContext* ctx) {
    static const bool old = std::getenv("MKW100_TEST_OLD_LOOPS") != nullptr;
    g_lapLengthSection = 0;
    g_lapPlace = 0;
    ++g_lapStep;
    const struct On {
        On() { g_lapLengthOn = !old; }
        ~On() { g_lapLengthOn = false; }
    } on;
    MKW_GUEST_NEXT(8073942C)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x8073942C, LapLength_AiManagerUpdate_8073942c, "LapLength_AiManagerUpdate_8073942c");

// Once for each racer in there
extern "C" void LapLength_Driven_8073f43c(CpuContext* ctx) {
    if (!g_lapLengthOn || g_lapPlace >= kAheadMost) { MKW_GUEST_NEXT(8073F43C)(ctx); return; }
    const uint32_t object = ctx->gpr[3];
    const size_t place = g_lapPlace++;
    if (place + kAheadPlaces < g_lapAhead.size()) {
        for (const uint8_t* const line : g_lapAhead[place + kAheadPlaces].lines) __builtin_prefetch(line);
    }
    MKW_GUEST_NEXT(8073F43C)(ctx);  // first: now everything looked at below is at hand
    if (place >= g_lapAhead.size()) g_lapAhead.resize(place + 1);
    LapAhead& own = g_lapAhead[place];
    if (own.object == object && (uint32_t(place) + g_lapStep) % kAheadAgain != 0) return;
    own.object = object;
    own.Look();
}
REGISTER_NATIVE_WRAPPER_AS(0x8073F43C, LapLength_Driven_8073f43c, "LapLength_Driven_8073f43c");

// float KMP::CKPTSection::CalcTotalDistance(this). race_oracle.cpp has the wrapper: it does the same inside Raceinfo::Update.
bool LapLength_Known(CpuContext* ctx) {
    static const bool verify = std::getenv("MKW100_TEST_VERIFY_LOOPS") != nullptr;
    if (verify || !g_lapLengthOn || ctx->gpr[3] != g_lapLengthSection) return false;
    ctx->fpr[1].d = g_lapLength;
    return true;
}

// The game was asked for the length of this section.
void LapLength_Answered(CpuContext* ctx, uint32_t section) {
    if (!g_lapLengthOn) return;
    if (section == g_lapLengthSection) {  // MKW100_TEST_VERIFY_LOOPS: known already
        static uint32_t asked = 0, wrong = 0;
        const bool same = std::memcmp(&ctx->fpr[1].d, &g_lapLength, sizeof(double)) == 0;
        wrong += !same;
        if (++asked == 1 || (!same && wrong < 20) || asked % 100000 == 0) RT_LOGF("lap-length", "%u answers compared, %u wrong\n", asked, wrong);
        ctx->fpr[1].d = g_lapLength;
        return;
    }
    g_lapLengthSection = section;
    g_lapLength = ctx->fpr[1].d;
}
