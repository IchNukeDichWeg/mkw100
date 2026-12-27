// mkw100: room for particle effects in big races.
//
// Effect::EffectManager::createInstance (0x8067B4C8) has EGG::EffectManager::CreateMemoryManager
// (0x80224768) carve the nw4r effect pools out of a heap once, at boot, for 150 effects, 250
// emitters, 250 particle managers and 1500 particles: enough for 12 karts. Every kart keeps
// exhaust and drift effects going, so past a few dozen racers the pools ran dry and
// nw4r::ef::EffectSystem::CreateEffect returned null: a lightning strike flashed on only some
// of the field, and other one-off effects went missing the same way. The pools are made up to
// kScale times larger (about 0.5 MB per step, once for the session), as far as the heap keeps
// kHeadroom free; with the 14.5 MB the boot heap has free in all three products that is 2x.
// Measured headless: 128 racers with items had over 1,000 failed effect creations at 1x and none
// at 2x, 3x or 4x; 255 racers and Item Fever / Retro Rewind at 100 none at 2x. Failed effect
// creations are counted in the log so a shortage shows up.
//
// Lightning strikes every racer within six frames (Effects::Player::UpdateThunderEffects, 0x8069DBA4), and one bolt
// (rk_thunder) has four child emitters: 255 racers want some 1,275 emitters, the doubled pool has 500. An emitter that
// finds no room is left out without a word, so bolts stayed invisible, the player's own among them. Past 12 racers a
// strike therefore shows the racers on a screen and the kBolts nearest ones in view, and the last few places of the
// pools are kept for the racers on a screen (CreateEffect). Pictures only: who is hit and for how long is untouched.

#include "abi_bridge.h"
#include "guest_abi/wide_bytes.h"
#include "guest_function_imports.h"
#include "memory.h"
#include "runtime_log.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace {

constexpr uint32_t kScale = 4;  // 3x already left no failed effects at 128 racers with items
constexpr uint32_t kCountFields[] = {0x4, 0x8, 0xC, 0x10};  // effects, emitters, particle managers, particles
constexpr uint32_t kUnitBytes[] = {160, 312, 220, 232};      // their sizes in CreateMemoryManager
constexpr uint32_t kHeadroom = 13u << 20;  // left free: Item Fever later needs about 12.3 MB in one block (5x crashed it)
constexpr uint32_t kExpHeapMagic = 0x45585048;  // 'EXPH', MEMiHeapHead
constexpr uint32_t kAllocatableForExpHeap = 0x80199180;  // MEM::GetAllocatableSizeForExpHeapEx(heap, align)
uint32_t g_failed = 0;

constexpr uint32_t kEffectSystemAt = 0x802AB4F8;   // nw4r::ef::EffectSystem; its first field is the MemoryManager*
constexpr uint32_t kBolts = 48;                    // per screen, besides its own racer
constexpr uint32_t kBoltFrames = 70;               // the strike's part of the two timers
constexpr uint32_t kBoltRacedata = 0x809BD728;     // Racedata*: racer count +0x24
constexpr uint32_t kBoltManager = 0x809C21D0;      // Effects::Mgr*: screens +0x4, an order per screen +0x9D8 (effects_order.cpp)
constexpr uint32_t kBoltHidden = 0x4;              // Effects::Player: u8, no item effects while set
constexpr uint32_t kBoltTimer = 0x4C;              // frames since the strike; +0x50 the same for a second one
constexpr uint32_t kBoltUpdates = 0x130;           // counts up every frame
constexpr uint32_t kBoltRacer = 0x12E;
constexpr uint32_t kBoltLocals = 8;                // racers who can have a screen (split screen for 8)
constexpr uint32_t kKartGroups = 8;                // nw4r groups before racer 0's, then 4 a racer (effect_groups.cpp)
constexpr uint32_t kPoolEffects = 0xC, kPoolEmitters = 0x18, kPoolManagers = 0x24, kPoolParticles = 0x30;  // nw4r::ef::MemoryManager
constexpr uint32_t kPoolFree = 0xC;                // u16, places left
constexpr uint32_t kKeptEffects = 16, kKeptEmitters = 40;

std::vector<uint8_t> g_boltShown;                  // by racer, for the last strike; pictures only, so not in save states
uint32_t g_boltUpdate = 0, g_boltLast = 0;

uint32_t BoltRacers() {
    const uint32_t racedata = Memory::Read32(kBoltRacedata);
    return Memory::IsObjectRam(racedata) ? WideBytes::Read(racedata + 0x24) : 0;
}

struct BoltScreen { uint32_t state, distance; };
uint32_t BoltScreens(BoltScreen (&out)[4]) {
    const uint32_t manager = Memory::Read32(kBoltManager);
    if (!Memory::IsObjectRam(manager)) return 0;
    const uint32_t orders = Memory::Read32(manager + 0x9D8), count = std::min<uint32_t>(Memory::Read32(manager + 0x4), 4);
    if (!Memory::IsObjectRam(orders)) return 0;
    uint32_t found = 0;
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t order = Memory::Read32(orders + 4 * i);
        if (Memory::IsObjectRam(order)) out[found++] = {Memory::Read32(order + 0xC), Memory::Read32(order + 0x8)};
    }
    return found;
}

// A racer some screen follows (state 0 in that screen's order), or one who can have a screen.
bool BoltOwn(uint32_t racer) {
    if (racer < kBoltLocals) return true;
    BoltScreen screens[4];
    const uint32_t count = BoltScreens(screens);
    for (uint32_t i = 0; i < count; ++i) {
        if (Memory::Read32(screens[i].state + 4 * racer) == 0) return true;
    }
    return false;
}

uint32_t PoolFree(uint32_t manager, uint32_t which) {
    const uint32_t pool = Memory::Read32(manager + which);
    return pool != 0 ? Memory::Read16(pool + kPoolFree) : 0;
}

// Who gets a bolt from the strike that starts now.
void BoltChoose(uint32_t racers) {
    g_boltShown.assign(racers, 0);
    BoltScreen screens[4];
    const uint32_t count = BoltScreens(screens);
    std::vector<float> nearest;
    uint32_t shown = 0;
    for (uint32_t s = 0; s < count; ++s) {
        nearest.clear();
        for (uint32_t i = 0; i < racers; ++i) {
            if (Memory::Read32(screens[s].state + 4 * i) == 1) nearest.push_back(Memory::ReadFloat32(screens[s].distance + 4 * i));
        }
        float limit = -1.0f;
        if (!nearest.empty()) {
            const std::size_t last = std::min<std::size_t>(nearest.size(), kBolts) - 1;
            std::nth_element(nearest.begin(), nearest.begin() + std::ptrdiff_t(last), nearest.end());
            limit = nearest[last];
        }
        for (uint32_t i = 0; i < racers; ++i) {
            const uint32_t state = Memory::Read32(screens[s].state + 4 * i);
            if (state == 0 || (state == 1 && Memory::ReadFloat32(screens[s].distance + 4 * i) <= limit)) g_boltShown[i] = 1;
        }
    }
    for (uint32_t i = 0; i < std::min(racers, kBoltLocals); ++i) g_boltShown[i] = 1;
    for (const uint8_t one : g_boltShown) shown += one;
    const uint32_t manager = Memory::Read32(kEffectSystemAt);
    if (manager != 0) {
        RT_LOGF("effects", "lightning: bolts for %u of %u racers; pools free: %u effects, %u emitters, %u managers, %u particles\n", shown, racers,
                PoolFree(manager, kPoolEffects), PoolFree(manager, kPoolEmitters), PoolFree(manager, kPoolManagers), PoolFree(manager, kPoolParticles));
    }
}

} // namespace

// The largest free block of the EGG heap at `heap` (0 if it is not an expanded heap).
static uint32_t HeapAllocatable(CpuContext* ctx, uint32_t heap) {
    if (heap < 0x80000000u) return 0;
    const uint32_t rvl = Memory::Read32(heap + 0x10);  // EGG::Heap: MEMiHeapHead*
    if (rvl < 0x80000000u || Memory::Read32(rvl) != kExpHeapMagic) return 0;
    const CpuContext saved = *ctx;
    ctx->gpr[3] = rvl;
    ctx->gpr[4] = 32;
    InvokeIndirectCpu(kAllocatableForExpHeap, ctx);
    const uint32_t size = ctx->gpr[3];
    *ctx = saved;
    return size;
}

// EGG::EffectManager::CreateMemoryManager(this, r4 config {heap, effects, emitters, managers, particles})
// The factor is the largest up to kScale that still leaves kHeadroom free in the heap: Item Fever
// fills its boot heap more than the base game, and the full 6x starved it (an archive load then
// called through a stomped pointer). MKW100_TEST_EFFECT_SCALE (tests only) forces a factor.
extern "C" void EffectPools_CreateMemoryManager_80224768(CpuContext* ctx) {
    const uint32_t config = ctx->gpr[4];
    static const char* const testScale = std::getenv("MKW100_TEST_EFFECT_SCALE");
    if (config >= 0x80000000u) {
        uint32_t heap = Memory::Read32(config);
        if (heap == 0) heap = Memory::Read32(0x8038CC00 - 23904);  // the game's default (r13 - 0x5D60)
        uint64_t base = 544;
        for (int i = 0; i < 4; ++i) base += uint64_t(Memory::Read32(config + kCountFields[i]) & 0xFFFF) * kUnitBytes[i] + 32;
        const uint32_t free = HeapAllocatable(ctx, heap);
        uint32_t scale = kScale;
        if (testScale) {
            scale = uint32_t(std::max(1, std::atoi(testScale)));
        } else {
            while (scale > 1 && base * scale + kHeadroom > free) --scale;
        }
        uint32_t counts[4];
        for (int i = 0; i < 4; ++i) {
            const uint32_t field = config + kCountFields[i];
            counts[i] = std::min<uint32_t>(Memory::Read32(field) * scale, 0xFFFF);
            Memory::Write32(field, counts[i]);
        }
        RT_LOGF("effects", "effect pools x%u (heap %u KB free): %u effects, %u emitters, %u particle managers, %u particles\n",
                scale, free >> 10, counts[0], counts[1], counts[2], counts[3]);
    }
    MKW_GUEST_NEXT(80224768)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x80224768, EffectPools_CreateMemoryManager_80224768,
                           "EffectPools_CreateMemoryManager_80224768");

// nw4r::ef::EffectSystem::CreateEffect(this, resource, group, ...) -> Effect* or null
extern "C" void EffectPools_CreateEffect_80027380(CpuContext* ctx) {
    const uint32_t group = ctx->gpr[5];
    if (group >= kKartGroups && BoltRacers() > 12) {
        const uint32_t manager = Memory::Read32(ctx->gpr[3]);
        if (manager != 0 && (PoolFree(manager, kPoolEffects) < kKeptEffects || PoolFree(manager, kPoolEmitters) < kKeptEmitters) &&
            (group - kKartGroups) / 4 < BoltRacers() && !BoltOwn((group - kKartGroups) / 4)) {
            ctx->gpr[3] = 0;  // as with full pools
            static uint32_t left = 0;
            if ((left++ % 10000) == 0) RT_LOGF("effects", "pools nearly full: %u effects left out to keep room for the racers on a screen\n", left);
            return;
        }
    }
    MKW_GUEST_NEXT(80027380)(ctx);
    if (ctx->gpr[3] == 0 && (g_failed++ % 1000) == 0) {
        RT_LOGF("effects", "an effect could not be created (pools full); %u so far\n", g_failed);
    }
}
REGISTER_NATIVE_WRAPPER_AS(0x80027380, EffectPools_CreateEffect_80027380, "EffectPools_CreateEffect_80027380");

// Effects::Player::UpdateThunderEffects(this): both timers start at 0 when lightning strikes (Item::Player, 0x80798728).
extern "C" void EffectPools_Thunder_8069dba4(CpuContext* ctx) {
    const uint32_t self = ctx->gpr[3], racers = BoltRacers();
    if (racers <= 12) {
        MKW_GUEST_NEXT(8069DBA4)(ctx);
        return;
    }
    const uint32_t first = Memory::Read32(self + kBoltTimer), second = Memory::Read32(self + kBoltTimer + 4);
    const uint32_t racer = WideBytes::Read(self + kBoltRacer);
    if ((first >= kBoltFrames && second >= kBoltFrames) || racer >= racers) {
        MKW_GUEST_NEXT(8069DBA4)(ctx);
        return;
    }
    if (first == 0 || second == 0) {  // the strike's first frame: the racers come here one after the other
        const uint32_t update = Memory::Read32(self + kBoltUpdates);
        if (update != g_boltUpdate || racer <= g_boltLast || g_boltShown.size() != racers) BoltChoose(racers);
        g_boltUpdate = update;
        g_boltLast = racer;
    }
    if (racer >= g_boltShown.size() || g_boltShown[racer]) {
        MKW_GUEST_NEXT(8069DBA4)(ctx);
        if (racer == 0 && (first == 15 || second == 15)) {
            // EGG::Effect +0x74: the handle, {id, effect*}; the effect's own id is at +0x8.
            const uint32_t bolt = Memory::Read32(self + (first == 15 ? 0x210 : 0x214));
            const uint32_t effect = bolt != 0 ? Memory::Read32(bolt + 0x78) : 0;
            const bool there = effect != 0 && Memory::Read32(effect + 0x8) == Memory::Read32(bolt + 0x74);
            const uint32_t manager = Memory::Read32(kEffectSystemAt);
            RT_LOGF("effects", "lightning: racer 0's own bolt is %s; %u emitters free\n", there ? "there" : "MISSING",
                    manager != 0 ? PoolFree(manager, kPoolEmitters) : 0);
        }
        return;
    }
    const uint8_t hidden = Memory::Read8(self + kBoltHidden);
    Memory::Write8(self + kBoltHidden, 1);
    MKW_GUEST_NEXT(8069DBA4)(ctx);
    Memory::Write8(self + kBoltHidden, hidden);
}
REGISTER_NATIVE_WRAPPER_AS(0x8069DBA4, EffectPools_Thunder_8069dba4, "EffectPools_Thunder_8069dba4");
