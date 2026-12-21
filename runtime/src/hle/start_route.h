#pragma once

#include <cstdint>

// start_route.cpp: past 255 racers, each CPU starts towards the route point ahead of its grid slot.
namespace StartRoute {
// Every Raceinfo::Update (race_oracle.cpp), any race.
void RaceFrame(uint32_t raceinfo);
} // namespace StartRoute
