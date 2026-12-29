#pragma once

#include <cstdint>

struct CpuContext;

// mkw100 position icons for 13th and up (runtime/src/hle/rank_icons.cpp).
namespace RankIcons {

// The icon for `place` (13..PlayerSlots::kMaxPlayers) in a race of `racers` is composed. With `showRacers`
// the picture has "/<racers>" under the place.
bool Available(uint32_t place, uint32_t racers, bool showRacers = false);

// The race HUD position counter `control` (CtrlRaceRankNum) shows `place`: for 13+ its texture
// pattern's 12th entry is the place's icon, for 1..12 the stock texture. False when 13+ has no
// icon: the counter is hidden then, and shown again at the next place with a picture. Allocates in
// the race scene's heap through `ctx` and restores it.
bool Show(CpuContext* ctx, uint32_t control, uint32_t place, uint32_t racers, bool showRacers = false);

// The race HUD lap counter `control` (CtrlRaceLap) shows `lap` of `laps` in a race of more than 8, the most its own pictures go to:
// numbers put together from the race clock's digits. Once a frame, after the counter's own update.
void ShowLaps(CpuContext* ctx, uint32_t control, uint32_t lap, uint32_t laps);

// A race is being built (Raceinfo's constructor): forget the last race's buffers and counters,
// which lived in its scene heaps.
void NewRace();

} // namespace RankIcons
