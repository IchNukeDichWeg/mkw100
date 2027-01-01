#pragma once

#include <cstdint>

struct CpuContext;

// mkw100 tests: hle/fall_trace.cpp, MKW100_TEST_FALLS and MKW100_TEST_FALL_AT.
bool FallTrace_On();
void FallTrace_Asked(uint32_t holder, bool leftOut);       // 0x806AB6B0: a kart left the course
void FallTrace_Step(uint32_t manager, bool begins);        // around Effects::Mgr::Update
void FallTrace_RaceFrame(CpuContext* ctx, uint32_t raceinfo);  // once a race step, online as well
