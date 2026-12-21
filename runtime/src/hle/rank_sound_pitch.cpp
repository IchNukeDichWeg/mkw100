// mkw100: keeps the place-change jingle's pitch in its 12-player range.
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

#include "abi_bridge.h"
#include "guest_function_imports.h"

#include <cstdint>
#include <cstdio>

namespace {

// Return address of the 0x80717C48 call in Audio::RaceRSARPlayer::PlaySound (place sounds only).
constexpr uint32_t kPlaceSoundPitchReturn = 0x8071675C;

} // namespace

extern "C" void RankSoundPitch_80717c48(CpuContext* ctx) {
    if (ctx->lr == kPlaceSoundPitchReturn && ctx->gpr[5] == 0 &&
        static_cast<int32_t>(ctx->gpr[4]) < 0) {
        static bool logged = false;
        if (!logged) {
            logged = true;
            std::fprintf(stderr, "[rank-sound] place %d: jingle pitch held at 12th place's\n",
                         12 - static_cast<int32_t>(ctx->gpr[4]));
        }
        ctx->gpr[4] = 0;  // 12 - 12: 12th place's pitch
    }
    MKW_GUEST_NEXT(80717C48)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x80717C48, RankSoundPitch_80717c48, "RankSoundPitch_80717c48");
