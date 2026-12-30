#pragma once

// mkw100: the walks over a scene's models with fewer waits for memory, for scenes that scene_groups.cpp does not handle itself.
struct CpuContext;

void ModelLists_UpdateScnRoot(CpuContext* ctx);  // model_lists.cpp: ScnMgr::UpdateScnRoot
