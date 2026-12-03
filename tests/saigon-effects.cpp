#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <NxPhysics.h>
#include <NxCooking.h>
#include <fluids/NxFluidDesc.h>
#include <NxStream.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>
#include <cstddef>
#include <cstring>

class Buffer : public NxStream {
public:
    NxU8 readByte() const override { return read<NxU8>(); }
    NxU16 readWord() const override { return read<NxU16>(); }
    NxU32 readDword() const override { return read<NxU32>(); }
    NxF32 readFloat() const override { return read<NxF32>(); }
    NxF64 readDouble() const override { return read<NxF64>(); }
    void readBuffer(void* out, NxU32 bytes) const override {
        if (position + bytes > data.size()) std::abort();
        std::memcpy(out, data.data() + position, bytes);
        position += bytes;
    }
    NxStream& storeByte(NxU8 v) override { return store(v); }
    NxStream& storeWord(NxU16 v) override { return store(v); }
    NxStream& storeDword(NxU32 v) override { return store(v); }
    NxStream& storeFloat(NxF32 v) override { return store(v); }
    NxStream& storeDouble(NxF64 v) override { return store(v); }
    NxStream& storeBuffer(const void* in, NxU32 bytes) override {
        const char* first = static_cast<const char*>(in);
        data.insert(data.end(), first, first + bytes);
        return *this;
    }
private:
    template<class T> T read() const { T v; readBuffer(&v, sizeof(v)); return v; }
    template<class T> NxStream& store(T v) { return storeBuffer(&v, sizeof(v)); }
    mutable size_t position = 0;
    std::vector<char> data;
};

class Output : public NxUserOutputStream {
public:
    void reportError(NxErrorCode code, const char* message, const char* file, int line) override {
        std::printf("PhysX %d: %s (%s:%d)\n", static_cast<int>(code), message, file, line);
    }
    NxAssertResponse reportAssertViolation(const char* message, const char*, int) override {
        std::printf("Assert: %s\n", message);
        return NX_AR_CONTINUE;
    }
    void print(const char* message) override { std::puts(message); }
};

int wmain(int argc, wchar_t** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if(argc != 2) return 1;
    constexpr unsigned Version = 0x02060300;
    HMODULE shim = LoadLibraryW(argv[1]);
    if (!shim) return 2;
    auto create = reinterpret_cast<decltype(&NxCreatePhysicsSDK)>(GetProcAddress(shim, "NxCreatePhysicsSDK"));
    using GetCooking = NxCookingInterface* (__cdecl*)(unsigned);
    auto getCooking = reinterpret_cast<GetCooking>(GetProcAddress(shim, "NxGetCookingLib"));
    if (!create || !getCooking || !getCooking(0x02060200)) return 3;
    auto* cooking = getCooking(Version);
    Output output;
    if (!cooking || !cooking->NxInitCooking(nullptr, &output)) return 4;

    NxVec3 vertices[]{{0, 5, 0}, {1, 5, 0}, {0, 5, 1}, {1, 5, 1}};
    NxU32 triangles[][3]{{0, 1, 2}, {1, 3, 2}};
    Buffer mesh;
    NxClothMeshDesc cookingDesc;
    cookingDesc.numVertices = 4;
    cookingDesc.numTriangles = 2;
    cookingDesc.pointStrideBytes = sizeof(NxVec3);
    cookingDesc.triangleStrideBytes = sizeof(triangles[0]);
    cookingDesc.points = vertices;
    cookingDesc.triangles = triangles;
    if (!cooking->NxCookClothMesh(cookingDesc, mesh)) return 5;
    const NxVec3 floorVertices[]{{-128, 0, -128}, {-128, 0, 128}, {128, 0, -128}, {128, 0, 128}};
    NxTriangleMeshDesc floorDesc;
    floorDesc.numVertices = 4;
    floorDesc.numTriangles = 2;
    floorDesc.pointStrideBytes = sizeof(NxVec3);
    floorDesc.triangleStrideBytes = sizeof(triangles[0]);
    floorDesc.points = floorVertices;
    floorDesc.triangles = triangles;
    Buffer floor;
    if (!cooking->NxCookTriangleMesh(floorDesc, floor)) return 17;
    cooking->NxCloseCooking();

    NxPhysicsSDKDesc sdkDesc;
    NxSDKCreateError error;
    auto* sdk = create(Version, nullptr, &output, sdkDesc, &error);
    if (!sdk) return 6;
    auto* clothMesh = sdk->createClothMesh(mesh);
    if (!clothMesh) return 7;
    NxSceneDesc sceneDesc;
    sceneDesc.gravity.set(0, -9.81f, 0);
    sceneDesc.simType = NX_SIMULATION_HW;
    auto* scene = sdk->createScene(sceneDesc);
    if (!scene) return 8;

    std::printf("ABI: sceneDesc %zX, clothDesc %zX, flag offset %zX\n",
                sizeof(NxSceneDesc), sizeof(NxClothDesc), offsetof(NxClothDesc, flags));
    std::printf("ABI: fluidDesc %zX, flag offset %zX\n", sizeof(NxFluidDesc), offsetof(NxFluidDescBase, flags));
    constexpr NxU32 ParticleCount = 27;
    NxVec3 initial[ParticleCount];
    NxVec3 particles[ParticleCount];
    NxU32 initialCount = ParticleCount;
    NxU32 writtenParticles = 0;
    for (NxU32 i = 0; i < ParticleCount; ++i)
        initial[i].set((i % 3) * 0.07f, 5.f + ((i / 3) % 3) * 0.07f, (i / 9) * 0.07f);

    NxFluidDesc fluidDesc;
    fluidDesc.maxParticles = ParticleCount;
    fluidDesc.packetSizeMultiplier = 16;
    fluidDesc.restParticlesPerMeter = 14.332f;
    fluidDesc.restDensity = 938.1398f;
    fluidDesc.kernelRadiusMultiplier = 1.8f;
    fluidDesc.motionLimitMultiplier = 2.062f;
    fluidDesc.stiffness = 58.312f;
    fluidDesc.viscosity = 90.55f;
    fluidDesc.damping = 0.35f;
    fluidDesc.simulationMethod = NX_F_MIXED_MODE;
    fluidDesc.externalAcceleration.set(0.f, -10.f, 0.f);
    fluidDesc.flags |= NX_FF_HARDWARE;

    fluidDesc.initialParticleData.maxParticles = ParticleCount;
    fluidDesc.initialParticleData.numParticlesPtr = &initialCount;
    fluidDesc.initialParticleData.bufferPos = &initial[0].x;
    fluidDesc.initialParticleData.bufferPosByteStride = sizeof(NxVec3);
    fluidDesc.particlesWriteData.maxParticles = ParticleCount;
    fluidDesc.particlesWriteData.numParticlesPtr = &writtenParticles;
    fluidDesc.particlesWriteData.bufferPos = &particles[0].x;
    fluidDesc.particlesWriteData.bufferPosByteStride = sizeof(NxVec3);
    auto* fluid = scene->createFluid(fluidDesc);
    if (!fluid || fluid->getFlag(NX_FF_HARDWARE)) return 12;

    NxClothDesc clothDesc;
    clothDesc.clothMesh = clothMesh;
    clothDesc.flags |= NX_CLF_HARDWARE;
    NxVec3 positions[4]{};
    NxU32 count = 0;
    clothDesc.meshData.verticesPosBegin = positions;
    clothDesc.meshData.verticesPosByteStride = sizeof(NxVec3);
    clothDesc.meshData.maxVertices = 4;
    clothDesc.meshData.numVerticesPtr = &count;
    auto* cloth = scene->createCloth(clothDesc);
    if (!cloth) return 9;
    for (unsigned i = 0; i < 30; ++i) {
        scene->simulate(1.f / 60.f);
        scene->flushStream();
        if (!scene->fetchResults(NX_RIGID_BODY_FINISHED, true)) return 10;
    }
    std::printf("cloth vertices=%u, first y=%.3f after 30 steps\n", count, positions[0].y);
    if (count != 4 || !(positions[0].y < 4.8f)) return 11;
    std::printf("fluid particles=%u, first y=%.3f after 30 steps\n", writtenParticles, particles[0].y);
    if (writtenParticles != ParticleCount || !(particles[0].y < 4.8f)) return 13;
    scene->releaseFluid(*fluid);
    auto* floorMesh = sdk->createTriangleMesh(floor);
    if (!floorMesh) return 18;
    NxTriangleMeshShapeDesc floorShape;
    floorShape.meshData = floorMesh;
    NxActorDesc floorActor;
    floorActor.shapes.pushBack(&floorShape);
    auto* ground = scene->createActor(floorActor);
    if (!ground) return 19;

    constexpr NxU32 EmitterCapacity = 256;
    NxU32 emittedCount = 0;
    NxVec3 emitted[EmitterCapacity];
    NxReal densities[EmitterCapacity]{};
    NxFluidDesc emitterFluidDesc;
    emitterFluidDesc.maxParticles = EmitterCapacity;
    emitterFluidDesc.particlesWriteData.maxParticles = EmitterCapacity;
    emitterFluidDesc.particlesWriteData.numParticlesPtr = &emittedCount;
    emitterFluidDesc.particlesWriteData.bufferPos = &emitted[0].x;
    emitterFluidDesc.particlesWriteData.bufferPosByteStride = sizeof(NxVec3);
    emitterFluidDesc.simulationMethod = NX_F_NO_PARTICLE_INTERACTION;
    emitterFluidDesc.particlesWriteData.bufferDensity = densities;
    emitterFluidDesc.particlesWriteData.bufferDensityByteStride = sizeof(NxReal);
    NxFluidEmitterDesc emitter;
    emitter.relPose.t.set(0, 0.5f, 0);
    emitter.dimensionX = emitter.dimensionY = 0.1f;
    emitter.fluidVelocityMagnitude = 0.2f;
    emitter.type = NX_FE_CONSTANT_FLOW_RATE;
    emitter.maxParticles = EmitterCapacity;
    emitter.rate = 120.f;
    emitter.particleLifetime = 1.f;
    emitterFluidDesc.emitters.pushBack(emitter);
    auto* emittedFluid = scene->createFluid(emitterFluidDesc);
    if (!emittedFluid || emittedFluid->getNbEmitters() != 1) return 14;
    const bool expectGpu = GetEnvironmentVariableW(L"BOS_TEST_CPU", nullptr, 0) == 0;
    if ((emittedFluid->getMaxParticles() == 1) != expectGpu) return 20;
    for (unsigned i = 0; i < (expectGpu ? 240u : 60u); ++i) {
        scene->simulate(expectGpu ? 1.f / 240.f : 1.f / 60.f);
        scene->flushStream();
        if (!scene->fetchResults(NX_RIGID_BODY_FINISHED, true)) return 15;
    }
    std::printf("fluid with an authored emitter wrote %u particles\n", emittedCount);
    if (!emittedCount || emittedCount > EmitterCapacity) return 16;
    NxReal lowest = emitted[0].y;
    for (NxU32 i = 0; i < emittedCount; ++i) {
        if (emitted[i].y < lowest) lowest = emitted[i].y;
        if (expectGpu && !(densities[i] > 0)) return 21;
    }
    std::printf("cooked-floor collision: lowest particle y=%.3f on %s\n", lowest, expectGpu ? "GPU" : "CPU");
    if (!(lowest > -0.05f && lowest < 0.15f)) return 22;
    scene->releaseFluid(*emittedFluid);

    // Mixed mode on the GPU writes density only on SPH steps. The renderer sizes
    // sprites by density, so the median must not jump between consecutive steps
    // (the old rest-density fill made it alternate, and the flames pulsed).
    if (expectGpu) {
        NxU32 mixedCount = 0;
        NxVec3 mixedPos[EmitterCapacity];
        NxReal mixedDensity[EmitterCapacity]{};
        NxFluidDesc mixedDesc = emitterFluidDesc;
        mixedDesc.simulationMethod = NX_F_MIXED_MODE;
        mixedDesc.restDensity = 938.1398f;
        mixedDesc.particlesWriteData.numParticlesPtr = &mixedCount;
        mixedDesc.particlesWriteData.bufferPos = &mixedPos[0].x;
        mixedDesc.particlesWriteData.bufferDensity = mixedDensity;
        auto* mixed = scene->createFluid(mixedDesc);
        if (!mixed) return 23;
        float previous = 0;
        unsigned jumps = 0, measured = 0;
        double restShare = 0;
        for (unsigned i = 0; i < 90; ++i) {
            scene->simulate(1.f / 60.f);
            scene->flushStream();
            if (!scene->fetchResults(NX_RIGID_BODY_FINISHED, true)) return 15;
            if (mixedCount < 8) continue;
            std::vector<float> sorted(mixedDensity, mixedDensity + mixedCount);
            std::sort(sorted.begin(), sorted.end());
            const float median = sorted[sorted.size() / 2];
            restShare += std::count(sorted.begin(), sorted.end(), mixedDesc.restDensity) / double(sorted.size());
            if (previous > 0 && std::fabs(median - previous) > 0.3f * previous) ++jumps;
            previous = median;
            ++measured;
        }
        restShare = measured ? restShare / measured : 1;
        std::printf("mixed-mode density: %u of %u steps jumped over 30%%, last median %.1f, %.0f%% left at rest density\n",
                    jumps, measured, previous, 100 * restShare);
        scene->releaseFluid(*mixed);
        // Every particle should carry a real density (the renderer sizes sprites by it).
        if (!measured || jumps > measured / 10 || restShare > 0.1) return 24;
    }
    scene->releaseActor(*ground);
    sdk->releaseTriangleMesh(*floorMesh);
    scene->releaseCloth(*cloth);
    sdk->releaseScene(*scene);
    sdk->releaseClothMesh(*clothMesh);
    sdk->release();
    return 0;
}
