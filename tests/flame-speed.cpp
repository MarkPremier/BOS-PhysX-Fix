// Measures how fast the flamethrower fluid (bostest2.fef, as the game passes it
// through the 2.4.1 interface) travels in the CPU fluid scene.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "../Legacy241.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

template<unsigned Slot, class Result, class... Args>
Result Call(void* object, Args... args) {
    using Method = Result (__thiscall*)(void*, Args...);
    return reinterpret_cast<Method>((*static_cast<void***>(object))[Slot])(object, args...);
}

template<class T> void Put(void* base, size_t offset, T value) {
    std::memcpy(static_cast<char*>(base) + offset, &value, sizeof(T));
}

struct Output {
    virtual void Error(int code, const char* msg, const char* file, int line) {
        std::printf("PhysX 2.4.1 error %d: %s (%s:%d)\n", code, msg, file, line);
    }
    virtual int Assert(const char* message, const char*, int) { std::puts(message); return 0; }
    virtual void Print(const char* message) { std::puts(message); }
};

int wmain(int argc, wchar_t** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 2) return 1;
    const float frame = argc > 2 ? static_cast<float>(_wtof(argv[2])) : 1.f / 60.f;
    HMODULE loader = LoadLibraryW(argv[1]);
    if (!loader) return 2;
    using Create = void* (__cdecl*)(unsigned, void*, void*, const void*);
    using Release = void (__cdecl*)();
    auto create = reinterpret_cast<Create>(GetProcAddress(loader, "NxCreatePhysicsSDK"));
    auto release = reinterpret_cast<Release>(GetProcAddress(loader, "NxReleasePhysicsSDK"));
    unsigned sdkDesc[]{0x10000, 256, 2048, 0};
    Output output;
    void* sdk = create(0x02040100, nullptr, &output, sdkDesc);
    if (!sdk) return 3;
    unsigned sceneDesc[0x58 / 4]{};
    Put(sceneDesc, 0x04, -98.1f);
    Put(sceneDesc, 0x18, 1.f / 60.f);
    Put(sceneDesc, 0x1C, 8u);
    void* scene = Call<4, void*>(sdk, sceneDesc);
    if (!scene) return 4;

    constexpr unsigned Capacity = 3000;
    unsigned count = 0;
    static NxVec3 position[Capacity];
    static float life[Capacity], density[Capacity];
    Legacy241::EmitterDesc emitter;
    emitter.pose.id();
    // Emit along +x from the origin (NxFluidEmitter emits along its local z).
    emitter.pose.M.setColumn(0, NxVec3(0, 0, -1));
    emitter.pose.M.setColumn(1, NxVec3(0, 1, 0));
    emitter.pose.M.setColumn(2, NxVec3(1, 0, 0));
    emitter.type = 1;
    emitter.shape = 1;
    emitter.width = 2.235f;
    emitter.height = 2.184f;
    emitter.randomPosition.set(0.1016f, 0.1016f, 0.1016f);
    emitter.randomAngle = 0.24f;
    emitter.velocity = 818.815f;
    emitter.rate = 400;
    emitter.lifetime = 5;
    emitter.maxParticles = 10000000;
    emitter.flags = 0x19;

    Legacy241::FluidDesc fluid;
    fluid.emitterBegin = &emitter;
    fluid.emitterEnd = &emitter + 1;
    fluid.maxParticles = Capacity;
    fluid.restParticlesPerMeter = 0.869f;
    fluid.restDensity = 938.14f;
    fluid.kernelRadius = 1.8f;
    fluid.motionLimit = 2.062f;
    fluid.packetSize = 16;
    fluid.stiffness = 58.312f;
    fluid.viscosity = 90.55f;
    fluid.damping = 0.35f;
    fluid.externalAcceleration.set(0, -60, 0);
    fluid.staticRestitution = 0.028f;
    fluid.staticAdhesion = 0.008f;
    fluid.dynamicRestitution = 0.3f;
    fluid.dynamicAdhesion = 0.3f;
    fluid.simulationMethod = 4;
    fluid.collisionMethod = 3;
    fluid.flags = 3;
    fluid.output = {Capacity, &count, &position[0].x, nullptr, life, density, nullptr,
                    sizeof(NxVec3), 0, sizeof(float), sizeof(float), 0, nullptr};
    void* instance = Call<70, void*>(scene, &fluid);
    if (!instance) return 5;

    // Mode "bob": like KT_Game, set the emitter pose every rendered frame, with a
    // small weapon sway, and print emission in 1/30 s windows.
    const bool bob = argc > 3 && wcscmp(argv[3], L"bob") == 0;
    void* emitterObject = Call<4, void**>(instance)[0];
    const NxMat34 basePose = emitter.pose;
    float time = 0, windowStart = 0;
    unsigned windowCount = 0;
    for (unsigned step = 1; time < 1.0f; ++step) {
        if (bob) {
            NxMat34 pose = basePose;
            pose.t.y += 0.3f * std::sin(time * 9.f);
            Call<2, void>(emitterObject, &pose);
        }
        Call<82, void>(scene, frame);
        Call<85, void>(scene);
        Call<84, bool>(scene, 1u, true, static_cast<unsigned*>(nullptr));
        time += frame;
        if (argc > 3 && wcscmp(argv[3], L"density") == 0) {
            if (step < 30 || !count) continue;
            unsigned zero = 0;
            float sum = 0;
            for (unsigned i = 0; i < count; ++i) {
                if (density[i] <= 0) ++zero;
                sum += density[i];
            }
            std::printf("step %u: particles=%u zero-density=%u mean=%.1f\n", step, count, zero, sum / count);
            if (step > 40) break;
            continue;
        }
        if (bob) {
            if (time - windowStart >= 1.f / 30.f - 1e-4f) {
                std::printf("%u ", count - windowCount);
                windowCount = count;
                windowStart = time;
            }
            continue;
        }
        if (step % static_cast<unsigned>(0.125f / frame + 0.5f)) continue;
        float front = 0, sumX = 0;
        for (unsigned i = 0; i < count; ++i) {
            front = std::max(front, position[i].x);
            sumX += position[i].x;
        }
        std::printf("t=%.3f particles=%u front=%.1f mean=%.1f\n", time, count, front, count ? sumX / count : 0.f);
    }
    if (bob) std::printf("\n");
    Call<71, void>(scene, instance);
    Call<5, void>(sdk, scene);
    release();
    return 0;
}
