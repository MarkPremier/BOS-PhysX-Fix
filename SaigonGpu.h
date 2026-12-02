#pragma once
#include "bridge284.h"

extern "C" {
using CreateFluidFn = void* (__fastcall*)(void*, void*, const void*);
void Gpu_SetLog(BridgeLogFn log);
void Gpu_OnSceneCreated(void* scene, const void* descriptor);
void* Gpu_CreateFluid(void* scene, void* edx, const void* descriptor, CreateFluidFn original);
void Gpu_BeforeReleaseFluid(void* scene, void* fluid);
void Gpu_BeforeReleaseScene(void* scene);
void Gpu_ReleaseAll();
void Gpu_OnSimulate(void* scene, float dt);
void Gpu_OnFetched(void* scene);
int Gpu_WorldBounds(void* fluid, void* bounds);
int Gpu_IsBridged(void* fluid);
}
