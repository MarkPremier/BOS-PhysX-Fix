// Replays the exact bridge284 call sequence the 2.4.1 layer makes in
// moving-collision.exe, optionally after loading the 2.4.1 PhysX core first.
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

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    const bool load241 = argc > 1 && !std::strcmp(argv[1], "core241");
    if (load241) {
        HMODULE core = LoadLibraryW(L"C:\\Program Files (x86)\\NVIDIA Corporation\\PhysX\\Engine\\v2.4.1\\PhysXCore.dll");
        std::printf("2.4.1 core %p\n", core);
        using Create = void* (__cdecl*)(unsigned, void*, void*, const void*);
        auto create = core ? reinterpret_cast<Create>(GetProcAddress(core, "NpCreatePhysicsSDK")) : nullptr;
        unsigned sdkDesc[]{0x10000, 256, 2048, 0};
        if (create) std::printf("2.4.1 sdk %p\n", create(0x02040100, nullptr, nullptr, sdkDesc));
    }
    for (int i = 1; i < argc; ++i)
        if (!std::strcmp(argv[i], "shim"))
            std::printf("shim %p\n", LoadLibraryW(L"..\\PhysXLoader.dll"));
    if (argc > 2 && !std::strcmp(argv[2], "core263")) {
        HMODULE core = LoadLibraryExW(L"C:\\Program Files (x86)\\NVIDIA Corporation\\PhysX\\Engine\\v2.6.3\\PhysXCore.dll",
                                      nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        std::printf("2.6.3 core %p\n", core);
    }
    if (!Bridge_Init(Log)) return 1;
    const float gravity[3]{0, 0, 0};
    void* scene = Bridge_CreateScene(gravity, 1.f / 60.f, 1, 1, nullptr, nullptr, 0);
    BrShape box{};
    box.type = BR_BOX;
    const float identity[12]{1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};
    std::memcpy(box.pose, identity, sizeof(identity));
    box.dims[0] = 1; box.dims[1] = 5; box.dims[2] = 5;
    float farPose[12]{1, 0, 0, 0, 1, 0, 0, 0, 1, 100, 0, 0}, nearPose[12]{1, 0, 0, 0, 1, 0, 0, 0, 1, 5, 0, 0};
    void* mover = Bridge_CreateActor(scene, 1, farPose, &box, 1);

    unsigned count = 0, ids[1]{};
    float position[3]{};
    BrFluid f{};
    f.maxParticles = 1; f.packetSizeMultiplier = 16; f.simulationMethod = 2; f.collisionMethod = 3; f.flags = 0xB;
    f.restParticlesPerMeter = 1; f.restDensity = 1000; f.kernelRadiusMultiplier = 1.2f; f.motionLimitMultiplier = 3.6f;
    f.collisionDistanceMultiplier = 0.12f; f.stiffness = 20; f.viscosity = 6;
    f.staticRestitution = 0.5f; f.staticAdhesion = 0.05f; f.dynamicRestitution = 0.5f; f.dynamicAdhesion = 0.5f;
    f.collisionResponse = 0.2f;
    f.numParticlesPtr = &count; f.pos = position; f.posStride = 12; f.velStride = 12; f.lifeStride = 4;
    f.densityStride = 4; f.flagStride = 4; f.id = ids; f.idStride = 4;
    void* fluid = Bridge_CreateFluid(scene, &f, nullptr, 0);
    const float startX = getenv("START_X") ? (float)atof(getenv("START_X")) : 0.f;
    const float start[3]{startX, 0, 0}, velocity[3]{17.3f, 0, 0};
    Bridge_AddParticles(fluid, start, 12, velocity, 12, nullptr, 4, 1);
    bool inFlight = false;
    const int frames = getenv("FRAMES") ? atoi(getenv("FRAMES")) : 60;
    for (int frame = 0; frame < frames; ++frame) {
        if (getenv("SLOW")) Sleep(atoi(getenv("SLOW")));
        if (inFlight) Bridge_Fetch(scene);
        if (frame == 0) Bridge_SetActorPose(mover, nearPose);
        else Bridge_MoveActor(mover, nearPose);
        Bridge_SyncFluid(fluid, &f, nullptr, 0);
        Bridge_Simulate(scene, 1.f / 60.f);
        inFlight = true;
    }
    Bridge_Fetch(scene);
    Bridge_DebugFluid(fluid);
    std::printf("particle x=%.2f (%s)\n", position[0], position[0] < 4.6f ? "blocked" : "passed through");
    return position[0] < 4.6f ? 0 : 1;
}
