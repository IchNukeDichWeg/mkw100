#pragma once

#include <cstdint>

// mkw100 tests: hle/fall_trace.cpp, MKW100_TEST_FALLS.
bool FallTrace_On();
void FallTrace_Asked(uint32_t holder, bool leftOut);       // 0x806AB6B0: a kart left the course
void FallTrace_Step(uint32_t manager, bool begins);        // around Effects::Mgr::Update
