#pragma once

#include <cstdint>

struct CpuContext;

namespace KartBatch {
void BeginFrame();
void EndFrame();
bool CpuResource(uint32_t res);
void Camera(uint32_t view);  // the matrix (guest memory) that this picture is seen with, before its models are drawn
bool HasArchives();  // false: CpuResource knows none now
bool Draw(CpuContext* ctx, bool simple, void (*draw)(CpuContext*));
}
