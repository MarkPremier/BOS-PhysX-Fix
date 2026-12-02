#pragma once
#define NOMINMAX
#include <NxPhysics.h>
#include <fluids/NxFluidDesc.h>

namespace Legacy241 {

struct ParticleData {
    NxU32 capacity = 0;
    NxU32* count = nullptr;
    float* position = nullptr;
    float* velocity = nullptr;
    float* life = nullptr;
    float* density = nullptr;
    NxU32* flags = nullptr;
    NxU32 positionStride = 0, velocityStride = 0, lifeStride = 0, densityStride = 0, flagsStride = 0;
    const char* name = nullptr;
};

struct EmitterDesc {
    NxMat34 pose;
    void* frameActor = nullptr;
    NxU32 type = 1, maxParticles = 0, shape = 1;
    float width = 1, height = 1;
    NxVec3 randomPosition{0, 0, 0};
    float randomAngle = 0, velocity = 1, rate = 100, lifetime = 1;
    NxU32 flags = 0x19;
    void* userData = nullptr;
    const char* name = nullptr;
};

struct FluidDesc {
    const EmitterDesc* emitterBegin = nullptr;
    const EmitterDesc* emitterEnd = nullptr;
    const EmitterDesc* emitterCapacity = nullptr;
    void* emitterAllocator = nullptr;
    ParticleData initial;
    NxU32 maxParticles = 1024;
    float restParticlesPerMeter = 50, restDensity = 1000, kernelRadius = 1.2f, motionLimit = 3.6f;
    NxU32 packetSize = 16;
    float stiffness = 20, viscosity = 6, damping = 0;
    NxVec3 externalAcceleration{0, 0, 0};
    float staticRestitution = 0.5f, staticAdhesion = 0.05f, dynamicRestitution = 0.5f, dynamicAdhesion = 0.5f;
    NxU32 simulationMethod = 1, collisionMethod = 3;
    ParticleData output;
    NxU32 flags = 1;
    void* userData = nullptr;
    const char* name = nullptr;
};

static_assert(sizeof(ParticleData) == 0x34);
static_assert(sizeof(EmitterDesc) == 0x70);
static_assert(offsetof(FluidDesc, initial) == 0x10);
static_assert(offsetof(FluidDesc, maxParticles) == 0x44);
static_assert(offsetof(FluidDesc, output) == 0x8C);
static_assert(offsetof(FluidDesc, flags) == 0xC0);

using LogFn = void (*)(const char*, ...);
using GetCookingFn = void* (__cdecl*)(unsigned version);
bool Initialize(void* softwareCore, LogFn log, GetCookingFn cooking, bool allowGpu);
// Level collision mirroring. The game cooks its level meshes with the 2.4.1
// NxCookTriangleMesh, then creates them with NxPhysicsSDK::createTriangleMesh.
void CaptureCookedMesh(const void* triangleMeshDesc241);
void BindMesh(void* mesh241);
// Static actors become static copies in the fluid scene. Dynamic and kinematic
// actors become kinematic copies that follow the game's actor every fixed step.
void MirrorActor(void* scene, const void* actorDesc241, void* actor241);
void ForgetActor(void* scene, void* actor241);
void SelfTestAt(const char* point); // diagnostics: BOS_SELFTEST=<point>
void RegisterScene(void* scene, const void* descriptor);
void ForgetScene(void* scene);
void ForgetAll();
void* CreateFluid(void* scene, const FluidDesc& descriptor);
bool ReleaseFluid(void* scene, void* fluid);
bool GetFluids(void* scene, void*** fluids, unsigned* count);
void Simulate(void* scene, float timeStep);
void Fetch(void* scene);
}
