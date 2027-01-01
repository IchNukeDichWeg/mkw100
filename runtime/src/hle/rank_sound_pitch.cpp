// mkw100: keeps the place-change jingle's pitch in its 12-player range, and can leave the jingle out.
//
// Audio::RaceRSARPlayer::PlaySound (0x80716608) handles the HUD's place-change sounds
// (229 = place gained, 230 = place lost; CtrlRaceRankNum::OnUpdate plays them). Right after
// starting one it reads the local racer's place from RaceinfoPlayer+0x20 and calls 0x80717C48
// (sound handle, value, variable index 0), which writes `12 - place` into the sequence's local
// variable 0 through nw4r::snd::SeqSound::WriteVariable. The sequence turns that variable into
// the jingle's pitch: 1st place = 11 (highest) ... 12th place = 0 (lowest). Past 12 the value goes
// negative (200th = -188), a range the sequence was never written for, and the jingle comes out
// as a very high, piercing tone. Places past 12 are given 12th place's value instead, so they
// sound like 12th did. Places 1-12 are untouched, so a 12-player race plays exactly as before.
// Place 255 is the game's "none" in a byte, so it comes as -1 and gives 13, higher than 1st place: one
// high jingle on the way past it (heard by the user in a video, 30.12.2026). It is held as well.
// The game also cuts 12 - place to 16 bits (extsh, 0x80716754). In the test builds with more than 65,535 racers places 32,781 to 65,548
// came out above 0 again, and so every second 65,536 (heard by the user, 01.01.2027). So the place itself decides, not that number.
//
// While the camera is with another racer the counter shows that one's place, but the pitch would still come from the player's: a player
// knocked out in 900th place heard every change of the leader as the lowest, slowest jingle. No place sounds then.
//
// In a big race the place changes all the time, so the jingle hardly ever stops. With [local_vs] place_sound = false (F10) PlaySound
// starts neither sound and returns no handle, as it does itself with these two once the race is over (0x807166A0).

#include "abi_bridge.h"
#include "guest_abi/wide_bytes.h"
#include "guest_function_imports.h"
#include "hle/netplay.h"
#include "hle_stubs.h"
#include "memory.h"
#include "hle/tv_camera.h"
#include "local_vs.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <utility>

namespace {

// Return address of the 0x80717C48 call in Audio::RaceRSARPlayer::PlaySound (place sounds only).
constexpr uint32_t kPlaceSoundPitchReturn = 0x8071675C;
constexpr uint32_t kPlaceGainedSound = 229, kPlaceLostSound = 230;
constexpr uint32_t kRankRacedata = 0x809BD728, kRankRaceinfo = 0x809BD730, kRankRacerOfScreen = 0x80531F70;  // (Racedata*, screen) -> racer
uint32_t s_screen = 0;  // of the sound that is being started

// The place the jingle is for, as large as it is; 0 if there is no race.
uint32_t PlaceHeard(CpuContext* ctx) {
    const uint32_t raceinfo = Memory::Read32(kRankRaceinfo), players = Memory::IsObjectRam(raceinfo) ? Memory::Read32(raceinfo + 0xC) : 0;
    if (!Memory::IsObjectRam(players)) return 0;
    const CpuContext saved = *ctx;
    ctx->gpr[3] = Memory::Read32(kRankRacedata);
    ctx->gpr[4] = s_screen;
    InvokeIndirectCpu(kRankRacerOfScreen, ctx);
    const uint32_t racer = WideBytes::Racer(ctx->gpr[3]);
    *ctx = saved;
    const uint32_t player = Memory::Read32(players + 4 * racer);
    return Memory::IsObjectRam(player) ? WideBytes::Read(player + 0x20) : 0;
}

// Tests: MKW100_TEST_SOUND_BEATS=1 also prints how long each place jingle sounds, in blocks of 3 ms. A place changes several times a
// second in a big race and each jingle cuts the one before off, so only one every 4 seconds is started then.
namespace RankSoundLength {
uint32_t s_handle = 0, s_sound = 0, s_id = 0, s_from = 0, s_next = 0;

bool On() {
    static const bool on = std::getenv("MKW100_TEST_SOUND_BEATS") != nullptr;
    return on;
}

void End(const char* how) {
    std::printf("[rank-length] sound %u: %u blocks, %s\n", s_id, Audio_HLE_BlocksDelivered() - s_from, how);
    s_handle = 0;
}

void Started(uint32_t id, uint32_t handle) {
    if (!On()) return;
    if (handle == 0 || Memory::Read32(handle) == 0) return;
    s_handle = handle;
    s_sound = Memory::Read32(handle);
    s_id = id;
    s_from = Audio_HLE_BlocksDelivered();
}

bool Skip() {
    static uint32_t last = 0;
    if (!On()) return false;
    if (s_handle != 0 && Audio_HLE_BlocksDelivered() - s_from > 1300) End("still there after 4 s");
    if (s_handle != 0 || (last != 0 && Audio_HLE_BlocksDelivered() - last < 1333)) return true;
    last = Audio_HLE_BlocksDelivered();
    return false;
}
} // namespace RankSoundLength

} // namespace

void RankSound_TestBeat() {
    using namespace RankSoundLength;
    if (s_handle != 0 && Memory::Read32(s_handle) != s_sound) End("to its end");
}

extern "C" void RankSoundPitch_80717c48(CpuContext* ctx) {
    if (ctx->lr == kPlaceSoundPitchReturn && ctx->gpr[5] == 0) {
        if (const uint32_t place = PlaceHeard(ctx); place < 1 || place > 12) {
            static bool logged = false;
            if (!std::exchange(logged, true)) std::fprintf(stderr, "[rank-sound] place %u: jingle pitch held at 12th place's\n", place);
            ctx->gpr[4] = 0;  // 12 - 12: 12th place's pitch
        }
    }
    if (ctx->lr == kPlaceSoundPitchReturn) RankSoundLength::Started(RankSoundLength::s_next, ctx->gpr[3]);
    MKW_GUEST_NEXT(80717C48)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x80717C48, RankSoundPitch_80717c48, "RankSoundPitch_80717c48");

// SoundHandle* Audio::RaceRSARPlayer::PlaySound(this, u32 sound, u8 screen).
extern "C" void RankSound_Play_80716608(CpuContext* ctx) {
    const uint32_t sound = ctx->gpr[4];
    s_screen = ctx->gpr[5] & 0xFF;
    if ((sound == kPlaceGainedSound || sound == kPlaceLostSound) && !Netplay::Active() && TvCamera::Shown() > 0) {
        ctx->gpr[3] = 0;
        return;
    }
    if ((sound == kPlaceGainedSound || sound == kPlaceLostSound) && !LocalVs::PlaceSound()) {
        static bool logged = false;
        if (!logged) {
            logged = true;
            std::fprintf(stderr, "[rank-sound] off: no sound when the place changes\n");
        }
        ctx->gpr[3] = 0;
        return;
    }
    if (sound == kPlaceGainedSound || sound == kPlaceLostSound) {
        if (RankSoundLength::Skip()) {
            ctx->gpr[3] = 0;
            return;
        }
        RankSoundLength::s_next = sound;
    }
    MKW_GUEST_NEXT(80716608)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x80716608, RankSound_Play_80716608, "RankSound_Play_80716608");
