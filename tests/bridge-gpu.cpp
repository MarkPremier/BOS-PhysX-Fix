// Direct test of bridge284 (PhysX 2.8.4 GPU fluids), without the 2.4.1 layer:
// a particle dropped onto a static mesh floor, and one fired at a kinematic box.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "../bridge284.h"

static void Log(const char* format, ...) {
    va_list args;
    va_start(args, format);
    std::vprintf(format, args);
    va_end(args);
    std::putchar('\n');
}

static BrFluid Fluid(unsigned* count, float* positions) {
    BrFluid f{};
    f.maxParticles = 16;
    f.packetSizeMultiplier = 16;
    f.simulationMethod = 2; // no particle interaction
    f.collisionMethod = 3;
    f.flags = 8;            // enabled
    f.restParticlesPerMeter = 1;
    f.restDensity = 1000;
    f.kernelRadiusMultiplier = 1.2f;
    f.motionLimitMultiplier = 3.6f;
    f.collisionDistanceMultiplier = 0.12f;
    f.stiffness = 20;
    f.viscosity = 6;
    f.staticRestitution = 0.5f;
    f.staticAdhesion = 0.05f;
    f.dynamicRestitution = 0.5f;
    f.dynamicAdhesion = 0.5f;
    f.collisionResponse = 0.2f;
    f.numParticlesPtr = count;
    f.pos = positions;
    f.posStride = 12;
    return f;
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    // Options that mimic the 2.4.1 layer: ids (an ID buffer), flags (0xB), sync (SyncFluid every step).
    bool useIds = false, useFlags = false, useSync = false, useTeleport = false;
    for (int i = 1; i < argc; ++i) {
        useTeleport |= !std::strcmp(argv[i], "teleport");
        useIds |= !std::strcmp(argv[i], "ids");
        useFlags |= !std::strcmp(argv[i], "flags");
        useSync |= !std::strcmp(argv[i], "sync");
    }
    if (!Bridge_Init(Log)) return 1;
    const float identity[12]{1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};
    int failures = 0;
    unsigned ids[16]{};
    for (int gravityCase = 0; gravityCase < 2; ++gravityCase) {
        const float gravity[3]{0, gravityCase ? -9.81f : 0.f, 0};
        void* scene = Bridge_CreateScene(gravity, 1.f / 60.f, 1, 1, nullptr, nullptr, 0);
        if (!scene) return 2;
        const float points[]{-20, 0, -20, -20, 0, 20, 20, 0, 20, 20, 0, -20};
        const unsigned triangles[]{0, 1, 2, 0, 2, 3};
        BrShape floor{};
        floor.type = BR_TRIMESH;
        std::memcpy(floor.pose, identity, sizeof(identity));
        floor.meshKey = points;
        floor.verts = points;
        floor.nv = 4;
        floor.tris = triangles;
        floor.nt = 2;
        if (!Bridge_CreateActor(scene, 0, identity, &floor, 1)) return 3;
        BrShape box{};
        box.type = BR_BOX;
        std::memcpy(box.pose, identity, sizeof(identity));
        box.dims[0] = 1; box.dims[1] = 5; box.dims[2] = 5;
        float boxPose[12]{1, 0, 0, 0, 1, 0, 0, 0, 1, 5, 20, 0};
        float farPose[12]{1, 0, 0, 0, 1, 0, 0, 0, 1, 100, 20, 0};
        void* mover = Bridge_CreateActor(scene, 1, useTeleport ? farPose : boxPose, &box, 1);
        if (useTeleport) Bridge_SetActorPose(mover, boxPose);
        if (!mover) return 4;

        unsigned count = 0;
        float positions[16 * 3]{};
        BrFluid desc = Fluid(&count, positions);
        if (useIds) { desc.id = ids; desc.idStride = 4; }
        if (useFlags) desc.flags = 0xB;
        for (int i = 1; i < argc; ++i)
            if (!std::strncmp(argv[i], "max", 3)) desc.maxParticles = static_cast<unsigned>(std::atoi(argv[i] + 3));
        void* fluid = Bridge_CreateFluid(scene, &desc, nullptr, 0);
        if (!fluid) return 5;
        // Particle 0 rests above the floor (falls only with gravity); particle 1
        // flies along +x at y = 20 into the kinematic box at x = 5.
        bool atOrigin = false;
        for (int i = 1; i < argc; ++i) atOrigin |= !std::strcmp(argv[i], "origin");
        float start[6]{0, 2, 0, 0, 20, 0};
        const float velocity[6]{0, 0, 0, 17.3f, 0, 0};
        if (atOrigin) {
            // Fire from the world origin at a box centred on y = 0.
            start[4] = 0;
            boxPose[10] = 0;
            Bridge_SetActorPose(mover, boxPose);
        }
        Bridge_AddParticles(fluid, start, 12, velocity, 12, nullptr, 0, 2);
        for (int i = 0; i < 90; ++i) {
            Bridge_MoveActor(mover, boxPose);
            if (useSync) Bridge_SyncFluid(fluid, &desc, nullptr, 0);
            Bridge_Simulate(scene, 1.f / 60.f);
            Bridge_Fetch(scene);
        }
        std::printf("gravity %.2f: %u particles", gravity[1], count);
        for (unsigned i = 0; i < count; ++i)
            std::printf("  (%.2f %.2f %.2f)", positions[i * 3], positions[i * 3 + 1], positions[i * 3 + 2]);
        std::printf("\n");
        for (unsigned i = 0; i < count; ++i) {
            const float x = positions[i * 3], y = positions[i * 3 + 1];
            if (i == 1 && x > 4.6f) { std::printf("  box missed\n"); ++failures; }
            if (i == 0 && gravityCase && y < -0.5f) { std::printf("  floor missed\n"); ++failures; }
        }
        Bridge_ReleaseFluid(scene, fluid);
        Bridge_ReleaseScene(scene);
    }
    std::printf(failures ? "bridge GPU test FAILED\n" : "bridge GPU test passed\n");
    return failures;
}
