#pragma once

#include <cstdint>

// write_watch.cpp: debugging aid, a hardware write watch on one guest word (MKW100_WATCH_WRITE).
namespace WriteWatch {
// Every Raceinfo::Update (race_oracle.cpp); does nothing without the variable.
void RaceFrame(uint32_t raceinfo);
} // namespace WriteWatch
