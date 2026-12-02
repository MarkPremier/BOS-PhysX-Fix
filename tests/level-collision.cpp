// Checks that static level geometry created through the game's 2.4.1 path
// (NxCookTriangleMesh in KT_Game.dll, createTriangleMesh, createActor) reaches the
// CPU fluid scene. The scene has no ground plane, like the game's.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "../Legacy241.h"
#include <NxStream.h>
#include <cstdio>
#include <cstring>
#include <vector>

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

class MemoryStream : public NxStream {
public:
    NxU8 readByte() const override { NxU8 v; readBuffer(&v, 1); return v; }
    NxU16 readWord() const override { NxU16 v; readBuffer(&v, 2); return v; }
    NxU32 readDword() const override { NxU32 v; readBuffer(&v, 4); return v; }
    NxF32 readFloat() const override { NxF32 v; readBuffer(&v, 4); return v; }
    NxF64 readDouble() const override { NxF64 v; readBuffer(&v, 8); return v; }
    void readBuffer(void* buffer, NxU32 size) const override {
        std::memset(buffer, 0, size);
        if (at + size <= data.size()) std::memcpy(buffer, data.data() + at, size);
        at += size;
    }
    NxStream& storeByte(NxU8 b) override { return storeBuffer(&b, 1); }
    NxStream& storeWord(NxU16 w) override { return storeBuffer(&w, 2); }
    NxStream& storeDword(NxU32 d) override { return storeBuffer(&d, 4); }
    NxStream& storeFloat(NxF32 f) override { return storeBuffer(&f, 4); }
    NxStream& storeDouble(NxF64 f) override { return storeBuffer(&f, 8); }
    NxStream& storeBuffer(const void* buffer, NxU32 size) override {
        auto bytes = static_cast<const NxU8*>(buffer);
        data.insert(data.end(), bytes, bytes + size);
        return *this;
    }
    std::vector<NxU8> data;
    mutable size_t at = 0;
};

// Same virtual layout as the game's 2.4.1 NxTriangleMeshShapeDesc:
// [0] destructor, [1] setToDefault, [2] isValid. Fields follow the vtable.
class MeshShapeDesc {
public:
    MeshShapeDesc(void* mesh) { setToDefault(); Put(this, 0x68, mesh); }
    virtual ~MeshShapeDesc() {}
    virtual void setToDefault() {
        std::memset(fields, 0, sizeof(fields));
        Put(this, 0x04, 6u); // NX_SHAPE_MESH
        Put(this, 0x08, 1.f);
        Put(this, 0x18, 1.f);
        Put(this, 0x28, 1.f);
        Put(this, 0x38, 8u); // NX_SF_VISUALIZATION
        Put(this, 0x44, 1.f);
        Put(this, 0x48, -1.f);
        Put(this, 0x4C, -1.f);
    }
    virtual bool isValid() const { return true; }
    unsigned char fields[0x70 - sizeof(void*)];
};

int wmain(int argc, wchar_t** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc != 3) return 1;
    HMODULE game = LoadLibraryW(argv[1]);
    if (!game) return 2;
    using Init = bool (__cdecl*)();
    using Cook = bool (__cdecl*)(const void*, void*);
    auto init = reinterpret_cast<Init>(GetProcAddress(game, "TestInitCooking"));
    auto cook = reinterpret_cast<Cook>(GetProcAddress(game, "TestCookTriangleMesh"));
    HMODULE loader = LoadLibraryW(argv[2]);
    if (!init || !cook || !loader) return 3;
    using Create = void* (__cdecl*)(unsigned, void*, void*, const void*);
    using Release = void (__cdecl*)();
    auto create = reinterpret_cast<Create>(GetProcAddress(loader, "NxCreatePhysicsSDK"));
    auto release = reinterpret_cast<Release>(GetProcAddress(loader, "NxReleasePhysicsSDK"));
    if (!create || !release) return 4;

    unsigned sdkDesc[]{0x10000, 256, 2048, 0};
    Output output;
    for (unsigned run = 1; run <= 2; ++run) {
        void* sdk = create(0x02040100, nullptr, &output, sdkDesc);
        if (!sdk) return 5;
        unsigned sceneDesc[0x58 / 4]{};
        Put(sceneDesc, 0x18, 1.f / 60.f);
        Put(sceneDesc, 0x1C, 8u);
        void* scene = Call<4, void*>(sdk, sceneDesc);
        if (!scene) return 6;
        if (!init()) return 7;

        // A 40 x 40 floor at y = 0, built like the game's level geometry.
        const NxVec3 origin = run == 1 ? NxVec3(0, 0, 0) : NxVec3(4800, 180, 1000);
        const NxVec3 points[]{origin + NxVec3(-20, 0, -20), origin + NxVec3(-20, 0, 20),
                              origin + NxVec3(20, 0, 20), origin + NxVec3(20, 0, -20)};
        const NxU32 forward[]{0, 1, 2, 0, 2, 3};
        const NxU32 reversed[]{0, 2, 1, 0, 3, 2};
        const NxU32* triangles = run == 1 ? forward : reversed;
        unsigned meshDesc[0x34 / 4]{};
        Put(meshDesc, 0x00, 4u);
        Put(meshDesc, 0x04, 2u);
        Put(meshDesc, 0x08, 12u);
        Put(meshDesc, 0x0C, 12u);
        Put(meshDesc, 0x10, points);
        Put(meshDesc, 0x14, triangles);
        Put(meshDesc, 0x18, run == 1 ? 0u : static_cast<unsigned>(NX_MF_FLIPNORMALS));
        Put(meshDesc, 0x1C, 4u);
        Put(meshDesc, 0x24, 0xFFu);
        Put(meshDesc, 0x30, 0.001f);
        MemoryStream cooked;
        if (!cook(meshDesc, &cooked)) return 8;
        void* mesh = Call<8, void*>(sdk, static_cast<NxStream*>(&cooked));
        if (!mesh) return 9;

        MeshShapeDesc shape(mesh);
        MeshShapeDesc* shapes[]{&shape};
        unsigned char actorDesc[0x58]{};
        Put(actorDesc, 0x00, 1.f);
        Put(actorDesc, 0x10, 1.f);
        Put(actorDesc, 0x20, 1.f);
        Put(actorDesc, 0x48, 1u);
        Put(actorDesc, 0x4C, &shapes[0]);
        Put(actorDesc, 0x50, &shapes[1]);
        Put(actorDesc, 0x54, &shapes[1]);
        void* floor = Call<5, void*>(scene, actorDesc);
        if (!floor) return 10;
        if (run == 1) {
            auto core = reinterpret_cast<uintptr_t>(GetModuleHandleW(L"PhysXCore.dll"));
            std::printf("actor vtable rva=%X\n", static_cast<unsigned>(*static_cast<uintptr_t*>(floor) - core));
        }

        // One particle above the floor and one beside it.
        NxVec3 initial[2]{origin + NxVec3(0, 2, 0), origin + NxVec3(50, 2, 0)};
        NxVec3 result[2]{};
        NxU32 initialCount = 2, resultCount = 0;
        Legacy241::FluidDesc fluid;
        fluid.maxParticles = 2;
        fluid.simulationMethod = run == 1 ? 2u : 4u;
        if (run == 2) {
            fluid.flags = 3;
            fluid.restParticlesPerMeter = 0.869f;
            fluid.kernelRadius = 1.8f;
            fluid.motionLimit = 2.062f;
            fluid.externalAcceleration.set(0.f, -60.f, 0.f);
        }
        fluid.initial = {2, &initialCount, &initial[0].x, nullptr, nullptr, nullptr, nullptr, sizeof(NxVec3)};
        fluid.output = {2, &resultCount, &result[0].x, nullptr, nullptr, nullptr, nullptr, sizeof(NxVec3)};
        void* instance = Call<70, void*>(scene, &fluid);
        if (!instance) return 11;
        NxVec3 gravity(0.f, -9.81f, 0.f);
        Call<3, void>(scene, &gravity);
        for (unsigned i = 0; i < 120; ++i) {
            Call<82, void>(scene, 1.f / 60.f);
            Call<85, void>(scene);
            if (!Call<84, bool>(scene, 1u, true, static_cast<unsigned*>(nullptr))) return 12;
        }
        std::printf("run %u: %u particles, over floor y=%.3f, beside floor y=%.3f\n",
                    run, resultCount, result[0].y, result[1].y);
        if (resultCount != 2) return 13;
        const bool firstOnFloor = result[0].x < origin.x + 25.f;
        const NxVec3& onFloor = result[firstOnFloor ? 0 : 1];
        const NxVec3& offFloor = result[firstOnFloor ? 1 : 0];
        if (onFloor.y - origin.y < -0.05f || onFloor.y - origin.y > 0.5f) return 14;
        if (offFloor.y - origin.y > -2.f) return 15;
        Call<71, void>(scene, instance);
        Call<5 + 0, void>(sdk, scene);
        release();
    }
    std::puts("level collision test passed");
    return 0;
}
