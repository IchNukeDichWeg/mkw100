// mkw100: item limits for races of more than 12 players.
//
// Each item object kind has a limit, the most of it that may be in play at once
// (Item::ObjProperties[15] at 0x809C2F48, stride 0x74, u32 limit at +0x4). ComputeCapacities
// (0x80790FB8) turns the limits into pool capacities (+0xC, +0x10), and Item::Manager's
// ObjHolders allocate their pools from them when the manager is constructed (0x807992D8). An item
// pulled with no room left in its pool is replaced by a mushroom (Item::Manager::
// IsThereCapacityForItem 0x80799BE8). The stock limits are sized for 12 players, so with 100
// most pulls of stars, megas and shells came out as mushrooms.
//
// For more than 12 players each limit is scaled by players / 12, rounded up, before the
// capacities are computed from it. Items that hit the whole field (blue shell,
// lightning, blooper, POW) keep their stock limit and are pulled less often (kRarerFieldItems). A gameplay
// choice: the game has no data for 13+ players. Up to 12 players everything runs unchanged.
//
// What blocks these four in the game: Item::SlotData counts a timer down for each (+0x34 lightning, +0x38 blue
// shell, +0x3C blooper, +0x40 POW), and DecideItem (0x807BB42C) leaves the item out until it is 0. The race's
// start sets them to 1800, 1800, 900 and 1200 frames, and whoever uses a lightning, blooper or POW sets its
// timer again, for everybody (the blue shell's is only set at the start). It also leaves an item out once as
// many are held or out as its limit. CanItemNotBeObtained (0x807BB380) is not part of a pull: only the online
// item events call it, so its longer wait below does nothing offline.
//
// Offline the human racers pull these four at the game's own rate again (28.12.2026: past 12 racers the player
// almost never got one): no redone roll, timers of their own that only the start and human racers set, and a
// place more of each item per human racer that the computer racers leave free. Computer racers are as before.

#include "kart_workers.h"
#include "abi_bridge.h"
#include "guest_function_imports.h"
#include "hle/mod_build.h"
#include "guest_abi/player_slots.h"
#include "guest_abi/wide_bytes.h"
#include "hle/chaos.h"
#include "hle/netplay.h"
#include "memory.h"
#include "recomp_mod_loader.h"
#include "runtime_log.h"
#include "save_state.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string>

namespace {

// Toggle for the whole change; off runs the game's own limits and cooldown at every player count.
constexpr bool kScaleItemLimits = true;
// Toggle: past 12 players a pulled field-hitting item (blue shell, lightning, blooper, POW) is kept
// with probability sqrt(12 / players), otherwise the roll is redone (up to 4 times). Every one of
// them hits most of a 100-kart field, so their per-pull rate drops too, not only their cooldown.
// 100-racer oracle race: 14 of 648 pulls (2.2%) -> 8 of 662 (1.2%).
constexpr bool kRarerFieldItems = true;
constexpr uint32_t kItemStockPlayers = 12;
constexpr uint32_t kItemRacedata = 0x809BD728;      // Racedata*, u8 player count at +0x24
constexpr uint32_t kItemObjProperties = 0x809C2F48; // Item::ObjProperties[15]
constexpr uint32_t kItemObjStride = 0x74;
constexpr uint32_t kItemObjLimit = 0x4;
constexpr uint32_t kItemObjKinds = 15;
constexpr uint32_t kItemTable = 0x809C36A0;         // by ItemId, stride 0x1C: ItemObjId +0x4, how many +0x8
constexpr uint32_t kItemCooldownFrames = 300;       // the game's own constant in 0x807BB380

// ItemObjId: 5 blue shell, 6 lightning, 10 blooper, 11 POW. Their cooldown timers are
// ItemSlotData +0x34 +0x38 +0x3C +0x40, the order 0x807BB380 reads them in.
constexpr bool IsFieldItem(uint32_t id) { return id == 5 || id == 6 || id == 10 || id == 11; }

// Item Fever reworks the Thunder Cloud (ItemObjId 14) with its own per-cloud data, made for the
// stock limit: a second cloud object read a garbage list in Item::ObjKumo::InitSelf and a later
// cloud spawned with no model (100 racers). Under that pack the cloud keeps its stock limit.
bool ItemFeverPack() {
    static const bool itemFever = RecompMod::RiivolutionXml().find("ItemFever") != std::string::npos;
    return itemFever || ModBuild::HasKnownItemFeverCode();  // or Retro Rewind with its items
}
bool KeepsStockLimit(uint32_t id) { return IsFieldItem(id) || (id == 14 && ItemFeverPack()); }

// The field items' redo rolls (ItemSlot_DecideItem): a fixed seed, again at every race's start
// (ComputeCapacities), so the oracle race stays reproducible and every game of a room rolls the same:
// a newcomer between races (wfc26-late) started from the seed while the others carried the last
// race's state on, and their races parted at the first field item.
constexpr uint32_t kFieldRollSeed = 0x9E3779B9u;
uint32_t gFieldRollState = kFieldRollSeed;
MKW_SAVE_STATE(gFieldRollState);

uint32_t ItemPlayerCount() {
    const uint32_t racedata = Memory::Read32(kItemRacedata);
    return racedata == 0 ? 0 : WideBytes::Read(racedata + 0x24);
}

// The human racers' own odds for the four field items (see the top).
struct FieldItem {
    uint32_t object;  // ItemObjId
    uint32_t timer;   // in Item::SlotData
    int32_t start;    // frames at the race's start, and after a use (blue shell: only at the start)
};
constexpr std::array<FieldItem, 4> kFieldItemTimers{{{6, 0x34, 1800}, {5, 0x38, 1800}, {10, 0x3C, 900}, {11, 0x40, 1200}}};
constexpr uint32_t kItemOnlineRace = 0x809C38B9;  // u8, not 0 in an online race
constexpr uint32_t kItemManagerGlobal = 0x809C3618;
constexpr uint32_t kItemHolders = 0x48, kItemHolderStride = 0x24, kItemHolderLimit = 0x1C;  // Item::ObjHolder[15]
constexpr uint32_t kItemPlayerHuman = 0x19;       // u8 of an Item::Player

uint32_t gHumanRacers = 0;                  // that have these odds in this race; 0: nobody, all as before
std::array<int32_t, 4> gHumanItemTimers{};  // kFieldItemTimers' order
MKW_SAVE_STATE(gHumanRacers, gHumanItemTimers);

// Counted when a race's item properties are set up. Online everybody is human: nobody gets them there.
uint32_t CountHumanRacers(uint32_t players) {
    // MKW100_TEST_PLAYER_ODDS=0 (tests): the player's odds as they were.
    static const bool off = [] { const char* v = std::getenv("MKW100_TEST_PLAYER_ODDS"); return v && v[0] == '0'; }();
    if (off || players <= kItemStockPlayers || Netplay::Active() || Memory::Read8(kItemOnlineRace) != 0) return 0;
    const uint32_t racedata = Memory::Read32(kItemRacedata);
    uint32_t humans = 0;
    for (uint32_t i = 0; i < players; ++i) {
        humans += Memory::Read32(PlayerSlots::PlayerAddress(racedata, racedata + 0x20, i) + 0x10) == 0;  // a real local player
    }
    return humans;
}

uint32_t ItemHolderLimit(uint32_t object) {
    return Memory::Read32(kItemManagerGlobal) + kItemHolders + object * kItemHolderStride + kItemHolderLimit;
}

// For the time of one racer's roll: a human racer's sees the human racers' timers, a computer racer's limits without the human
// racers' places.
class RollOdds {
public:
    RollOdds(uint32_t slots, bool human) : slots_(slots), human_(human), on_(gHumanRacers != 0) {
        if (!on_) return;
        for (size_t i = 0; i < kept_.size(); ++i) {
            const uint32_t address = Address(i);
            kept_[i] = Memory::Read32(address);
            const uint32_t limit = kept_[i] > gHumanRacers ? kept_[i] - gHumanRacers : 0;
            Memory::Write32(address, human_ ? uint32_t(gHumanItemTimers[i]) : limit);
        }
    }
    ~RollOdds() {
        if (!on_) return;
        for (size_t i = 0; i < kept_.size(); ++i) Memory::Write32(Address(i), kept_[i]);
    }
    RollOdds(const RollOdds&) = delete;
    RollOdds& operator=(const RollOdds&) = delete;

private:
    uint32_t Address(size_t i) const {
        return human_ ? slots_ + kFieldItemTimers[i].timer : ItemHolderLimit(kFieldItemTimers[i].object);
    }
    uint32_t slots_;
    bool human_, on_;
    std::array<uint32_t, 4> kept_{};
};

} // namespace

// Item::ObjProperties::ComputeCapacities. The Item::Manager constructor (0x807992D8) copies every
// race's properties fresh from StaticR (0x80790AFC) and then calls this, so the limits read here
// are always the stock ones.
extern "C" void ItemObjProperties_ComputeCapacities_80790fb8(CpuContext* ctx) {
    const uint32_t players = ItemPlayerCount();
    gFieldRollState = kFieldRollSeed;
    if (kScaleItemLimits && players > kItemStockPlayers) {
        for (uint32_t i = 0; i < kItemObjKinds; ++i) {
            const uint32_t address = kItemObjProperties + i * kItemObjStride + kItemObjLimit;
            const uint32_t stock = Memory::Read32(address);
            if (!KeepsStockLimit(i)) {
                Memory::Write32(address, (stock * players + kItemStockPlayers - 1) / kItemStockPlayers);
            }
            RT_LOGF("item-limits", "%u players: item object %u limit %u -> %u\n", players, i, stock, Memory::Read32(address));
        }
    }
    // Only one item in every box (chaos option): enough of it for everybody, or most pulls would come out as mushrooms.
    if (const int only = Chaos::OnlyItem(); only >= 0) {
        const uint32_t entry = kItemTable + uint32_t(only) * 0x1C;
        const uint32_t object = Memory::Read32(entry + 0x4), wanted = std::min<uint32_t>(players, 255) * Memory::Read32(entry + 0x8);
        const uint32_t address = kItemObjProperties + object * kItemObjStride + kItemObjLimit;
        if (object < kItemObjKinds && !(object == 14 && ItemFeverPack()) && Memory::Read32(address) < wanted) {
            Memory::Write32(address, wanted);
            RT_LOGF("item-limits", "only item %d: item object %u limit %u\n", only, object, wanted);
        }
    }
    // Many blue shells (chaos option): room for those on their way.
    if (const uint32_t shells = Chaos::BlueShellsAtOnce(); shells != 0) {
        const uint32_t address = kItemObjProperties + 5 * kItemObjStride + kItemObjLimit;
        if (Memory::Read32(address) < shells) Memory::Write32(address, shells);
    }
    if (const uint32_t bombs = Chaos::BombsAtOnce(players); bombs != 0) {  // the same for Bob-ombs, object 9
        const uint32_t address = kItemObjProperties + 9 * kItemObjStride + kItemObjLimit;
        if (Memory::Read32(address) < bombs) Memory::Write32(address, bombs);
    }
    // A place of each field item for every human racer, on top of all that: RollOdds keeps the computer racers out of it.
    gHumanRacers = CountHumanRacers(players);
    gHumanItemTimers = {};
    if (gHumanRacers != 0) {
        for (const FieldItem& item : kFieldItemTimers) {
            const uint32_t address = kItemObjProperties + item.object * kItemObjStride + kItemObjLimit;
            Memory::Write32(address, Memory::Read32(address) + gHumanRacers);
        }
        RT_LOGF("item-limits", "%u human racers: the game's own odds for blue shell, lightning, blooper and POW\n", gHumanRacers);
    }
    MKW_GUEST_NEXT(80790FB8)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x80790FB8, ItemObjProperties_ComputeCapacities_80790fb8, "ItemObjProperties_ComputeCapacities_80790fb8");

// bool ItemSlotData::CanItemNotBeObtained(this, ItemObjId id, bool useCooldown). Only the game's own online item events call it
// (RKNet::ITEMHandler 0x8065E0A0, ObjHolder::ProcessRecvEVENT 0x80796CA0), so it does nothing in an offline race. The game's own
// answer is "timer above 300"; this one is "timer below the longer wait", the wrong way round. Left as it is: online stays unchanged.
extern "C" void ItemSlot_CanItemNotBeObtained_807bb380(CpuContext* ctx) {
    const uint32_t players = ItemPlayerCount();
    const uint32_t id = ctx->gpr[4];
    if (!kScaleItemLimits || players <= kItemStockPlayers || (ctx->gpr[5] & 0xFF) == 0 || !IsFieldItem(id)) {
        MKW_GUEST_NEXT(807BB380)(ctx);
        return;
    }
    const uint32_t timer = id == 6 ? 0x34 : id == 5 ? 0x38 : id == 10 ? 0x3C : 0x40;
    const int32_t frames = static_cast<int32_t>(Memory::Read32(ctx->gpr[3] + timer));
    const int32_t cooldown = static_cast<int32_t>(kItemCooldownFrames * players / kItemStockPlayers);
    ctx->gpr[3] = frames < cooldown ? 1 : 0;
}
REGISTER_NATIVE_WRAPPER_AS(0x807BB380, ItemSlot_CanItemNotBeObtained_807bb380, "ItemSlot_CanItemNotBeObtained_807bb380");

namespace {
// ItemId (not ItemObjId): 7 blue shell, 8 lightning, 12 blooper, 13 POW.
constexpr bool IsFieldItemId(uint32_t id) { return id == 7 || id == 8 || id == 12 || id == 13; }
uint32_t NextFieldRoll() {
    gFieldRollState ^= gFieldRollState << 13;
    gFieldRollState ^= gFieldRollState >> 17;
    gFieldRollState ^= gFieldRollState << 5;
    return gFieldRollState;
}
} // namespace

void KartLoops_Decides(bool on);  // kart_loops.cpp: the roulette looks at all karts
static void ItemSlot_Decide(CpuContext* ctx) {
    KartLoops_Decides(true);
    MKW_GUEST_NEXT(807BB42C)(ctx);
    KartLoops_Decides(false);
}

namespace {
// MKW100_TRACE_PULLS=1 (tests): every pull past the redone rolls, with what comes out of it: a full item turns into a mushroom.
void TracePull(CpuContext* ctx, uint32_t position, bool human) {
    static const bool on = std::getenv("MKW100_TRACE_PULLS") != nullptr;
    if (!on) return;
    const CpuContext kept = *ctx;
    const uint32_t item = ctx->gpr[3];
    InvokeIndirectCpu(0x80799BE8, ctx);  // Item::Manager::IsThereCapacityForItem(item)
    const bool room = (ctx->gpr[3] & 0xFF) != 0;
    *ctx = kept;
    static uint32_t pulls = 0;
    RT_LOGF("item-pull", "%u: %s, place %u, item %u%s\n", ++pulls, human ? "human" : "computer", position, item,
            room ? "" : " (no room)");
}
} // namespace

// ItemSlotData::DecideItem(this, boxType, position, isHuman, hasTriple, Item::Player*) -> ItemId. The course objects that drop
// items (Objects::ItemDropper::DropItem) ask as a human without a player: theirs are no human racer's.
extern "C" void ItemSlot_DecideItem_807bb42c(CpuContext* ctx) {
    KartWorkers::WaitForEarlier();  // karts may run on several threads (kart_loops.cpp): in the game's order
    const uint32_t players = ItemPlayerCount();
    const CpuContext entry = *ctx;
    const uint32_t position = WideBytes::Racer(entry.gpr[5]);
    const bool human = gHumanRacers != 0 && (entry.gpr[6] & 0xFF) != 0 && entry.gpr[8] != 0;
    {
        const RollOdds odds(entry.gpr[3], human);
        ItemSlot_Decide(ctx);
        const uint32_t item = Chaos::ItemFor(ctx->gpr[3]);
        if (item != ctx->gpr[3] || Chaos::OnlyItem() >= 0) {
            ctx->gpr[3] = item;
        } else if (kRarerFieldItems && players > kItemStockPlayers && !human) {
            const double keep = std::sqrt(double(kItemStockPlayers) / double(players));
            for (int retry = 0; retry < 4 && IsFieldItemId(ctx->gpr[3]); ++retry) {
                if (double(NextFieldRoll()) / 4294967296.0 < keep) break;
                *ctx = entry;
                ItemSlot_Decide(ctx);
            }
        }
    }
    TracePull(ctx, position, entry.gpr[8] != 0 && (entry.gpr[6] & 0xFF) != 0);
}
REGISTER_NATIVE_WRAPPER_AS(0x807BB42C, ItemSlot_DecideItem_807bb42c, "ItemSlot_DecideItem_807bb42c");

// Item::SlotData::UpdateTimers(this), once a frame: the human racers' timers run along. At the race's start the game sets all four.
extern "C" void ItemSlot_UpdateTimers_807bb9ec(CpuContext* ctx) {
    const uint32_t slots = ctx->gpr[3];
    MKW_GUEST_NEXT(807BB9EC)(ctx);
    if (gHumanRacers == 0) return;
    bool start = true;
    for (const FieldItem& item : kFieldItemTimers) start = start && int32_t(Memory::Read32(slots + item.timer)) == item.start - 1;
    for (size_t i = 0; i < gHumanItemTimers.size(); ++i) {
        if (start) gHumanItemTimers[i] = kFieldItemTimers[i].start - 1;
        else if (gHumanItemTimers[i] > 0) --gHumanItemTimers[i];
    }
}
REGISTER_NATIVE_WRAPPER_AS(0x807BB9EC, ItemSlot_UpdateTimers_807bb9ec, "ItemSlot_UpdateTimers_807bb9ec");

namespace {
bool UsedByHuman(const CpuContext* ctx) { return gHumanRacers != 0 && Memory::Read8(ctx->gpr[3] + kItemPlayerHuman) != 0; }
// The game takes a blooper or POW away without any effect while another one runs. Its shared timers all but rule that out; with
// timers of their own the human racers could lose theirs to a computer racer's, so theirs stays in the slot until the other ends.
bool AnotherRuns(uint32_t managerGlobal, uint32_t offset) {
    return int32_t(Memory::Read32(Memory::Read32(managerGlobal) + offset)) > 0;
}
} // namespace

// Item::Player::UseThunder / UseBlooper / UsePow(this): a human racer's use sets the human racers' timer, as the game sets everybody's.
extern "C" void ItemPlayer_UseThunder_807b7b7c(CpuContext* ctx) {
    if (UsedByHuman(ctx)) gHumanItemTimers[0] = kFieldItemTimers[0].start;
    MKW_GUEST_NEXT(807B7B7C)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x807B7B7C, ItemPlayer_UseThunder_807b7b7c, "ItemPlayer_UseThunder_807b7b7c");

extern "C" void ItemPlayer_UseBlooper_807a81b4(CpuContext* ctx) {
    if (UsedByHuman(ctx)) {
        if (AnotherRuns(0x809C3648, 8)) return;  // Item::GessoMgr
        gHumanItemTimers[2] = kFieldItemTimers[2].start;
    }
    MKW_GUEST_NEXT(807A81B4)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x807A81B4, ItemPlayer_UseBlooper_807a81b4, "ItemPlayer_UseBlooper_807a81b4");

extern "C" void ItemPlayer_UsePow_807b1b2c(CpuContext* ctx) {
    if (UsedByHuman(ctx)) {
        if (AnotherRuns(0x809C3660, 0)) return;  // Item::PowMgr
        gHumanItemTimers[3] = kFieldItemTimers[3].start;
    }
    MKW_GUEST_NEXT(807B1B2C)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x807B1B2C, ItemPlayer_UsePow_807b1b2c, "ItemPlayer_UsePow_807b1b2c");
