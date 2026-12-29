#pragma once

#include <cstdint>

// mkw100: hle/sound_ahead.cpp
struct CpuContext;

namespace SoundAhead {
// The game's Audio::KartActor::Update, with the data of karts further on asked for early.
void KartActorUpdate(CpuContext* ctx);
// A walk over RaceMgr's list of sound sources (audio_source_cap.cpp) is at `source`, the place-th one, whose link is at +link.
void Source(uint32_t place, uint32_t source, uint32_t link);
}
