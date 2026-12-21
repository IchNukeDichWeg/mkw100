// mkw100: scene group capacity for races of more than 12 players.
//
// ScnMgr::CreateScnGroup (0x80562444) builds each of the race scene's model groups with
// nw4r::g3d::ScnGroup::Construct (0x8006E390: allocator, u32* size, max children) and a fixed 768
// children. ScnGroup::Insert (0x8006EB60) returns false once a group holds that many, and the model
// is then never drawn. In a 100-CPU race (course 0x08) both of the race's groups reached 768 and
// at least 400 inserts failed, from ScnMgr::InsertModelDirectorInScn and 0x80563A14: racers were
// invisible. At 12 players none failed.
//
// For more than 12 players the capacity is scaled by players / 12, twice over (12,800 at 100,
// 4 bytes each). Players / 12 alone still filled up: with items out, a 160-racer Retro Rewind
// session turned away 13,000 models and a 255-racer one 3,000, and a bomb went off with no blast.
// Up to 12 players the group is built unchanged.

#include "abi_bridge.h"
#include "guest_function_imports.h"
#include "guest_abi/wide_bytes.h"
#include "memory.h"
#include "runtime_log.h"

#include <cstdint>

namespace {

constexpr uint32_t kScnStockPlayers = 12;
constexpr uint32_t kScnStockChildren = 768;      // the constant in 0x80562444
constexpr uint32_t kScnRacedata = 0x809BD728;    // Racedata*, u8 player count at +0x24

bool gInCreateScnGroup = false;  // game thread only

uint32_t ScnPlayerCount() {
    const uint32_t racedata = Memory::Read32(kScnRacedata);
    return racedata == 0 ? 0 : WideBytes::Read(racedata + 0x24);
}

// ScnMgrMii (vtable 0x808B6920) is the scene MiiRenderMgr draws its Mii models in: in a race one
// ModelDirector and one MiiHeadsModel whose Mii is switched (MiiRenderMgr::InitRaceModels), so its
// size does not depend on the racer count. It is built in MiiRenderMgr's own heap, which the race
// heap fallback (race_heap.cpp) does not cover: scaled for 512 racers its root asked that heap for
// 404,964 bytes, got none, and the race crashed at its first Mii model (r1k-512y). It keeps the
// stock sizes; every other scene manager (race, menu) is scaled as before.
constexpr uint32_t kScnMgrMiiVtable = 0x808B6920;

bool ScaledScnMgr(uint32_t scnMgr) {
    return scnMgr != 0 && Memory::Read32(scnMgr) != kScnMgrMiiVtable;
}

} // namespace

extern "C" void ScnMgr_CreateScnGroup_80562444(CpuContext* ctx) {
    gInCreateScnGroup = ScaledScnMgr(ctx->gpr[3]);
    MKW_GUEST_NEXT(80562444)(ctx);
    gInCreateScnGroup = false;
}
REGISTER_NATIVE_WRAPPER_AS(0x80562444, ScnMgr_CreateScnGroup_80562444, "ScnMgr_CreateScnGroup_80562444");

extern "C" void ScnGroup_Construct_8006e390(CpuContext* ctx) {
    const uint32_t players = ScnPlayerCount();
    if (gInCreateScnGroup && ctx->gpr[5] == kScnStockChildren && players > kScnStockPlayers) {
        ctx->gpr[5] = 2 * kScnStockChildren * players / kScnStockPlayers;
    }
    MKW_GUEST_NEXT(8006E390)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x8006E390, ScnGroup_Construct_8006e390, "ScnGroup_Construct_8006e390");

// ScnMgr::InitImpl (0x80562180) builds the scene's root with nw4r::g3d::ScnRoot::Construct
// (0x8006F1A0: allocator, u32* size, max children, max gathered scene objects, lights...) and a
// fixed 768 / 768. The second is the size of the per-frame draw lists (opaque and translucent)
// that ScnRoot::GatherDrawScnObj fills with every visible object; past it, objects are silently
// not drawn. With 100 racers in front of the camera their karts, drivers, wheels and shadows took
// all 768 places and the course models after them were dropped (the track vanished looking
// forward and came back looking backward). Both are scaled by players / 12 like the groups.
namespace {
bool gInScnMgrInit = false;  // game thread only
constexpr uint32_t kScnRootStockObjects = 768;  // the constants in 0x80562180
} // namespace

extern "C" void ScnMgr_InitImpl_80562180(CpuContext* ctx) {
    gInScnMgrInit = ScaledScnMgr(ctx->gpr[3]);
    MKW_GUEST_NEXT(80562180)(ctx);
    gInScnMgrInit = false;
}
REGISTER_NATIVE_WRAPPER_AS(0x80562180, ScnMgr_InitImpl_80562180, "ScnMgr_InitImpl_80562180");

extern "C" void ScnRoot_Construct_8006f1a0(CpuContext* ctx) {
    const uint32_t players = ScnPlayerCount();
    if (gInScnMgrInit && players > kScnStockPlayers) {
        if (ctx->gpr[5] == kScnRootStockObjects) {
            ctx->gpr[5] = kScnRootStockObjects * players / kScnStockPlayers;
        }
        if (ctx->gpr[6] == kScnRootStockObjects) {
            ctx->gpr[6] = kScnRootStockObjects * players / kScnStockPlayers;
        }
    }
    MKW_GUEST_NEXT(8006F1A0)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x8006F1A0, ScnRoot_Construct_8006f1a0, "ScnRoot_Construct_8006f1a0");

// A model a full group turned away is never drawn (an item on the ground can then be invisible
// yet still collide); counted in the log so a full group shows up.
// ScnGroup::Insert(group, index, obj) fails when index > the group's count (+0xE4), the count reached
// its size (+0xE0), obj is null or obj is in a group already (its parent, +4). The last is the stock
// menus' own doing and harmless: RendererMenu::DrawModels inserts its scene's group 0 again each frame
// (ScnMgr::InsertGroup 0x80564140, from 0x8059F4A8) while it is still in (it stays drawn). It used to
// fill the log as "group full" (test others-ww-d), so only the other failures are counted.
extern "C" void ScnGroup_Insert_8006eb60(CpuContext* ctx) {
    const uint32_t group = ctx->gpr[3], index = ctx->gpr[4], obj = ctx->gpr[5], caller = ctx->lr;
    const uint32_t size = Memory::Read32(group + 0xE0), count = Memory::Read32(group + 0xE4);
    const bool inAGroup = obj != 0 && Memory::Read32(obj + 4) != 0;
    MKW_GUEST_NEXT(8006EB60)(ctx);
    if (ctx->gpr[3] != 0 || inAGroup) return;
    static uint32_t failed = 0;
    if (failed < 12) {
        const char* why = obj == 0 ? "no model" : count >= size ? "group full" : "index past the group's count";
        RT_LOGF("scene", "a model could not join scene group %08X (%s: index %u, %u of %u, model %08X, from %08X)\n",
                group, why, index, count, size, obj, caller);
    }
    if ((failed++ % 1000) == 0) {
        RT_LOGF("scene", "a model could not join its scene group (it is not drawn); %u so far\n", failed);
    }
}
REGISTER_NATIVE_WRAPPER_AS(0x8006EB60, ScnGroup_Insert_8006eb60, "ScnGroup_Insert_8006eb60");
