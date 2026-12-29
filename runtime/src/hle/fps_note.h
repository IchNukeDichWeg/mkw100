#pragma once

#include <imgui.h>

// mkw100: the red line under a setting in F10 that costs FPS, for those who only look for more of it. Measured numbers only, with the
// size of the field; from where: docs/mkw100/racers-1024.md, "What costs FPS".
inline void FpsNote(const char* text) { ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "%s", text); }
