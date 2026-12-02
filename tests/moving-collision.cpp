// Checks that a moving 2.4.1 actor blocks fluid particles in the CPU fluid scene,
// follows the game actor's pose, and disappears when the game releases it.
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

// Same virtual layout as the game's 2.4.1 shape descriptors.
class BoxShapeDesc {
public:
    explicit BoxShapeDesc(const NxVec3& halfExtents) { setToDefault(); Put(this, 0x68, halfExtents); }
    virtual ~BoxShapeDesc() {}
    virtual void setToDefault() {
        std::memset(fields, 0, sizeof(fields));
        Put(this, 0x04, 2u); // NX_SHAPE_BOX
        Put(this, 0x08, 1.f);
        Put(this, 0x18, 1.f);
        Put(this, 0x28, 1.f);
        Put(this, 0x38, 8u);
        Put(this, 0x44, 1.f);  // density
        Put(this, 0x48, -1.f); // mass
        Put(this, 0x4C, -1.f); // skin width
    }
    virtual bool isValid() const { return true; }
    unsigned char fields[0x74 - sizeof(void*)];
};

// 2.2 NxBodyDesc layout; ccd = true inserts 2.6's CCDMotionThreshold after maxAngularVelocity.
void BodyDefaults(unsigned char* body, bool ccd) {
    std::memset(body, 0, 0x100);
    Put(body, 0x00, 1.f);
    Put(body, 0x10, 1.f);
    Put(body, 0x20, 1.f);
    Put(body, 0x58, 0.4f);  // wakeUpCounter
    Put(body, 0x60, 0.05f); // angularDamping
    Put(body, 0x64, -1.f);  // maxAngularVelocity
    const size_t flags = ccd ? 0x6C : 0x68;
    Put(body, flags, 0u);
    Put(body, flags + 4, -1.f);
    Put(body, flags + 8, -1.f);
    Put(body, flags + 12, 4u); // solverIterationCount
}

void Step(void* scene) {
    Call<82, void>(scene, 1.f / 60.f);
    Call<85, void>(scene);
    Call<84, bool>(scene, 1u, true, static_cast<unsigned*>(nullptr));
}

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
    void* sdk = create(0x02040100, nullptr, &output, sdkDesc);
    if (!sdk) return 4;
    unsigned sceneDesc[0x58 / 4]{};
    Put(sceneDesc, 0x18, 1.f / 60.f);
    Put(sceneDesc, 0x1C, 8u);
    void* scene = Call<4, void*>(sdk, sceneDesc);
    if (!scene) return 5;

    // A dynamic box far away from the particle's path, with zero gravity.
    BoxShapeDesc shape(NxVec3(1, 5, 5));
    BoxShapeDesc* shapes[]{&shape};
    unsigned char body[0x100];
    unsigned char actorDesc[0x58]{};
    Put(actorDesc, 0x00, 1.f);
    Put(actorDesc, 0x10, 1.f);
    Put(actorDesc, 0x20, 1.f);
    Put(actorDesc, 0x24, 100.f); // x = 100
    Put(actorDesc, 0x30, body);
    Put(actorDesc, 0x34, 1.f); // density: mass comes from the shapes
    Put(actorDesc, 0x48, 1u);
    Put(actorDesc, 0x4C, &shapes[0]);
    Put(actorDesc, 0x50, &shapes[1]);
    Put(actorDesc, 0x54, &shapes[1]);
    void* box = nullptr;
    // The 2.4.1 core validates body +0x68 as a non-negative float (CCDMotionThreshold).
    for (int ccd = 1; ccd >= 0; --ccd) {
        BodyDefaults(body, ccd);
        box = Call<5, void*>(scene, actorDesc);
        if (box) {
            std::printf("2.4.1 body desc layout: %s\n", ccd ? "2.6 (with CCD threshold)" : "2.2");
            break;
        }
    }
    if (!box) return 6;

    // One ballistic particle travelling along +x at 20 units/s.
    NxVec3 start(0, 0, 0), velocity(17.3f, 0, 0), result;
    NxU32 one = 1, count = 0;
    Legacy241::FluidDesc fluid;
    fluid.maxParticles = 1;
    fluid.restParticlesPerMeter = 1; // motion limit 3.6 units per step, far above 20 units/s
    fluid.simulationMethod = 2;
    fluid.flags = 3; // visualization | disable gravity
    fluid.initial = {1, &one, &start.x, &velocity.x, nullptr, nullptr, nullptr, sizeof(NxVec3), sizeof(NxVec3)};
    fluid.output = {1, &count, &result.x, nullptr, nullptr, nullptr, nullptr, sizeof(NxVec3)};
    void* instance = Call<70, void*>(scene, &fluid);
    if (!instance) return 7;

    // The game moves the box into the particle's path (x = 5).
    NxMat34 pose;
    pose.id();
    pose.t.set(5, 0, 0);
    for (unsigned i = 0; i < 60; ++i) {
        Call<5, void>(box, &pose);
        Step(scene);
    }
    std::printf("moving box at x=5: particle x=%.2f\n", result.x);
    if (count != 1 || result.x > 4.6f) return 8; // box face at x = 4, plus contact tolerance

    // Once the game releases the box, a new particle must fly straight through.
    Call<6, void>(scene, box);
    Call<71, void>(scene, instance);
    count = 0;
    instance = Call<70, void*>(scene, &fluid);
    if (!instance) return 9;
    for (unsigned i = 0; i < 60; ++i) Step(scene);
    std::printf("after release: particle x=%.2f\n", result.x);
    if (count != 1 || result.x < 15.f) return 10;
    Call<71, void>(scene, instance);
    Call<5, void>(sdk, scene);
    release();
    std::puts("moving collision test passed");
    return 0;
}
