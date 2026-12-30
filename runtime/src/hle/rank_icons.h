#pragma once

#include <cstdint>

struct CpuContext;

// mkw100 position icons for 13th and up (runtime/src/hle/rank_icons.cpp).
namespace RankIcons {

// The icon for `place` (13..PlayerSlots::kMaxPlayers) in a race of `racers` is composed. With `showRacers`
// the picture has "/<racers>" under the place.
bool Available(uint32_t place, uint32_t racers, bool showRacers = false);

// The race HUD position counter `control` (CtrlRaceRankNum) shows `place`: for 13+ its texture
// pattern's 12th entry is the place's icon, for 1..12 the stock texture. Until 13+'s picture is ready
// the counter keeps an earlier one of this race; without one it is hidden until then.
// Allocates in the race scene's heap through `ctx` and restores it.
enum class Counter {
    Picture,    // the counter shows one
    Waiting,    // hidden for a moment, the picture is on its way: draw nothing instead
    NoPicture,  // hidden, and there will be none (no glyph file, or no memory): draw the place some other way
};
Counter Show(CpuContext* ctx, uint32_t control, uint32_t place, uint32_t racers, bool showRacers = false);

// Hides the counter until the next Show: the place is drawn some other way ([local_vs] simple_place).
Counter Hide(uint32_t control);

// `place` (any, from 1st) is about to be shown: composes its picture ahead of time, up to 12th the
// ones from 13th on. At most one place per counter.
void Expect(uint32_t place, uint32_t racers, bool showRacers = false);

// The race HUD lap counter `control` (CtrlRaceLap) shows `lap` of `laps` in a race of more than 8, the most its own pictures go to:
// numbers put together from the race clock's digits. Once a frame, after the counter's own update.
void ShowLaps(CpuContext* ctx, uint32_t control, uint32_t lap, uint32_t laps);

// A race is being built (Raceinfo's constructor): forget the last race's buffers and counters,
// which lived in its scene heaps.
void NewRace();

} // namespace RankIcons
