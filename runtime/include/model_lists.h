#pragma once

// mkw100: the walks over a scene's models with fewer waits for memory, for scenes that scene_groups.cpp does not handle itself.
struct CpuContext;

void ModelLists_UpdateScnRoot(CpuContext* ctx);  // model_lists.cpp: ScnMgr::UpdateScnRoot
void ModelUpdate_SwitchScnRoot(CpuContext* ctx);  // model_update_ahead.cpp: ScnMgr::SwitchScnRoot
void ModelUpdate_Update(CpuContext* ctx);         // and ModelDirector::Update
