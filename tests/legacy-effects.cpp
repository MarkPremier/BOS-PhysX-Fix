#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "../Legacy241.h"
#include <cstdio>
#include <cstring>

template<unsigned Slot, class Result, class... Args>
Result Call(void* object, Args... args) {
    using Method = Result (__thiscall*)(void*, Args...);
    return reinterpret_cast<Method>((*static_cast<void***>(object))[Slot])(object, args...);
}

template<class T> void Put(unsigned* words, size_t offset, T value) {
    static_assert(sizeof(T) == 4);
    std::memcpy(reinterpret_cast<char*>(words) + offset, &value, sizeof(T));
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
    if (argc != 2) return 1;
    HMODULE loader = LoadLibraryW(argv[1]);
    if (!loader) return 2;
    using Create = void* (__cdecl*)(unsigned, void*, void*, const void*);
    using Release = void (__cdecl*)();
    auto create = reinterpret_cast<Create>(GetProcAddress(loader, "NxCreatePhysicsSDK"));
    auto release = reinterpret_cast<Release>(GetProcAddress(loader, "NxReleasePhysicsSDK"));
    if (!create || !release) return 3;

    unsigned sdkDesc[]{0x10000, 256, 2048, 0};
    Output output;
    for (unsigned run = 1; run <= 2; ++run) {
        void* sdk = create(0x02040100, nullptr, &output, sdkDesc);
        if (!sdk || !Call<23, unsigned>(sdk)) return 4;
        unsigned sceneDesc[0x58 / 4]{};
        Put(sceneDesc, 0x04, -1.f);
        Put(sceneDesc, 0x18, 1.f / 60.f);
        Put(sceneDesc, 0x1C, 8u);
        Put(sceneDesc, 0x2C, 1u);
        Put(sceneDesc, 0x38, 1u); // Ground plane at y=0
        void* scene = Call<4, void*>(sdk, sceneDesc);
        if (!scene || sceneDesc[0x2C / 4] != 1) return 5;

        constexpr unsigned Capacity = 3000;
        unsigned count = 0;
        NxVec3 particles[Capacity];
        float life[Capacity]{}, density[Capacity]{};
        Legacy241::EmitterDesc emitter;
        emitter.pose.id();
        emitter.pose.t.set(0, 5, 0);
        emitter.type = 2;
        emitter.width = emitter.height = 0.388f;
        emitter.maxParticles = 1000000;
        emitter.velocity = 80.6f;
        emitter.rate = 400;
        emitter.lifetime = 2.649f;

        Legacy241::FluidDesc fluid;
        fluid.emitterBegin = &emitter;
        fluid.emitterEnd = &emitter + 1;
        fluid.maxParticles = Capacity;
        fluid.restParticlesPerMeter = 14.332f;
        fluid.restDensity = 938.1398f;
        fluid.kernelRadius = 1.8f;
        fluid.motionLimit = 2.062f;
        fluid.stiffness = 58.312f;
        fluid.viscosity = 90.55f;
        fluid.damping = 0.35f;
        fluid.simulationMethod = 4;
        fluid.output = {Capacity, &count, &particles[0].x, nullptr, life, density, nullptr,
                        sizeof(NxVec3), 0, sizeof(float), sizeof(float), 0, nullptr};
        void* instance = Call<70, void*>(scene, &fluid);
        if (!instance || Call<72, unsigned>(scene) != 1 || Call<73, void**>(scene)[0] != instance) return 6;
        if (Call<3, unsigned>(instance) != 1 || Call<26, unsigned>(instance) != Capacity) return 7;
        void* actualEmitter = Call<4, void**>(instance)[0];
        if (!actualEmitter || Call<1, void*>(actualEmitter) != instance || Call<25, float>(actualEmitter) != 400) return 8;

        NxVec3 gravity(0.f, -60.f, 0.f);
        Call<3, void>(scene, &gravity);
        for (unsigned i = 0; i < 30; ++i) {
            Call<82, void>(scene, 1.f / 60.f);
            Call<85, void>(scene);
            unsigned error = 0;
            if (!Call<84, bool>(scene, 1u, true, &error) || error) return 9;
        }
        std::printf("run %u: %u emitted particles, first y=%.3f, life=%.3f, density=%.3f\n",
                    run, count, particles[0].y, life[0], density[0]);
        if (!count || count > Capacity || particles[0].y >= 4.8f || life[0] <= 0 || density[0] <= 0) return 10;
        NxBounds3 bounds;
        Call<36, void>(instance, &bounds);
        if (bounds.min.x > bounds.max.x) return 11;
        Legacy241::FluidDesc saved;
        if (!Call<38, bool>(instance, &saved) || saved.maxParticles != Capacity) return 12;
        Call<2, void>(instance, actualEmitter);
        if (Call<3, unsigned>(instance)) return 13;

        NxVec3 replacement[Capacity];
        unsigned replacementCount = 0;
        auto newOutput = fluid.output;
        newOutput.position = &replacement[0].x;
        newOutput.count = &replacementCount;
        Call<6, void>(instance, &newOutput);
        auto actualOutput = Call<7, Legacy241::ParticleData>(instance);
        if (actualOutput.position != newOutput.position) return 14;

        Call<71, void>(scene, instance);
        if (Call<72, unsigned>(scene)) return 15;
        NxVec3 initial(0, 0.5f, 0);
        NxVec3 settled;
        NxU32 initialCount = 1, settledCount = 0;
        Legacy241::FluidDesc falling;
        falling.maxParticles = 1;
        falling.simulationMethod = 2; // Ballistic test particle
        falling.initial = {1, &initialCount, &initial.x, nullptr, nullptr, nullptr, nullptr, sizeof(NxVec3)};
        falling.output = {1, &settledCount, &settled.x, nullptr, nullptr, nullptr, nullptr, sizeof(NxVec3)};
        void* groundFluid = Call<70, void*>(scene, &falling);
        if (!groundFluid) return 16;
        for (unsigned i = 0; i < 30; ++i) {
            Call<82, void>(scene, 1.f / 60.f);
            Call<85, void>(scene);
            if (!Call<84, bool>(scene, 1u, true, static_cast<unsigned*>(nullptr))) return 17;
        }
        std::printf("run %u: ground-plane particle y=%.3f\n", run, settled.y);
        if (settledCount != 1 || settled.y < -0.05f || settled.y > 0.5f) return 18;
        Call<71, void>(scene, groundFluid);
        Call<5, void>(sdk, scene);
        release();
    }
    return 0;
}
