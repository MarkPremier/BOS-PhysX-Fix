#include "bridge284.h"
#include <cstdarg>
#include <cstdio>

void Log(const char* format, ...) {
    va_list args;
    va_start(args, format);
    std::vprintf(format, args);
    va_end(args);
    std::puts("");
}

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (!Bridge_Init(Log)) return 1;
    const float gravity[]{0.f, -60.f, 0.f};
    void* scene = Bridge_CreateScene(gravity, 1.f / 60.f, 4, 0, nullptr, nullptr, 0);
    if (!scene) return 2;

    // The fire plume from Mods/BoS/fluids/bostest23.fef.
    constexpr unsigned Capacity = 3000;
    unsigned count = 0;
    static float positions[Capacity][3], lifetimes[Capacity], densities[Capacity];
    BrFluid f{};
    f.maxParticles = Capacity;
    f.packetSizeMultiplier = 16;
    f.simulationMethod = 4;
    f.collisionMethod = 3;
    f.flags = 9;
    f.restParticlesPerMeter = 14.332f;
    f.restDensity = 938.1398f;
    f.kernelRadiusMultiplier = 1.8f;
    f.motionLimitMultiplier = 2.062f;
    f.collisionDistanceMultiplier = 0.12f;
    f.stiffness = 58.312f;
    f.viscosity = 90.55f;
    f.damping = 0.35f;
    f.staticRestitution = 0.028f;
    f.staticAdhesion = 0.008f;
    f.dynamicRestitution = 0.3f;
    f.dynamicAdhesion = 0.3f;
    f.collisionResponse = 0.2f;
    f.numParticlesPtr = &count;
    f.pos = &positions[0][0];
    f.posStride = sizeof(positions[0]);
    f.life = lifetimes;
    f.lifeStride = sizeof(lifetimes[0]);
    f.density = densities;
    f.densityStride = sizeof(densities[0]);

    BrEmitter emitter{
        {-0.586773098f, -0.001781848f, -0.809749365f,
          0.f, 0.999997497f, -0.002200487f,
          0.809751332f, -0.001291187f, -0.586771607f,
          58.619472504f, 20.075771332f, -358.400970459f},
        1, 1, 1000000, 25,
        0.388f, 0.388f, {0.01f, 0.01f, 0.01f}, 3.14f, 80.6f, 400.f, 2.649f,
    };
    void* fluid = Bridge_CreateFluid(scene, &f, &emitter, 1);
    if (!fluid) { Bridge_ReleaseScene(scene); return 3; }
    unsigned peak = 0;
    double wait = 0;
    for (unsigned i = 0; i < 30; ++i) {
        Bridge_Simulate(scene, 1.f / 60.f);
        wait += Bridge_Fetch(scene);
        if (count > peak) peak = count;
    }
    std::printf("GPU particles: %u (peak %u), mean wait %.2f ms\n", count, peak, wait / 30);
    Bridge_ReleaseFluid(scene, fluid);
    Bridge_ReleaseScene(scene);
    return peak > 0 && peak <= Capacity ? 0 : 4;
}
