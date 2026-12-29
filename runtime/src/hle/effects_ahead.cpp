// mkw100: Effects::Mgr::Update without waiting for memory at each kart.
//
// Every step it updates the effects of all karts one after the other (Effects::Player::Update): where the kart is and how it moves,
// then about a dozen effects such as the star, lightning and Bullet Bill, nearly all of them off. That reads some forty places in
// memory per kart, most of them through several pointers in a row, and with 1024 racers none of it is in the processor's cache any
// more. The karts come in the same order every step: the wrappers below remember where the data of each one is and ask for that of
// the one kEffectsAheadPlaces further on, then call the game's function as it is.
//
// They read guest memory and never write it. What they remember is only a hint: where it is out of date, that costs time.
//
// Tests: MKW100_TEST_OLD_LOOPS=1 leaves it out. At 1024 racers on an M5 Pro the karts' part takes 10 to 13% less time with it. The rest is
// not waiting any more but calculating (UpdateValues alone is half of it).

#include "abi_bridge.h"
#include "guest_flat_memory.h"
#include "guest_function_imports.h"

#include <cstdint>
#include <cstdlib>
#include <vector>

namespace {

constexpr size_t kEffectsAheadPlaces = 4, kEffectsAheadLines = 96, kEffectsAheadMost = 0x10000;
constexpr uint32_t kEffectsAheadAgain = 16;  // steps after which a kart's data is looked up again
#if defined(__APPLE__) && defined(__aarch64__)
constexpr uint32_t kEffectsAheadLine = 128;
#else
constexpr uint32_t kEffectsAheadLine = 64;
#endif

// Effects::Player: pointers to the effects that it looks at in every step
constexpr uint32_t kEffectsAheadEffects[] = {516, 528, 532, 536, 560, 564, 568, 572, 576, 580, 584, 636};

struct EffectsAheadKart {
    uint32_t player = 0, count = 0;
    const uint8_t* lines[kEffectsAheadLines];

    void Add(uint32_t address, uint32_t size = 4) {
        if (address == 0) return;
        const uint64_t end = uint64_t(address) + size;  // 64 bits: a broken pointer may lie at the very end
        for (uint64_t at = address & ~(kEffectsAheadLine - 1); at < end; at += kEffectsAheadLine) {
            const uint8_t* host = GuestFlat::HostPointer(uint32_t(at));
            bool known = host == nullptr || count == kEffectsAheadLines;
            for (uint32_t i = 0; i < count && !known; ++i) known = lines[i] == host;
            if (!known) lines[count++] = host;
        }
    }
    // Remembers object +offset and returns the pointer there. Nothing in guest memory is trusted: 0 where there is none.
    uint32_t Follow(uint32_t object, uint32_t offset) {
        const uint32_t address = object + offset;
        const uint8_t* host = object != 0 && (address & 3) == 0 ? GuestFlat::HostPointer(address) : nullptr;
        if (host == nullptr) return 0;
        Add(address);
        return uint32_t(host[0]) << 24 | uint32_t(host[1]) << 16 | uint32_t(host[2]) << 8 | host[3];
    }
    void Part(uint32_t object, uint32_t offset, uint32_t size) {
        if (object != 0) Add(object + offset, size);
    }

    void Look() {
        count = 0;
        const uint32_t kart = Follow(Follow(player, 280), 0);
        Part(player, 0, 384);
        Part(player, 496, 172);
        Part(player, 1740, 432);
        Part(player, 2732, 28);
        Part(Follow(kart, 4), 4, 12);
        const uint32_t body = Follow(Follow(kart, 8), 144);
        Part(body, 156, 48);
        const uint32_t physics = Follow(body, 4);
        Part(physics, 104, 12);
        Part(physics, 212, 12);
        const uint32_t item = Follow(kart, 20);
        Part(item, 213, 1);
        Part(item, 328, 1);
        Follow(Follow(item, 740), 0);
        const uint32_t movement = Follow(kart, 40);
        Part(movement, 24, 12);
        Part(movement, 356, 12);
        Follow(Follow(kart, 44), 28);
        Part(Follow(kart, 80), 32, 4);
        for (const uint32_t offset : kEffectsAheadEffects) {
            const uint32_t effect = Follow(player, offset);
            Follow(effect, 0);
            Part(Follow(effect, 120), 8, 8);  // its emitter
        }
    }
};

std::vector<EffectsAheadKart> g_effectsAheadKarts;
size_t g_effectsAheadPlace = 0;
bool g_effectsAheadOn = false;  // inside Mgr::Update
uint32_t g_effectsAheadStep = 0;

}  // namespace

// Effects::Mgr::Update(this), once per step
extern "C" void EffectsAhead_MgrUpdate_8067cb88(CpuContext* ctx) {
    static const bool old = std::getenv("MKW100_TEST_OLD_LOOPS") != nullptr;
    ++g_effectsAheadStep;
    g_effectsAheadPlace = 0;
    g_effectsAheadOn = !old;
    MKW_GUEST_NEXT(8067CB88)(ctx);
    g_effectsAheadOn = false;
}
REGISTER_NATIVE_WRAPPER_AS(0x8067CB88, EffectsAhead_MgrUpdate_8067cb88, "EffectsAhead_MgrUpdate_8067cb88");

// Effects::Player::Update(this)
extern "C" void EffectsAhead_PlayerUpdate_80693d84(CpuContext* ctx) {
    if (!g_effectsAheadOn || g_effectsAheadPlace >= kEffectsAheadMost) { MKW_GUEST_NEXT(80693D84)(ctx); return; }
    const uint32_t player = ctx->gpr[3];
    const size_t place = g_effectsAheadPlace++;
    // Half of a kart's data at a time: a processor drops requests past what it can keep open.
    for (uint32_t half = 0; half < 2; ++half) {
        const size_t ahead = place + (half == 0 ? kEffectsAheadPlaces : kEffectsAheadPlaces / 2);
        if (ahead >= g_effectsAheadKarts.size()) continue;
        const EffectsAheadKart& next = g_effectsAheadKarts[ahead];
        for (uint32_t i = half; i < next.count; i += 2) __builtin_prefetch(next.lines[i]);
    }
    MKW_GUEST_NEXT(80693D84)(ctx);  // first: now everything looked at below is at hand
    if (place >= g_effectsAheadKarts.size()) g_effectsAheadKarts.resize(place + 1);
    EffectsAheadKart& kart = g_effectsAheadKarts[place];
    if (kart.player == player && (uint32_t(place) + g_effectsAheadStep) % kEffectsAheadAgain != 0) return;
    kart.player = player;
    kart.Look();
}
REGISTER_NATIVE_WRAPPER_AS(0x80693D84, EffectsAhead_PlayerUpdate_80693d84, "EffectsAhead_PlayerUpdate_80693d84");
