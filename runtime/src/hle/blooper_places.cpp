// mkw100: the Blooper past 12 racers: places 13-16, and the racers from number 12 on.
//
// Item::GessoMgr::ApplyBlooper (0x807A972C), outside team battles (flag 0x809C38BB), walks the
// places ahead of the Blooper's user and gives each racer there ink strength 3 - (place - 1) / 4:
// 3 for 1st-4th, 2 for 5th-8th, 1 for 9th-12th. Everything after it only asks whether the strength
// is non-zero (ink or no ink). Past 12 the formula reaches 0 at places 13-16, so those racers were
// never inked, while 17th and below go negative and are inked again. This runs after the original
// and gives the racers it left at 0 in places 13-16 12th place's strength, with the original's
// exclusions (team-mates in team VS, racers the game protects: star, mega, already squished...),
// and points their screen ink at them the way the original's second loop does. A race of 12 or
// fewer has no 13th place, so nothing changes there.
//
// The ink reaches the karts in Item::GessoMgr::Update (0x807A92B0): a few frames after the Blooper's start, another number for
// each racer, it calls Kart::Movement::ApplyInk and clears the strength. That loop ends at racer 11, so all others were marked and
// never inked. BlooperInkRest does it for them, right after Item::Manager::Update.
//
// Online (01.01.2027) the Blooper's clock (+8) must not ask whose screen is inked. The game stops it once racers 0 to 11 had
// their turn and no screen of its own shows ink; racers from number 12 on whose turn comes later are then never inked, and while it
// runs, another Blooper does nothing. A player's own racer has a camera only in its own game: with a friend ahead of whoever used the
// Blooper, the friend's game inked racers the others left alone, and the races came apart. So every game online keeps it equally long.
//
// Racers 0 to 11 are inked 148 frames after their turn began; until then the Blooper hovers over them. Whoever is protected meanwhile
// (a star, put back on the road) gets no ink, but the game asks that only for the racer on its own screen, all others are asked at the
// end alone. Online (01.01.2027) every game asks it for every person, so a person is treated the same in the whole room. For a person the
// ink on the kart is only its dark look (the computer's drivers slow down by it), so the race was the same before, too.

#include "abi_bridge.h"
#include "guest_function_imports.h"
#include "memory.h"
#include "runtime_log.h"

#include "guest_abi/array_overflow.h"
#include "guest_abi/player_slots.h"
#include "guest_abi/wide_bytes.h"
#include "hle/netplay.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace {

constexpr uint32_t kRacedata = 0x809BD728;         // RaceConfig*: player slots, team at +0xF4
constexpr uint32_t kRaceinfo = 0x809BD730;         // Raceinfo*: players** +0xC, place->player u8 +0x18
constexpr uint32_t kKartManager = 0x809C18F8;      // KartPlayer** at +0x20
constexpr uint32_t kTeamBattleFlag = 0x809C38BB;   // non-zero: every rival gets strength 2
constexpr uint32_t kTeamCheckFlag = 0x809C38BD;    // non-zero: team-mates are left out
constexpr uint32_t kItemManager = 0x809C3618;      // item players at +0x14, 0x248 apart
constexpr uint32_t kItemPlayerStride = 0x248;
constexpr uint32_t kScreenDistance = 0x808A5860;   // f32[3] by weight class
constexpr uint32_t kScreenScale = 0x808A586C;      // f32[3] by weight class
constexpr uint32_t kGessoManager = 0x809C3648;
constexpr uint32_t kItemPlayerCount = 0x809C38B8;  // the racers
constexpr uint32_t kInkDelays = 0x808D1DA0;        // s32[12]: a racer's ink comes three times that many frames after the start
constexpr uint32_t kTwelfthStrength = 1;           // 3 - (12 - 1) / 4

uint32_t InkAddress(uint32_t mgr, uint32_t player) {
    if (player < ArrayOverflow::kInlineSlots) {
        return mgr + 0x10 + 4 * player;
    }
    const ArrayOverflow::ArrayClass& c = ArrayOverflow::Class(7);
    return ArrayOverflow::Window(c, player) + c.arraysBegin;
}

uint32_t Team(uint32_t player) {
    return Memory::Read32(Memory::Read32(kRacedata) + MKW100_PlayerSlotOffset(player) + 0xF4);
}

// Put back on the road, a star, a Mega Mushroom, a Bullet Bill and the like (0x807A98C0..0x807A9918, and the same at 0x807A9558).
bool Protected(uint32_t player) {
    const uint32_t itemPlayer = Memory::Read32(Memory::Read32(kItemManager) + 0x14) + player * kItemPlayerStride;
    const uint32_t state = Memory::Read32(Memory::Read32(itemPlayer) + 4);
    const uint32_t flags8 = Memory::Read32(state + 8);
    const uint32_t flags12 = Memory::Read32(state + 12);
    if ((flags8 & 2) != 0 || (flags12 & 0x86000) != 0) {
        return true;
    }
    if (static_cast<int32_t>(Memory::Read32(itemPlayer + 0x240)) > 0) {
        return true;
    }
    return (flags8 & 0x80000010) != 0 || (flags12 & 0x8008000) != 0;
}

// The original's per-target checks (0x807A9868..0x807A9918).
bool LeftOut(uint32_t user, uint32_t player) {
    if (Memory::Read8(kTeamCheckFlag) != 0) {
        const uint32_t userTeam = Team(user);
        const uint32_t team = Team(player);
        if (userTeam != 2 && team != 2 && userTeam == team) {
            return true;
        }
    }
    return Protected(player);
}

// The original's second loop (0x807A9980..0x807A99E8) for one racer: a local racer's screen ink.
void PointScreen(CpuContext* ctx, uint32_t mgr, uint32_t player) {
    const uint32_t kart = Memory::Read32(Memory::Read32(Memory::Read32(kKartManager) + 0x20) + 4 * player);
    const uint32_t local = Memory::Read32(Memory::Read32(kart) + 0x24);
    if (local == 0) {
        return;
    }
    const uint32_t screenIndex = Memory::Read32(Memory::Read32(local + 0x8C) + 0x68);
    const uint32_t screen = Memory::Read32(mgr + 0x44 + 4 * screenIndex);
    Memory::Write16(screen + 0xE, static_cast<uint16_t>(player));
    const uint32_t character =
        Memory::Read32(Memory::Read32(kRacedata) + MKW100_PlayerSlotOffset(player) + 0x34);
    CpuContext saved = *ctx;
    ctx->gpr[3] = character;
    MKW_GUEST_FUNC(8081CD3C)(ctx);  // GetCharacterWeightClass
    const uint32_t weightClass = ctx->gpr[3];
    *ctx = saved;
    if (weightClass > 2) {
        return;
    }
    Memory::Write32(screen + 0xC8, Memory::Read32(kScreenDistance + 4 * weightClass));
    Memory::Write32(screen + 0xCC, Memory::Read32(kScreenScale + 4 * weightClass));
}

} // namespace

void BlooperInkMidPlaces(CpuContext* ctx, uint32_t mgr) {
    if (mgr == 0 || Memory::Read8(kTeamBattleFlag) != 0) {
        return;
    }
    const uint32_t raceinfo = Memory::Read32(kRaceinfo);
    const uint32_t user = Memory::Read16(mgr + 4);
    // Places and racer ids past 255 live in the wide-byte side table (guest_abi/wide_bytes.h).
    const uint32_t userPlace = WideBytes::Read(Memory::Read32(Memory::Read32(raceinfo + 0xC) + 4 * user) + 0x20);
    const uint32_t places = Memory::Read32(raceinfo + 0x18);
    static bool logged = false;
    for (uint32_t place = 13; place <= 16 && place < userPlace; ++place) {
        const uint32_t player = WideBytes::Read(places + place - 1);
        if (player >= ArrayOverflow::kMaxPlayers || LeftOut(user, player)) {
            continue;
        }
        const uint32_t ink = InkAddress(mgr, player);
        if (Memory::Read32(ink) != 0) {
            continue;
        }
        Memory::Write32(ink, kTwelfthStrength);
        PointScreen(ctx, mgr, player);
        if (!logged) {
            logged = true;
            std::fprintf(stderr, "[blooper] place %u (racer %u) inked like 12th\n", place, player);
        }
    }
}

// `timer`: the Blooper's frame counter (mgr +8) as Item::Manager::Update found it; it starts at the value at +0xC.
void BlooperInkRest(CpuContext* ctx, uint32_t timer) {
    const uint32_t racers = WideBytes::Read(kItemPlayerCount), mgr = Memory::Read32(kGessoManager);
    if (racers <= ArrayOverflow::kInlineSlots || mgr == 0 || static_cast<int32_t>(timer) <= 0) {
        return;
    }
    const uint32_t since = timer - Memory::Read32(mgr + 0xC), user = Memory::Read16(mgr + 4);
    if (since > 3 * 11) {
        return;
    }
    uint32_t inked = 0;
    for (uint32_t player = ArrayOverflow::kInlineSlots; player < racers; ++player) {
        const uint32_t ink = InkAddress(mgr, player);
        if (since != 3 * Memory::Read32(kInkDelays + 4 * (player % 12)) || Memory::Read32(ink) == 0) {
            continue;
        }
        Memory::Write32(ink, 0);
        if (LeftOut(user, player)) {
            continue;
        }
        const uint32_t itemPlayer = Memory::Read32(Memory::Read32(kItemManager) + 0x14) + player * kItemPlayerStride;
        const uint32_t movement = Memory::Read32(Memory::Read32(itemPlayer) + 0x28);
        CpuContext saved = *ctx;
        ctx->gpr[3] = movement;
        ctx->gpr[4] = player == user ? 1 : 0;
        InvokeIndirectCpu(Memory::Read32(Memory::Read32(movement + 0xC) + 0x20), ctx);  // Kart::Movement::ApplyInk
        *ctx = saved;
        ++inked;
    }
    if (inked != 0) {
        RT_LOGF("local-vs", "Blooper of racer %u: ink on %u racers from number 12 on\n", user, inked);
    }
}

uint32_t BlooperTimer() {
    const uint32_t mgr = Memory::Read32(kGessoManager);
    return mgr == 0 ? 0 : Memory::Read32(mgr + 8);
}

namespace {

// Item::GessoScreen: what it does (0 waits, 1 ink, 2 fades early, 3 nothing) and the racer whose ink it shows, 12 for nobody.
constexpr uint32_t kScreenDoes = 0, kScreenRacer = 0xE, kScreenNobody = 12, kScreenDone = 3;
// Frames from the ink on until the next Blooper may start: the Blooper is gone from every screen by then. The last racer's turn comes
// after 33, a star can send it away until 147 after that (kLeavesUntil), and leaving takes 80.
constexpr uint32_t kOnlineClock = 262;
constexpr uint32_t kLeavesUntil = 148;

// The screen's racer is also an index into twelve delays and twelve item players, and 12 is nobody: an own racer from number 12 on
// stands there as the one of the first twelve with its delay. The picture's place (UpdateModel) and the star need the racer itself.
uint32_t OwnStandIn() { return Netplay::LocalSlot() % ArrayOverflow::kInlineSlots; }

// A person plays this racer: the same answer in every game of the room, for the whole race.
bool PersonPlays(uint32_t racer) { return racer == Netplay::LocalRacer() || Netplay::IsRemoteHuman(racer); }

// The ink of racers 0 to 11 as ApplyBlooper left it: GessoMgr::Update calls it and may cancel the first racer's ink right after.
std::array<uint32_t, ArrayOverflow::kInlineSlots> g_inkGiven{};

// Tests: MKW100_TEST_BLOOPER=1 says who used a Blooper, whose ink the screen shows and when the game stops its clock.
// MKW100_TEST_BLOOPER_CLOCK=0 leaves clock and screen as the game has them (until 1.2.1), MKW100_TEST_BLOOPER_SPARE=0 only whom it spares.
bool TestLog() {
    static const bool log = std::getenv("MKW100_TEST_BLOOPER") != nullptr;
    return log;
}
bool OwnClock() {
    static const bool own = [] { const char* e = std::getenv("MKW100_TEST_BLOOPER_CLOCK"); return !e || std::atoi(e) != 0; }();
    return own && Netplay::Active();
}

bool OwnSpare() {
    static const bool own = [] { const char* e = std::getenv("MKW100_TEST_BLOOPER_SPARE"); return !e || std::atoi(e) != 0; }();
    return own;
}
uint32_t RaceStep() { return Memory::Read32(Memory::Read32(kRaceinfo) + 0x20); }

} // namespace

// Online, after ApplyBlooper: this game's one screen shows its own racer's ink, whatever its number and place, and nobody else's.
void BlooperOwnScreen(CpuContext* ctx, uint32_t mgr) {
    if (!Netplay::Active() || mgr == 0) return;
    for (uint32_t racer = 0; racer < g_inkGiven.size(); ++racer) g_inkGiven[racer] = Memory::Read32(InkAddress(mgr, racer));
    if (Memory::Read32(mgr) == 0) return;
    const uint32_t screen = Memory::Read32(mgr + 0x44), own = Netplay::LocalSlot();
    const bool inked = Memory::Read32(InkAddress(mgr, own)) != 0;
    if (TestLog()) {
        RT_LOGF("blooper", "race step %u: used by racer %u; own racer %u %s, screen had racer %u doing %u\n", RaceStep(), Memory::Read16(mgr + 4), own,
                inked ? "inked" : "not inked", Memory::Read16(screen + kScreenRacer), Memory::Read32(screen + kScreenDoes));
    }
    if (!OwnClock()) return;
    if (inked) {
        PointScreen(ctx, mgr, own);
        Memory::Write32(screen + kScreenDoes, 0);
    }
    Memory::Write16(screen + kScreenRacer, static_cast<uint16_t>(inked ? OwnStandIn() : kScreenNobody));
    if (!inked) Memory::Write32(screen + kScreenDoes, kScreenDone);
}

// Item::GessoScreen::UpdateModel(screen)
extern "C" void GessoScreen_UpdateModel_807a8750(CpuContext* ctx) {
    const uint32_t screen = ctx->gpr[3], own = OwnClock() ? Netplay::LocalSlot() : 0;
    const uint16_t racer = Memory::Read16(screen + kScreenRacer);
    const bool instead = own >= ArrayOverflow::kInlineSlots && (racer == OwnStandIn() || racer == kScreenNobody);
    if (instead) Memory::Write16(screen + kScreenRacer, static_cast<uint16_t>(own));
    MKW_GUEST_NEXT(807A8750)(ctx);
    if (instead) Memory::Write16(screen + kScreenRacer, racer);
}
REGISTER_NATIVE_WRAPPER_AS(0x807A8750, GessoScreen_UpdateModel_807a8750, "GessoScreen_UpdateModel_807a8750");

// Item::GessoMgr::Update(mgr)
extern "C" void GessoMgr_Update_807a92b0(CpuContext* ctx) {
    const uint32_t mgr = ctx->gpr[3], clock = Memory::Read32(mgr + 8), start = Memory::Read32(mgr + 0xC);
    // While the ink shows, the game asks each frame whether the screen's racer is protected, and sends the Blooper away then. For a
    // stand-in that is the wrong racer: nobody stands there during the call, and the own racer is asked here.
    const uint32_t own = OwnClock() && Memory::Read32(mgr) != 0 ? Netplay::LocalSlot() : 0;
    const uint32_t screen = own >= ArrayOverflow::kInlineSlots ? Memory::Read32(mgr + 0x44) : 0;
    const bool shows = screen != 0 && Memory::Read32(screen + kScreenDoes) == 1 && Memory::Read16(screen + kScreenRacer) == OwnStandIn();
    if (shows) Memory::Write16(screen + kScreenRacer, kScreenNobody);
    const bool runs = OwnClock() && static_cast<int32_t>(clock) > 0 && clock >= start;
    std::array<uint32_t, ArrayOverflow::kInlineSlots> ink{};
    for (uint32_t racer = 0; runs && racer < ink.size(); ++racer) ink[racer] = Memory::Read32(InkAddress(mgr, racer));
    MKW_GUEST_NEXT(807A92B0)(ctx);
    if (runs && clock == start) ink = g_inkGiven;
    for (uint32_t racer = 0; runs && OwnSpare() && racer < ink.size(); ++racer) {
        const uint32_t turn = start + 3 * Memory::Read32(kInkDelays + 4 * racer);
        if (ink[racer] == 0 || clock >= turn + kLeavesUntil) continue;  // none, or the game has just inked the kart
        const bool spared = clock >= turn && PersonPlays(racer) && Protected(racer);
        if (spared && TestLog()) RT_LOGF("blooper", "racer %u is protected %u frames after the ink's start: no ink\n", racer, clock - start);
        Memory::Write32(InkAddress(mgr, racer), spared ? 0 : ink[racer]);
    }
    // The frame in which an own racer's turn begins: the game asks the stand-in at once, and has sent the Blooper away for its star.
    if (runs && screen != 0 && clock == start + 3 * Memory::Read32(kInkDelays + 4 * OwnStandIn()) && Memory::Read32(screen + kScreenDoes) == 2 &&
        Memory::Read16(screen + kScreenRacer) == OwnStandIn() && !Protected(own)) {
        if (TestLog()) RT_LOGF("blooper", "racer %u is protected, own racer %u is not: the Blooper stays\n", OwnStandIn(), own);
        const CpuContext saved = *ctx;
        ctx->gpr[3] = screen;
        InvokeIndirectCpu(0x807A8C0Cu, ctx);  // the screen's ink from its beginning
        *ctx = saved;
    }
    if (shows) {
        Memory::Write16(screen + kScreenRacer, static_cast<uint16_t>(OwnStandIn()));
        const uint32_t until = start + 3 * Memory::Read32(kInkDelays + 4 * OwnStandIn()) + kLeavesUntil;
        if (Memory::Read32(screen + kScreenDoes) == 1 && clock < until && Protected(own)) {
            if (TestLog()) RT_LOGF("blooper", "own racer %u is protected: the Blooper leaves %u frames after the ink\n", own, clock - start);
            const CpuContext saved = *ctx;
            ctx->gpr[3] = screen;
            InvokeIndirectCpu(0x807A8C90u, ctx);  // the screen's leaving animation
            *ctx = saved;
        }
    }
    // No Blooper, or one still on its way: the same everywhere.
    if (TestLog() && Netplay::Active() && static_cast<int32_t>(clock) > 0 && clock >= start && Memory::Read32(mgr + 8) == 0) {
        RT_LOGF("blooper", "the game stops its clock %u frames after the ink\n", clock - start);
    }
    if (runs) Memory::Write32(mgr + 8, clock - start + 1 < kOnlineClock ? clock + 1 : 0);
}
REGISTER_NATIVE_WRAPPER_AS(0x807A92B0, GessoMgr_Update_807a92b0, "GessoMgr_Update_807a92b0");
