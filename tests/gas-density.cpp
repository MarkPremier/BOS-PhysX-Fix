// Simulates the hallucinogen gas grenade (hallu_explo.fef) with the values the
// game passes through the 2.4.1 interface and reports, over the cloud's life,
// particle density statistics and what FluidRender.fx would draw from them.
// Run once with the GPU backend and once with BoS-PhysX.ini [PhysX] Gpu=0.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "../Legacy241.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <vector>

// Optional overrides (game units, already scaled by 10.16) to try fuller clouds.
static float Env(const char* name, float fallback) {
    const char* v = std::getenv(name);
    return v ? static_cast<float>(std::atof(v)) : fallback;
}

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

// FluidRender.fx sprite rule with hallu_explo.fef layer 1 values.
static void Sprite(float density, float& size, float& alpha) {
    const float start = 1, scale = 1.f / 301.67f, sizeLog = 9.150990f, minimum = 1005, spriteScale = 5652.99f;
    const float d = std::max(minimum, std::exp(sizeLog - (density - start) * scale));
    size = d;
    alpha = std::max(0.f, 1 - d / spriteScale);
}

int wmain(int argc, wchar_t** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 2) return 1;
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

    constexpr unsigned Capacity = 1200;
    unsigned count = 0;
    static NxVec3 position[Capacity];
    static float life[Capacity], density[Capacity];
    Legacy241::EmitterDesc emitter;
    emitter.pose.id();
    emitter.pose.t.set(0, 20, 0);
    emitter.type = 2;  // constant flow rate
    emitter.shape = 2; // ellipse
    emitter.width = emitter.height = Env("GAS_SIZE", 6.654f);
    emitter.randomPosition.set(0.325f, 0.091f, 0.041f);
    emitter.randomAngle = 0.148f;
    emitter.velocity = Env("GAS_VEL", 23.366f);
    emitter.rate = Env("GAS_RATE", 40);
    emitter.lifetime = 7;
    emitter.maxParticles = static_cast<NxU32>(Env("GAS_EMAX", 200));
    emitter.flags = 0x19;

    Legacy241::FluidDesc fluid;
    fluid.emitterBegin = &emitter;
    fluid.emitterEnd = &emitter + 1;
    fluid.maxParticles = static_cast<NxU32>(Env("GAS_FMAX", 400));
    fluid.restParticlesPerMeter = 0.540f;
    fluid.restDensity = 1000;
    fluid.kernelRadius = 1.8f;
    fluid.motionLimit = 1.4f;
    fluid.packetSize = 16;
    fluid.stiffness = 20;
    fluid.viscosity = 18.6f;
    fluid.damping = 0.17f;
    fluid.externalAcceleration.set(0, 7.4f, 0);
    fluid.staticRestitution = 0.083f;
    fluid.staticAdhesion = 0;
    fluid.dynamicRestitution = 0.5f;
    fluid.dynamicAdhesion = 0.5f;
    fluid.simulationMethod = 1; // SPH
    fluid.collisionMethod = 3;
    fluid.flags = 3;            // visualization | disable gravity
    fluid.output = {Capacity, &count, &position[0].x, nullptr, life, density, nullptr,
                    sizeof(NxVec3), 0, sizeof(float), sizeof(float), 0, nullptr};
    void* instance = Call<70, void*>(scene, &fluid);
    if (!instance) return 5;
    void* emitterObject = Call<4, void**>(instance)[0];

    const float step = 1.f / 60.f;
    const float reports[]{0.25f, 0.5f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f, 5.5f, 7.0f};
    size_t next = 0;
    for (int frame = 1; next < std::size(reports); ++frame) {
        const float time = frame * step;
        static const float emitTime = Env("GAS_EMIT", 1.5f);
        if (std::fabs(time - emitTime) < step / 2) Call<28, void>(emitterObject, 0x10, false); // emitTime 1.5 s
        Call<82, void>(scene, step);
        Call<85, void>(scene);
        Call<84, bool>(scene, 1u, true, static_cast<unsigned*>(nullptr));
        if (time + step / 2 < reports[next]) continue;
        ++next;
        std::vector<float> d(density, density + count);
        std::sort(d.begin(), d.end());
        float sizeSum = 0, alphaSum = 0, minY = 1e9f, maxY = -1e9f, spread = 0;
        unsigned invisible = 0;
        NxVec3 centre(0, 0, 0);
        for (unsigned i = 0; i < count; ++i) centre += position[i];
        if (count) centre *= 1.f / count;
        for (unsigned i = 0; i < count; ++i) {
            float size, alpha;
            Sprite(density[i], size, alpha);
            sizeSum += size;
            alphaSum += alpha;
            invisible += alpha <= 0.02f;
            minY = std::min(minY, position[i].y);
            maxY = std::max(maxY, position[i].y);
            spread += (position[i] - centre).magnitude();
        }
        if (!count) { std::printf("t=%.2f no particles\n", time); continue; }
        std::printf("t=%.2f n=%3u density min/med/max %6.0f %6.0f %6.0f | sprite size %5.0f alpha %.2f invisible %3u | "
                    "centre y %6.1f (y %6.1f..%6.1f) spread %5.1f\n",
                    time, count, d.front(), d[d.size() / 2], d.back(), sizeSum / count, alphaSum / count, invisible,
                    centre.y, minY, maxY, spread / count);
    }
    Call<71, void>(scene, instance);
    Call<5, void>(sdk, scene);
    release();
    return 0;
}
