#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "Legacy241.h"
#include "GpuMesh.h"
#include "bridge284.h"
#include <fluids/NxFluid.h>
#include <fluids/NxFluidEmitter.h>
#include <NxCooking.h>
#include <NxStream.h>

#include <algorithm>
#include <cstring>
#include <float.h>
#include <xmmintrin.h>
#include <cmath>
#include <memory>
#include <map>
#include <vector>

namespace Legacy241 {
namespace {
LogFn writeLog;
NxPhysicsSDK* software;

class Output : public NxUserOutputStream {
    void reportError(NxErrorCode code, const char* text, const char*, int) override {
        if (writeLog) writeLog("2.4.1 bridge runtime error %d: %s", code, text);
    }
    NxAssertResponse reportAssertViolation(const char* text, const char*, int) override {
        if (writeLog) writeLog("2.4.1 bridge assertion: %s", text);
        return NX_AR_CONTINUE;
    }
    void print(const char*) override {}
} output;

NxParticleData Translate(const ParticleData& old) {
    NxParticleData data;
    data.maxParticles = old.capacity;
    data.numParticlesPtr = old.count;
    data.bufferPos = old.position;
    data.bufferVel = old.velocity;
    data.bufferLife = old.life;
    data.bufferDensity = old.density;
    data.bufferFlag = old.flags;
    data.bufferPosByteStride = old.positionStride;
    data.bufferVelByteStride = old.velocityStride;
    data.bufferLifeByteStride = old.lifeStride;
    data.bufferDensityByteStride = old.densityStride;
    data.bufferFlagByteStride = old.flagsStride;
    data.name = old.name;
    return data;
}

NxFluidEmitterDesc Translate(const EmitterDesc& old) {
    NxFluidEmitterDesc data;
    data.relPose = old.pose;
    data.type = old.type;
    data.maxParticles = old.maxParticles;
    data.shape = old.shape;
    data.dimensionX = old.width;
    data.dimensionY = old.height;
    data.randomPos = old.randomPosition;
    data.randomAngle = old.randomAngle;
    data.fluidVelocityMagnitude = old.velocity;
    data.rate = old.rate;
    data.particleLifetime = old.lifetime;
    data.flags = old.flags & 0x1D;
    data.userData = old.userData;
    data.name = old.name;
    return data;
}

NxFluidDesc Translate(const FluidDesc& old) {
    NxFluidDesc data;
    data.initialParticleData = Translate(old.initial);
    data.particlesWriteData = Translate(old.output);
    data.maxParticles = old.maxParticles;
    data.restParticlesPerMeter = old.restParticlesPerMeter;
    data.restDensity = old.restDensity;
    data.kernelRadiusMultiplier = old.kernelRadius;
    data.motionLimitMultiplier = old.motionLimit;
    data.collisionDistanceMultiplier = 0.1f * old.kernelRadius;
    data.packetSizeMultiplier = std::max(old.packetSize, 4u);
    data.stiffness = old.stiffness;
    data.viscosity = old.viscosity;
    data.damping = old.damping;
    data.externalAcceleration = old.externalAcceleration;
    data.staticCollisionRestitution = old.staticRestitution;
    data.staticCollisionAdhesion = old.staticAdhesion;
    data.dynamicCollisionRestitution = old.dynamicRestitution;
    data.dynamicCollisionAdhesion = old.dynamicAdhesion;
    data.simulationMethod = old.simulationMethod;
    data.collisionMethod = old.collisionMethod;
    // 2.4.1 fluids are active by default. 2.6.3 requires an explicit enable bit.
    data.flags = (old.flags & 0x7) | NX_FF_ENABLED;
    data.userData = old.userData;
    data.name = old.name;
    return data;
}

class Fluid;

// Vtable order and the userData field match the adapters in the 2.4.1 core.
class Emitter {
public:
    Emitter(Fluid& fluid, NxFluidEmitter& native, const EmitterDesc& desc)
        : userData(desc.userData), owner(fluid), impl(native), state(desc) {}

    virtual ~Emitter() = default;
    virtual Fluid& getFluid() const { return owner; }
    virtual void setGlobalPose(const NxMat34& x) { impl.setGlobalPose(x); }
    virtual void setGlobalPosition(const NxVec3& x) { impl.setGlobalPosition(x); }
    virtual void setGlobalOrientation(const NxMat33& x) { impl.setGlobalOrientation(x); }
    virtual NxMat34 getGlobalPose() const { return impl.getGlobalPoseVal(); }
    virtual NxVec3 getGlobalPosition() const { return impl.getGlobalPositionVal(); }
    virtual NxMat33 getGlobalOrientation() const { return impl.getGlobalOrientationVal(); }
    virtual void setLocalPose(const NxMat34& x) { impl.setLocalPose(x); }
    virtual void setLocalPosition(const NxVec3& x) { impl.setLocalPosition(x); }
    virtual void setLocalOrientation(const NxMat33& x) { impl.setLocalOrientation(x); }
    virtual NxMat34 getLocalPose() const { return impl.getLocalPoseVal(); }
    virtual NxVec3 getLocalPosition() const { return impl.getLocalPositionVal(); }
    virtual NxMat33 getLocalOrientation() const { return impl.getLocalOrientationVal(); }
    virtual void setFrameActor(void* actor) {
        state.frameActor = actor;
        if (actor && writeLog) writeLog("2.4.1 bridge: emitter actor attachment is unavailable");
    }
    virtual void* getFrameActor() const { return state.frameActor; }
    virtual float getWidth() const { return impl.getDimensionX(); }
    virtual float getHeight() const { return impl.getDimensionY(); }
    virtual void setRandomPosition(NxVec3 x) { impl.setRandomPos(x); }
    virtual NxVec3 getRandomPosition() const { return impl.getRandomPos(); }
    virtual void setRandomAngle(float x) { impl.setRandomAngle(x); }
    virtual float getRandomAngle() const { return impl.getRandomAngle(); }
    virtual void setVelocity(float x) { impl.setFluidVelocityMagnitude(x); }
    virtual float getVelocity() const { return impl.getFluidVelocityMagnitude(); }
    virtual void setRate(float x) { impl.setRate(x); }
    virtual float getRate() const { return impl.getRate(); }
    virtual void setLifetime(float x) { impl.setParticleLifetime(x); }
    virtual float getLifetime() const { return impl.getParticleLifetime(); }
    virtual void setFlag(NxFluidEmitterFlag flag, bool enabled) {
        if (flag & 0x1D) impl.setFlag(flag, enabled);
    }
    virtual NX_BOOL getFlag(NxFluidEmitterFlag flag) const { return (flag & 0x1D) && impl.getFlag(flag); }
    virtual NX_BOOL getShape(NxEmitterShape shape) const { return impl.getShape(shape); }
    virtual NX_BOOL getType(NxEmitterType type) const { return impl.getType(type); }
    virtual bool load(const EmitterDesc& desc) {
        if (desc.frameActor || !impl.loadFromDesc(Translate(desc))) return false;
        state = desc;
        return true;
    }
    virtual bool save(EmitterDesc& dest) const {
        NxFluidEmitterDesc desc;
        if (!impl.saveToDesc(desc)) return false;
        dest = {desc.relPose, state.frameActor, desc.type, desc.maxParticles, desc.shape,
                desc.dimensionX, desc.dimensionY, desc.randomPos, desc.randomAngle,
                desc.fluidVelocityMagnitude, desc.rate, desc.particleLifetime, desc.flags, userData, impl.getName()};
        return true;
    }
    virtual void setName(const char* name) { impl.setName(name); }
    virtual const char* getName() const { return impl.getName(); }

    void* userData;
    Fluid& owner;
    NxFluidEmitter& impl;
    EmitterDesc state;
};

class Fluid {
public:
    Fluid(NxFluid& native, const FluidDesc& desc) : userData(desc.userData), impl(native), writeData(desc.output) {}

    virtual ~Fluid() { for (Emitter* emitter : emitters) delete emitter; }
    virtual Emitter* createEmitter(const EmitterDesc& desc) {
        if (desc.frameActor && writeLog) writeLog("2.4.1 bridge: emitter uses a legacy frame actor");
        auto* native = impl.createEmitter(Translate(desc));
        if (!native) return nullptr;
        auto emitter = std::make_unique<Emitter>(*this, *native, desc);
        emitters.push_back(emitter.get());
        return emitter.release();
    }
    virtual void releaseEmitter(Emitter& emitter) {
        auto found = std::find(emitters.begin(), emitters.end(), &emitter);
        if (found == emitters.end()) return;
        impl.releaseEmitter(emitter.impl);
        emitters.erase(found);
        delete &emitter;
    }
    virtual unsigned getEmitterCount() const { return static_cast<unsigned>(emitters.size()); }
    virtual Emitter** getEmitters() { return emitters.data(); }
    virtual void addParticles(const ParticleData& data) { impl.addParticles(Translate(data)); }
    virtual void setWriteData(const ParticleData& data) {
        impl.setParticlesWriteData(Translate(data));
        writeData = data;
    }
    virtual ParticleData getWriteData() const { return writeData; }
    virtual float getStiffness() const { return impl.getStiffness(); }
    virtual void setStiffness(float x) { impl.setStiffness(x); }
    virtual float getViscosity() const { return impl.getViscosity(); }
    virtual void setViscosity(float x) { impl.setViscosity(x); }
    virtual float getDamping() const { return impl.getDamping(); }
    virtual void setDamping(float x) { impl.setDamping(x); }
    virtual NxVec3 getAcceleration() const { return impl.getExternalAcceleration(); }
    virtual void setAcceleration(const NxVec3& x) { impl.setExternalAcceleration(x); }
    virtual float getStaticRestitution() const { return impl.getStaticCollisionRestitution(); }
    virtual void setStaticRestitution(float x) { impl.setStaticCollisionRestitution(x); }
    virtual float getStaticAdhesion() const { return impl.getStaticCollisionAdhesion(); }
    virtual void setStaticAdhesion(float x) { impl.setStaticCollisionAdhesion(x); }
    virtual float getDynamicRestitution() const { return impl.getDynamicCollisionRestitution(); }
    virtual void setDynamicRestitution(float x) { impl.setDynamicCollisionRestitution(x); }
    virtual float getDynamicAdhesion() const { return impl.getDynamicCollisionAdhesion(); }
    virtual void setDynamicAdhesion(float x) { impl.setDynamicCollisionAdhesion(x); }
    virtual void setFlag(NxFluidFlag flag, bool active) { if (flag & 0xF) impl.setFlag(flag, active); }
    virtual NX_BOOL getFlag(NxFluidFlag flag) const { return (flag & 0xF) && impl.getFlag(flag); }
    virtual unsigned getMaxParticles() const { return impl.getMaxParticles(); }
    virtual float getKernelRadius() const { return impl.getKernelRadiusMultiplier(); }
    virtual float getMotionLimit() const { return impl.getMotionLimitMultiplier(); }
    virtual unsigned getPacketSize() const { return impl.getPacketSizeMultiplier(); }
    virtual float getRestParticlesPerMeter() const { return impl.getRestParticlesPerMeter(); }
    virtual float getRestDensity() const { return impl.getRestDensity(); }
    virtual float getRestParticleDistance() const { return impl.getRestParticleDistance(); }
    virtual float getParticleMass() const { return impl.getParticleMass(); }
    virtual unsigned getSimulationMethod() const { return impl.getSimulationMethod(); }
    virtual unsigned getCollisionMethod() const { return impl.getCollisionMethod(); }
    virtual void getWorldBounds(NxBounds3& bounds) const { impl.getWorldBounds(bounds); }
    virtual bool load(const FluidDesc& desc) {
        if (!impl.loadFromDesc(Translate(desc))) return false;
        setWriteData(desc.output);
        return true;
    }
    virtual bool save(FluidDesc& dest) const {
        NxFluidDesc data;
        if (!impl.saveToDesc(data)) return false;
        dest.maxParticles = data.maxParticles;
        dest.restParticlesPerMeter = data.restParticlesPerMeter;
        dest.restDensity = data.restDensity;
        dest.kernelRadius = data.kernelRadiusMultiplier;
        dest.motionLimit = data.motionLimitMultiplier;
        dest.packetSize = data.packetSizeMultiplier;
        dest.stiffness = data.stiffness;
        dest.viscosity = data.viscosity;
        dest.damping = data.damping;
        dest.externalAcceleration = data.externalAcceleration;
        dest.staticRestitution = data.staticCollisionRestitution;
        dest.staticAdhesion = data.staticCollisionAdhesion;
        dest.dynamicRestitution = data.dynamicCollisionRestitution;
        dest.dynamicAdhesion = data.dynamicCollisionAdhesion;
        dest.simulationMethod = data.simulationMethod;
        dest.collisionMethod = data.collisionMethod;
        dest.output = writeData;
        dest.flags = data.flags & 0x7;
        dest.userData = userData;
        dest.name = impl.getName();
        return true;
    }
    virtual void setName(const char* name) { impl.setName(name); }
    virtual const char* getName() const { return impl.getName(); }

    void* userData;
    NxFluid& impl;
    ParticleData writeData;
    std::vector<Emitter*> emitters;
};

// ---- GPU backend: PhysX 2.8.4 through bridge284 ----------------------------
// These adapters expose the same 2.4.1 interfaces as Emitter and Fluid above,
// but keep the game's settings themselves and push changes to the 2.8.4 GPU
// fluid before each fixed step (GpuFluid::Sync).

bool useGpu;

void ToRowMajor(const NxMat34& pose, float out[12]) {
    pose.M.getRowMajor(out);
    out[9] = pose.t.x;
    out[10] = pose.t.y;
    out[11] = pose.t.z;
}

BrEmitter ToBridge(const EmitterDesc& e) {
    BrEmitter b{};
    ToRowMajor(e.pose, b.pose);
    b.type = e.type;
    b.shape = e.shape;
    b.maxParticles = e.maxParticles;
    b.flags = e.flags & 0x1D;
    b.dimX = e.width;
    b.dimY = e.height;
    b.randomPos[0] = e.randomPosition.x;
    b.randomPos[1] = e.randomPosition.y;
    b.randomPos[2] = e.randomPosition.z;
    b.randomAngle = e.randomAngle;
    b.velocity = e.velocity;
    b.rate = e.rate;
    b.lifetime = e.lifetime;
    return b;
}

void SetWriteBuffers(BrFluid& b, const ParticleData& out) {
    b.numParticlesPtr = out.count;
    b.pos = out.position; b.posStride = out.positionStride ? out.positionStride : 12;
    b.vel = out.velocity; b.velStride = out.velocityStride ? out.velocityStride : 12;
    b.life = out.life; b.lifeStride = out.lifeStride ? out.lifeStride : 4;
    b.density = out.density; b.densityStride = out.densityStride ? out.densityStride : 4;
    b.flag = out.flags; b.flagStride = out.flagsStride ? out.flagsStride : 4;
    b.id = nullptr; b.idStride = 4;
}

// 2.8.4 GPU fluids ignore static plane shapes (and, in testing, static boxes),
// but collide with static triangle meshes. A plane (normal . x = d) therefore
// becomes a large mesh facing along the normal. The vertex data has to outlive
// the bridge's per-scene mesh cache, so it is kept for the session.
struct PlaneMesh {
    std::vector<NxVec3> points;
    std::vector<NxU32> triangles;
};
std::vector<std::unique_ptr<PlaneMesh>> planeMeshes;

BrShape PlaneAsMesh(NxVec3 normal, float d) {
    constexpr float HalfSize = 2048;
    normal.normalize();
    NxVec3 tangent = std::fabs(normal.y) < 0.9f ? NxVec3(0, 1, 0).cross(normal) : NxVec3(1, 0, 0).cross(normal);
    tangent.normalize();
    const NxVec3 bitangent = normal.cross(tangent);
    const NxVec3 center = normal * d;
    auto mesh = std::make_unique<PlaneMesh>();
    // A quad around the plane's closest point to the origin, in order 0-1-2-3.
    mesh->points = {center + (-tangent - bitangent) * HalfSize, center + (tangent - bitangent) * HalfSize,
                    center + (tangent + bitangent) * HalfSize, center + (bitangent - tangent) * HalfSize};
    // Wind both triangles so their normals point along the plane normal.
    const bool forward = (mesh->points[1] - mesh->points[0]).cross(mesh->points[2] - mesh->points[0]).dot(normal) > 0;
    mesh->triangles = forward ? std::vector<NxU32>{0, 1, 2, 0, 2, 3} : std::vector<NxU32>{0, 2, 1, 0, 3, 2};
    Tessellate(mesh->points, mesh->triangles, GpuMaxEdge);
    BrShape shape{};
    shape.type = BR_TRIMESH;
    float identity[12]{1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};
    memcpy(shape.pose, identity, sizeof(identity));
    shape.meshKey = mesh.get();
    shape.verts = &mesh->points[0].x;
    shape.nv = static_cast<unsigned>(mesh->points.size());
    shape.tris = mesh->triangles.data();
    shape.nt = static_cast<unsigned>(mesh->triangles.size() / 3);
    planeMeshes.push_back(std::move(mesh));
    return shape;
}

BrFluid ToBridge(const FluidDesc& d, const ParticleData& out) {
    BrFluid b{};
    b.maxParticles = d.maxParticles;
    b.packetSizeMultiplier = std::max(d.packetSize, 4u);
    b.simulationMethod = d.simulationMethod;
    b.collisionMethod = d.collisionMethod;
    // 2.4.1 fluids are active by default; the enable bit is NX_FF_ENABLED in 2.6+.
    b.flags = (d.flags & 0x7) | NX_FF_ENABLED;
    b.restParticlesPerMeter = d.restParticlesPerMeter;
    b.restDensity = d.restDensity;
    b.kernelRadiusMultiplier = d.kernelRadius;
    b.motionLimitMultiplier = d.motionLimit;
    b.collisionDistanceMultiplier = 0.1f * d.kernelRadius;
    b.stiffness = d.stiffness;
    b.viscosity = d.viscosity;
    b.damping = d.damping;
    b.externalAcceleration[0] = d.externalAcceleration.x;
    b.externalAcceleration[1] = d.externalAcceleration.y;
    b.externalAcceleration[2] = d.externalAcceleration.z;
    b.staticRestitution = d.staticRestitution;
    b.staticAdhesion = d.staticAdhesion;
    b.dynamicRestitution = d.dynamicRestitution;
    b.dynamicAdhesion = d.dynamicAdhesion;
    b.collisionResponse = 0.2f;
    SetWriteBuffers(b, out);
    return b;
}

class GpuFluid;

// Collects a GPU step still in flight, with the density fix, before a bridge call
// that would otherwise wait for it without one (defined after Scene).
void SettleGpu();

// Vtable order matches Emitter (and the 2.4.1 core's emitter adapter).
class GpuEmitter {
public:
    GpuEmitter(GpuFluid& fluid, const EmitterDesc& desc) : userData(desc.userData), owner(fluid), state(desc) {}

    virtual ~GpuEmitter() = default;
    virtual GpuFluid& getFluid() const { return owner; }
    virtual void setGlobalPose(const NxMat34& x) { state.pose = x; }
    virtual void setGlobalPosition(const NxVec3& x) { state.pose.t = x; }
    virtual void setGlobalOrientation(const NxMat33& x) { state.pose.M = x; }
    virtual NxMat34 getGlobalPose() const { return state.pose; }
    virtual NxVec3 getGlobalPosition() const { return state.pose.t; }
    virtual NxMat33 getGlobalOrientation() const { return state.pose.M; }
    virtual void setLocalPose(const NxMat34& x) { state.pose = x; }
    virtual void setLocalPosition(const NxVec3& x) { state.pose.t = x; }
    virtual void setLocalOrientation(const NxMat33& x) { state.pose.M = x; }
    virtual NxMat34 getLocalPose() const { return state.pose; }
    virtual NxVec3 getLocalPosition() const { return state.pose.t; }
    virtual NxMat33 getLocalOrientation() const { return state.pose.M; }
    virtual void setFrameActor(void* actor) {
        state.frameActor = actor;
        if (actor && writeLog) writeLog("2.4.1 bridge: emitter actor attachment is unavailable");
    }
    virtual void* getFrameActor() const { return state.frameActor; }
    virtual float getWidth() const { return state.width; }
    virtual float getHeight() const { return state.height; }
    virtual void setRandomPosition(NxVec3 x) { state.randomPosition = x; }
    virtual NxVec3 getRandomPosition() const { return state.randomPosition; }
    virtual void setRandomAngle(float x) { state.randomAngle = x; }
    virtual float getRandomAngle() const { return state.randomAngle; }
    virtual void setVelocity(float x) { state.velocity = x; }
    virtual float getVelocity() const { return state.velocity; }
    virtual void setRate(float x) { state.rate = x; }
    virtual float getRate() const { return state.rate; }
    virtual void setLifetime(float x) { state.lifetime = x; }
    virtual float getLifetime() const { return state.lifetime; }
    virtual void setFlag(NxFluidEmitterFlag flag, bool enabled) {
        if (!(flag & 0x1D)) return;
        if (enabled) state.flags |= flag;
        else state.flags &= ~static_cast<NxU32>(flag);
    }
    virtual NX_BOOL getFlag(NxFluidEmitterFlag flag) const { return (flag & 0x1D) && (state.flags & flag); }
    virtual NX_BOOL getShape(NxEmitterShape shape) const { return (state.shape & shape) != 0; }
    virtual NX_BOOL getType(NxEmitterType type) const { return (state.type & type) != 0; }
    virtual bool load(const EmitterDesc& desc) {
        if (desc.frameActor) return false;
        // Shape, type and capacity are fixed once the 2.8.4 emitter exists.
        const NxU32 shape = state.shape, type = state.type, max = state.maxParticles;
        state = desc;
        state.shape = shape; state.type = type; state.maxParticles = max;
        return true;
    }
    virtual bool save(EmitterDesc& dest) const { dest = state; dest.userData = userData; return true; }
    virtual void setName(const char* name) { state.name = name; }
    virtual const char* getName() const { return state.name; }

    void* userData;
    GpuFluid& owner;
    EmitterDesc state;
};

// Vtable order matches Fluid.
class GpuFluid {
public:
    GpuFluid(void* handle, const FluidDesc& desc) : userData(desc.userData), handle(handle), params(desc), writeData(desc.output) {}

    virtual ~GpuFluid() { for (GpuEmitter* emitter : emitters) delete emitter; }
    virtual GpuEmitter* createEmitter(const EmitterDesc& desc) {
        if (desc.frameActor && writeLog) writeLog("2.4.1 bridge: emitter uses a legacy frame actor");
        const BrEmitter bridged = ToBridge(desc);
        SettleGpu();
        if (!Bridge_AddEmitter(handle, &bridged)) return nullptr;
        emitters.push_back(new GpuEmitter(*this, desc));
        return emitters.back();
    }
    virtual void releaseEmitter(GpuEmitter& emitter) {
        auto found = std::find(emitters.begin(), emitters.end(), &emitter);
        if (found == emitters.end()) return;
        SettleGpu();
        Bridge_RemoveEmitter(handle, static_cast<unsigned>(found - emitters.begin()));
        emitters.erase(found);
        delete &emitter;
    }
    virtual unsigned getEmitterCount() const { return static_cast<unsigned>(emitters.size()); }
    virtual GpuEmitter** getEmitters() { return emitters.data(); }
    virtual void addParticles(const ParticleData& data) {
        if (!data.count || !data.position) return;
        SettleGpu();
        Bridge_AddParticles(handle, data.position, data.positionStride, data.velocity, data.velocityStride,
                            data.life, data.lifeStride, std::min(*data.count, data.capacity ? data.capacity : *data.count));
    }
    virtual void setWriteData(const ParticleData& data) {
        SettleGpu();
        writeData = data;
        BrFluid bridged = Bridged();
        Bridge_SetWriteData(handle, &bridged);
    }
    virtual ParticleData getWriteData() const { return writeData; }
    virtual float getStiffness() const { return params.stiffness; }
    virtual void setStiffness(float x) { params.stiffness = x; }
    virtual float getViscosity() const { return params.viscosity; }
    virtual void setViscosity(float x) { params.viscosity = x; }
    virtual float getDamping() const { return params.damping; }
    virtual void setDamping(float x) { params.damping = x; }
    virtual NxVec3 getAcceleration() const { return params.externalAcceleration; }
    virtual void setAcceleration(const NxVec3& x) { params.externalAcceleration = x; }
    virtual float getStaticRestitution() const { return params.staticRestitution; }
    virtual void setStaticRestitution(float x) { params.staticRestitution = x; }
    virtual float getStaticAdhesion() const { return params.staticAdhesion; }
    virtual void setStaticAdhesion(float x) { params.staticAdhesion = x; }
    virtual float getDynamicRestitution() const { return params.dynamicRestitution; }
    virtual void setDynamicRestitution(float x) { params.dynamicRestitution = x; }
    virtual float getDynamicAdhesion() const { return params.dynamicAdhesion; }
    virtual void setDynamicAdhesion(float x) { params.dynamicAdhesion = x; }
    virtual void setFlag(NxFluidFlag flag, bool active) {
        if (!(flag & 0xF)) return;
        if (active) params.flags |= flag;
        else params.flags &= ~static_cast<NxU32>(flag);
    }
    virtual NX_BOOL getFlag(NxFluidFlag flag) const { return (flag & 0xF) && (params.flags & flag); }
    virtual unsigned getMaxParticles() const { return params.maxParticles; }
    virtual float getKernelRadius() const { return params.kernelRadius; }
    virtual float getMotionLimit() const { return params.motionLimit; }
    virtual unsigned getPacketSize() const { return params.packetSize; }
    virtual float getRestParticlesPerMeter() const { return params.restParticlesPerMeter; }
    virtual float getRestDensity() const { return params.restDensity; }
    virtual float getRestParticleDistance() const { return 1.f / params.restParticlesPerMeter; }
    virtual float getParticleMass() const {
        const float spacing = 1.f / params.restParticlesPerMeter;
        return params.restDensity * spacing * spacing * spacing;
    }
    virtual unsigned getSimulationMethod() const { return params.simulationMethod; }
    virtual unsigned getCollisionMethod() const { return params.collisionMethod; }
    virtual void getWorldBounds(NxBounds3& bounds) const {
        float box[6];
        if (!Bridge_FluidBounds(handle, box)) {
            bounds.setEmpty();
            return;
        }
        bounds.min.set(box[0], box[1], box[2]);
        bounds.max.set(box[3], box[4], box[5]);
    }
    virtual bool load(const FluidDesc& desc) {
        // Capacity and the simulation method are fixed once the 2.8.4 fluid exists.
        const NxU32 maxParticles = params.maxParticles, method = params.simulationMethod;
        params = desc;
        params.maxParticles = maxParticles;
        params.simulationMethod = method;
        setWriteData(desc.output);
        return true;
    }
    virtual bool save(FluidDesc& dest) const {
        dest = params;
        dest.emitterBegin = dest.emitterEnd = dest.emitterCapacity = nullptr;
        dest.output = writeData;
        dest.userData = userData;
        return true;
    }
    virtual void setName(const char* name) { params.name = name; }
    virtual const char* getName() const { return params.name; }

    // The game's settings and write buffers, plus our own particle ID buffer.
    BrFluid Bridged() {
        BrFluid bridged = ToBridge(params, writeData);
        if (ids.size() < params.maxParticles) ids.resize(params.maxParticles);
        bridged.id = ids.data();
        bridged.idStride = sizeof(NxU32);
        return bridged;
    }

    // Pushes the game's current settings and emitter states to the GPU fluid.
    void Sync() {
        BrFluid bridged = Bridged();
        std::vector<BrEmitter> states;
        states.reserve(emitters.size());
        for (GpuEmitter* emitter : emitters) states.push_back(ToBridge(emitter->state));
        Bridge_SyncFluid(handle, &bridged, states.data(), static_cast<unsigned>(states.size()));
    }

    // In mixed mode 2.8.4 writes density 0 for every particle on the steps without
    // SPH. The game's renderer uses density, so each particle keeps its last real
    // value (by particle ID); particles with none yet get the fluid's mean.
    void FixDensity() {
        if (!writeData.density || !writeData.count) return;
        const NxU32 count = std::min(*writeData.count, static_cast<NxU32>(ids.size()));
        const NxU32 stride = writeData.densityStride ? writeData.densityStride : sizeof(float);
        auto at = [&](NxU32 i) -> float& {
            return *reinterpret_cast<float*>(reinterpret_cast<char*>(writeData.density) + i * stride);
        };
        if (lastDensity.size() < ids.size()) lastDensity.assign(ids.size(), 0.f);
        double sum = 0;
        NxU32 known = 0;
        for (NxU32 i = 0; i < count; ++i) {
            const float value = at(i);
            if (!(value > 0)) continue;
            if (ids[i] < lastDensity.size()) lastDensity[ids[i]] = value;
            sum += value;
            ++known;
        }
        if (known == count) return;
        if (known) meanDensity = static_cast<float>(sum / known);
        const float fallback = meanDensity > 0 ? meanDensity : params.restDensity;
        for (NxU32 i = 0; i < count; ++i) {
            if (at(i) > 0) continue;
            const float last = ids[i] < lastDensity.size() ? lastDensity[ids[i]] : 0.f;
            at(i) = last > 0 ? last : fallback;
        }
    }

    void* userData;
    void* handle;
    FluidDesc params;
    ParticleData writeData;
    std::vector<GpuEmitter*> emitters;
    std::vector<NxU32> ids;
    std::vector<float> lastDensity;
    float meanDensity = 0;
};

struct Scene {
    NxScene* twin = nullptr;
    void* gpu = nullptr; // bridge284 scene when useGpu
    NxVec3 gravity{0, 0, 0};
    NxBounds3 bounds;
    bool hasBounds = false;
    bool groundPlane = false;
    bool boundsPlanes = false;
    float maxTimeStep = 1.f / 60.f;
    unsigned maxIterations = 8;
    NxTimeStepMethod timing = NX_TIMESTEP_FIXED;
    float timeStep = 0;
    float accumulated = 0;
    std::vector<void*> fluids;
    // Game actor -> kinematic copy that follows it (NxActor* on the CPU backend,
    // a bridge284 actor on the GPU backend).
    std::map<void*, void*> movers;
    // Last position each moving copy was synced to (see SyncMovers).
    std::map<void*, NxVec3> moverLast;
    // Game actor -> static copy, so a released game actor also loses its copy.
    std::map<void*, void*> statics;
    // Static game actors small enough to follow if the game moves them (the
    // characters' collision bodies are static actors the game repositions).
    struct Watched {
        NxMat34 pose;
        std::vector<BrShape> shapes;
        std::vector<std::shared_ptr<void>> keep; // mesh data the shapes point into
    };
    std::map<void*, Watched> watched;
    bool moversSynced = false;
    bool gpuInFlight = false;
    bool Ready() const { return useGpu ? gpu != nullptr : twin != nullptr; }
};

std::map<void*, Scene> scenes;
unsigned moverActors, moverShapes, skippedMoverShapes[8];

// Geometry captured from the game's 2.4.1 cooking calls, keyed by the 2.4.1 mesh.
struct MeshData {
    std::vector<NxVec3> points;
    std::vector<NxU32> indices;
    NxU32 flags = 0;
    NxTriangleMesh* twin = nullptr;
    bool failed = false;
    bool tessellated = false; // split for the GPU (see GpuMaxEdge)
};
std::map<void*, std::shared_ptr<MeshData>> meshes;
std::shared_ptr<MeshData> pending;
GetCookingFn getCooking;
NxCookingInterface* cooking;
unsigned mirroredActors, mirroredShapes, mirroredTriangles, skippedShapes;

class MemoryStream : public NxStream {
public:
    NxU8 readByte() const override { NxU8 v = 0; readBuffer(&v, 1); return v; }
    NxU16 readWord() const override { NxU16 v = 0; readBuffer(&v, 2); return v; }
    NxU32 readDword() const override { NxU32 v = 0; readBuffer(&v, 4); return v; }
    NxF32 readFloat() const override { NxF32 v = 0; readBuffer(&v, 4); return v; }
    NxF64 readDouble() const override { NxF64 v = 0; readBuffer(&v, 8); return v; }
    void readBuffer(void* buffer, NxU32 size) const override {
        const size_t available = data.size() - std::min(at, data.size());
        const size_t count = std::min<size_t>(size, available);
        if (count) memcpy(buffer, data.data() + at, count);
        if (count < size) memset(static_cast<char*>(buffer) + count, 0, size - count);
        at += size;
    }
    NxStream& storeByte(NxU8 b) override { return storeBuffer(&b, 1); }
    NxStream& storeWord(NxU16 w) override { return storeBuffer(&w, 2); }
    NxStream& storeDword(NxU32 d) override { return storeBuffer(&d, 4); }
    NxStream& storeFloat(NxF32 f) override { return storeBuffer(&f, 4); }
    NxStream& storeDouble(NxF64 f) override { return storeBuffer(&f, 8); }
    NxStream& storeBuffer(const void* buffer, NxU32 size) override {
        const auto* bytes = static_cast<const NxU8*>(buffer);
        data.insert(data.end(), bytes, bytes + size);
        return *this;
    }

private:
    std::vector<NxU8> data;
    mutable size_t at = 0;
};

NxTriangleMesh* TwinMesh(MeshData& mesh) {
    if (mesh.twin || mesh.failed) return mesh.twin;
    mesh.failed = true;
    if (!cooking && getCooking) {
        cooking = static_cast<NxCookingInterface*>(getCooking(0x02060300));
        if (!cooking || !cooking->NxInitCooking()) {
            writeLog("2.4.1 bridge: 2.6.3 cooking is unavailable");
            cooking = nullptr;
            getCooking = nullptr;
        }
    }
    if (!cooking) return nullptr;
    NxTriangleMeshDesc desc;
    desc.numVertices = static_cast<NxU32>(mesh.points.size());
    desc.numTriangles = static_cast<NxU32>(mesh.indices.size() / 3);
    desc.pointStrideBytes = sizeof(NxVec3);
    desc.triangleStrideBytes = 3 * sizeof(NxU32);
    desc.points = mesh.points.data();
    desc.triangles = mesh.indices.data();
    desc.flags = mesh.flags;
    MemoryStream stream;
    if (!cooking->NxCookTriangleMesh(desc, stream)) {
        writeLog("2.4.1 bridge: cooking failed for a %u-triangle level mesh", desc.numTriangles);
        return nullptr;
    }
    mesh.twin = software->createTriangleMesh(stream);
    mesh.failed = mesh.twin == nullptr;
    if (mesh.twin) {
        // The CPU twin only needs the copy until the 2.6.3 mesh exists.
        std::vector<NxVec3>().swap(mesh.points);
        std::vector<NxU32>().swap(mesh.indices);
    }
    return mesh.twin;
}

bool EnsureTwin(Scene& entry) {
    if (entry.Ready()) return true;
    if (useGpu) {
        float bounds[6];
        if (entry.hasBounds) {
            bounds[0] = entry.bounds.min.x; bounds[1] = entry.bounds.min.y; bounds[2] = entry.bounds.min.z;
            bounds[3] = entry.bounds.max.x; bounds[4] = entry.bounds.max.y; bounds[5] = entry.bounds.max.z;
        }
        const float gravity[3]{entry.gravity.x, entry.gravity.y, entry.gravity.z};
        // Fetch() advances the twin by exactly one fixed step per simulate call.
        entry.gpu = Bridge_CreateScene(gravity, entry.maxTimeStep, 1, NX_TIMESTEP_VARIABLE, nullptr,
                                       entry.hasBounds ? bounds : nullptr, entry.boundsPlanes);
        if (entry.gpu && entry.groundPlane) {
            const BrShape ground = PlaneAsMesh(NxVec3(0, 1, 0), 0);
            float identity[12]{1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};
            void* created = Bridge_CreateActor(entry.gpu, 0, identity, &ground, 1);
            writeLog("2.4.1 bridge: GPU ground plane %s", created ? "created" : "failed");
        }
        return entry.gpu != nullptr;
    }
    NxSceneDesc twin;
    twin.gravity = entry.gravity;
    twin.maxBounds = entry.hasBounds ? &entry.bounds : nullptr;
    twin.groundPlane = entry.groundPlane;
    twin.boundsPlanes = entry.hasBounds && entry.boundsPlanes;
    twin.maxTimestep = entry.maxTimeStep;
    twin.maxIter = entry.maxIterations;
    // Fetch() advances the twin by exactly one fixed step per simulate call.
    twin.timeStepMethod = NX_TIMESTEP_VARIABLE;
    entry.twin = software->createScene(twin);
    return entry.twin != nullptr;
}

void Close(Scene& entry) {
    if (entry.gpu) {
        for (void* fluid : entry.fluids) {
            auto* adapter = static_cast<GpuFluid*>(fluid);
            Bridge_ReleaseFluid(entry.gpu, adapter->handle);
            delete adapter;
        }
        Bridge_ReleaseScene(entry.gpu);
        entry.gpu = nullptr;
    } else if (entry.twin) {
        for (void* fluid : entry.fluids) delete static_cast<Fluid*>(fluid);
        software->releaseScene(*entry.twin);
        entry.twin = nullptr;
    }
    entry.fluids.clear();
    entry.movers.clear();
    entry.moverLast.clear();
    entry.statics.clear();
    entry.watched.clear();
    entry.gpuInFlight = false;
}

// In mixed mode the 2.6.3 CPU solver alternates SPH steps with steps without
// particle interaction, and particles emitted on the latter are written with
// density 0 until the next SPH step. The game's fluid renderer uses density, so
// the newest particles at the nozzle blinked every other step. The AGEIA hardware
// always wrote a density, so missing values get the fluid's current mean.
void FillMissingDensity(const ParticleData& data, float fallback = 0) {
    if (!data.density || !data.count) return;
    const NxU32 count = std::min(*data.count, data.capacity);
    const NxU32 stride = data.densityStride ? data.densityStride : sizeof(float);
    auto at = [&](NxU32 i) -> float& {
        return *reinterpret_cast<float*>(reinterpret_cast<char*>(data.density) + i * stride);
    };
    double sum = 0;
    NxU32 known = 0;
    for (NxU32 i = 0; i < count; ++i) {
        if (at(i) > 0) {
            sum += at(i);
            ++known;
        }
    }
    if (known == count || (!known && !(fallback > 0))) return;
    // 2.8.4 GPU fluids leave density 0 for every particle that was not part of
    // an SPH step; with no density known at all, use the rest density.
    const float mean = known ? static_cast<float>(sum / known) : fallback;
    for (NxU32 i = 0; i < count; ++i)
        if (!(at(i) > 0)) at(i) = mean;
}

// Once a second per gas cloud (pure SPH fluids: the hallucinogen gas), logs what
// the game's renderer gets: particle count, density spread, how many puffs
// FluidRender.fx draws as nearly invisible (hallu_explo.fef sprite rule), and the
// cloud's height. Compare with tests\gas-density.exe.
void TraceGas(const void* fluid, const ParticleData& data, const char* backend, float elapsed) {
    if (!writeLog || !data.density || !data.position || !data.count) return;
    struct State { bool alive = false; double age = 0, last = -1; unsigned peak = 0; };
    static std::map<const void*, State> clouds;
    static unsigned lines;
    if (lines >= 4000) return;
    const NxU32 count = std::min(*data.count, data.capacity);
    State& state = clouds[fluid];
    if (!count) {
        if (state.alive) {
            writeLog("gas %p (%s): cloud gone after %.1f s, peak %u particles", fluid, backend, state.age, state.peak);
            ++lines;
        }
        state = State{};
        return;
    }
    if (state.alive) state.age += elapsed;
    state.alive = true;
    state.peak = std::max(state.peak, count);
    if (state.last >= 0 && state.age - state.last < 0.999) return;
    state.last = state.age;
    const NxU32 dStride = data.densityStride ? data.densityStride : sizeof(float);
    const NxU32 pStride = data.positionStride ? data.positionStride : sizeof(NxVec3);
    std::vector<float> d(count);
    float minY = 1e30f, maxY = -1e30f, alphaSum = 0;
    double centreY = 0;
    unsigned faint = 0;
    for (NxU32 i = 0; i < count; ++i) {
        d[i] = *reinterpret_cast<const float*>(reinterpret_cast<const char*>(data.density) + i * dStride);
        const float y = reinterpret_cast<const NxVec3*>(reinterpret_cast<const char*>(data.position) + i * pStride)->y;
        minY = std::min(minY, y);
        maxY = std::max(maxY, y);
        centreY += y;
        const float size = std::max(1005.f, std::exp(9.150990f - (d[i] - 1) / 301.67f));
        const float alpha = std::max(0.f, 1 - size / 5652.99f);
        alphaSum += alpha;
        faint += alpha <= 0.02f;
    }
    std::sort(d.begin(), d.end());
    writeLog("gas %p (%s) t=%.1f s: n=%u density min/med/max %.0f/%.0f/%.0f alpha %.2f faint %u | y %.0f (%.0f..%.0f)",
             fluid, backend, state.age, count, d.front(), d[count / 2], d.back(),
             alphaSum / count, faint, centreY / count, minY, maxY);
    ++lines;
}

// Collects the scene's GPU step and repairs the densities the game will render.
// 2.8.4 writes the game's particle buffers inside fetchResults.
void CollectGpu(Scene& entry) {
    Bridge_Fetch(entry.gpu);
    entry.gpuInFlight = false;
    const float step = entry.maxTimeStep > 0 ? entry.maxTimeStep : 1.f / 60.f;
    for (void* fluid : entry.fluids) {
        auto* gpuFluid = static_cast<GpuFluid*>(fluid);
        gpuFluid->FixDensity();
        if (gpuFluid->params.simulationMethod == 1) TraceGas(fluid, gpuFluid->writeData, "GPU", step);
    }
}

// Every bridge call that changes the GPU scene first waits for a step in flight.
// When the game creates or releases something between frames (an actor, a fluid,
// write buffers), that wait would update the particle buffers without the density
// fix, and mixed-mode fluids would blink for a frame. Collect the step here first.
void SettleGpu() {
    for (auto& [gameScene, entry] : scenes)
        if (entry.gpu && entry.gpuInFlight) CollectGpu(entry);
}

template<class T> T Read(const void* base, size_t offset) {
    T value;
    memcpy(&value, static_cast<const char*>(base) + offset, sizeof(T));
    return value;
}

// 2.4.1 NxActor slot 9: NxMat34 getGlobalPose() const, returned through a hidden pointer.
NxMat34 GamePose(void* actor) {
    using GetPose = NxMat34* (__thiscall*)(void*, NxMat34*);
    NxMat34 pose;
    reinterpret_cast<GetPose>((*static_cast<void***>(actor))[9])(actor, &pose);
    return pose;
}

// Moves the kinematic copies to the game actors' current poses. The first sync
// after the fluid scene has been idle teleports them, so a large jump does not
// become a huge kinematic velocity that would fling particles.
bool Moved(const NxMat34& a, const NxMat34& b) {
    float x[12], y[12];
    ToRowMajor(a, x);
    ToRowMajor(b, y);
    for (int i = 0; i < 12; ++i)
        if (std::fabs(x[i] - y[i]) > 1e-3f) return true;
    return false;
}

// Static game actors that the game repositions (character collision bodies)
// get a kinematic copy instead of their static one. Small meshes become convex
// hulls, because the 2.8.4 bridge only supports static triangle meshes.
void ConvertMovedStatics(Scene& entry) {
    if (!entry.gpu) return;
    static unsigned converted;
    for (auto it = entry.watched.begin(); it != entry.watched.end();) {
        void* actor = it->first;
        Scene::Watched& info = it->second;
        const NxMat34 pose = GamePose(actor);
        if (!Moved(pose, info.pose)) {
            ++it;
            continue;
        }
        std::vector<BrShape> shapes = info.shapes;
        for (BrShape& shape : shapes)
            if (shape.type == BR_TRIMESH) shape.type = BR_CONVEX;
        float bridged[12];
        ToRowMajor(pose, bridged);
        void* copy = Bridge_CreateActor(entry.gpu, 1, bridged, shapes.data(), static_cast<unsigned>(shapes.size()));
        if (converted++ < 20) {
            unsigned types[8]{};
            for (const BrShape& shape : shapes) ++types[shape.type < 8 ? shape.type : 7];
            writeLog("2.4.1 bridge: static actor moved by the game, now kinematic (%s): box=%u sphere=%u capsule=%u convex=%u",
                     copy ? "ok" : "failed", types[BR_BOX], types[BR_SPHERE], types[BR_CAPSULE], types[BR_CONVEX]);
        }
        if (copy) {
            auto old = entry.statics.find(actor);
            if (old != entry.statics.end()) {
                Bridge_ReleaseActor(entry.gpu, old->second);
                entry.statics.erase(old);
            }
            entry.movers[actor] = copy;
            ++moverActors;
            moverShapes += static_cast<unsigned>(shapes.size());
        }
        it = entry.watched.erase(it);
    }
}

void SyncMovers(Scene& entry) {
    if (!getenv("BOS_NO_CONVERT")) ConvertMovedStatics(entry);
    static unsigned traced;
    for (auto& [actor, copy] : entry.movers) {
        const NxMat34 pose = GamePose(actor);
        if (traced < 4) {
            ++traced;
            writeLog("2.4.1 bridge: sync mover %p -> %p at (%.2f %.2f %.2f) synced=%d", actor, copy, pose.t.x, pose.t.y,
                     pose.t.z, entry.moversSynced);
            if (useGpu) Bridge_DebugActor(copy);
            if (useGpu && traced == 3)
                for (void* fluid : entry.fluids) Bridge_DebugFluid(static_cast<GpuFluid*>(fluid)->handle);
        }
        // A kinematic move becomes a velocity, so a big jump would sweep the copy
        // through everything in between and fling the fluid there. The game creates
        // characters at the origin and then places them, and it respawns and
        // teleports actors, so a first sync or a jump of over 6 m teleports instead.
        constexpr float TeleportDistance = 60; // game units are decimetres
        auto last = entry.moverLast.find(actor);
        const bool teleport = !entry.moversSynced || last == entry.moverLast.end() ||
                              (pose.t - last->second).magnitudeSquared() > TeleportDistance * TeleportDistance;
        entry.moverLast[actor] = pose.t;
        if (useGpu) {
            float bridged[12];
            ToRowMajor(pose, bridged);
            if (teleport) Bridge_SetActorPose(copy, bridged);
            else Bridge_MoveActor(copy, bridged);
        } else if (teleport) {
            static_cast<NxActor*>(copy)->setGlobalPose(pose);
        } else {
            static_cast<NxActor*>(copy)->moveGlobalPose(pose);
        }
    }
    entry.moversSynced = true;
}

void ReleaseMeshes() {
    for (auto& [oldMesh, data] : meshes) {
        if (software && data->twin && data->twin->getReferenceCount() == 0) software->releaseTriangleMesh(*data->twin);
        data->twin = nullptr;
    }
    meshes.clear();
    pending.reset();
}

}

void SelfTest() {
    // Same sequence as tests\bridge-sequence.cpp, inside this process.
    const float g[3]{0, 0, 0};
    void* s = Bridge_CreateScene(g, 1.f / 60.f, 1, 1, nullptr, nullptr, 0);
    BrShape box{};
    box.type = BR_BOX;
    const float id[12]{1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};
    memcpy(box.pose, id, sizeof(id));
    box.dims[0] = 1; box.dims[1] = 5; box.dims[2] = 5;
    float farPose[12]{1, 0, 0, 0, 1, 0, 0, 0, 1, 100, 0, 0}, nearPose[12]{1, 0, 0, 0, 1, 0, 0, 0, 1, 5, 0, 0};
    void* mover = Bridge_CreateActor(s, 1, farPose, &box, 1);
    static unsigned count, ids[1];
    static float position[3];
    BrFluid f{};
    f.maxParticles = 1; f.packetSizeMultiplier = 16; f.simulationMethod = 2; f.collisionMethod = 3; f.flags = 0xB;
    f.restParticlesPerMeter = 1; f.restDensity = 1000; f.kernelRadiusMultiplier = 1.2f; f.motionLimitMultiplier = 3.6f;
    f.collisionDistanceMultiplier = 0.12f; f.stiffness = 20; f.viscosity = 6;
    f.staticRestitution = 0.5f; f.staticAdhesion = 0.05f; f.dynamicRestitution = 0.5f; f.dynamicAdhesion = 0.5f;
    f.collisionResponse = 0.2f;
    f.numParticlesPtr = &count; f.pos = position; f.posStride = 12; f.velStride = 12; f.lifeStride = 4;
    f.densityStride = 4; f.flagStride = 4; f.id = ids; f.idStride = 4;
    void* fl = Bridge_CreateFluid(s, &f, nullptr, 0);
    const float startX = getenv("START_X") ? static_cast<float>(atof(getenv("START_X"))) : 0.f;
    const int frames = getenv("FRAMES") ? atoi(getenv("FRAMES")) : 60;
    const float start[3]{startX, 0, 0}, velocity[3]{17.3f, 0, 0};
    Bridge_AddParticles(fl, start, 12, velocity, 12, nullptr, 4, 1);
    bool inFlight = false;
    for (int frame = 0; frame < frames; ++frame) {
        if (inFlight) Bridge_Fetch(s);
        if (frame == 0) Bridge_SetActorPose(mover, nearPose);
        else Bridge_MoveActor(mover, nearPose);
        Bridge_SyncFluid(fl, &f, nullptr, 0);
        Bridge_Simulate(s, 1.f / 60.f);
        inFlight = true;
    }
    Bridge_Fetch(s);
    writeLog("2.4.1 bridge: self test particle x=%.2f (%s)", position[0], position[0] < 4.6f ? "blocked" : "passed through");
    Bridge_ReleaseFluid(s, fl);
    Bridge_ReleaseScene(s);
    }

void SelfTestAt(const char* point) {
    if (getenv("BOS_FPU_TRACE") && writeLog) {
        unsigned short x87 = 0;
        __asm fnstcw x87;
        writeLog("2.4.1 bridge: at %s raw x87=%04X mxcsr=%08X", point, x87, _mm_getcsr());
    }
    static bool done;
    const char* wanted = getenv("BOS_SELFTEST");
    if (done || !useGpu || !wanted || strcmp(wanted, point)) return;
    done = true;
    writeLog("2.4.1 bridge: self test at %s", point);
    SelfTest();
}

bool Initialize(void* module, LogFn log, GetCookingFn cookingLib, bool allowGpu) {
    if (!getCooking && !cooking) getCooking = cookingLib;
    if (software || useGpu) return true;
    writeLog = log;
    // The GPU backend needs NVIDIA's PhysX 2.8.4 runtime and a CUDA GPU. Without
    // them the fluids stay on the 2.6.3 CPU backend.
    useGpu = allowGpu && Bridge_Init(reinterpret_cast<BridgeLogFn>(log));
    log("2.4.1 bridge: fluid backend %s", useGpu ? "GPU (PhysX 2.8.4)" : "CPU (PhysX 2.6.3)");
    if (useGpu && getenv("BOS_SELFTEST") && !strcmp(getenv("BOS_SELFTEST"), "init")) SelfTest();
    // The 2.6.3 CPU SDK is only needed by the CPU backend.
    if (useGpu) return true;
    auto create = reinterpret_cast<decltype(&NxCreatePhysicsSDK)>(
        GetProcAddress(static_cast<HMODULE>(module), "NpCreatePhysicsSDK"));
    if (!create) return false;
    NxPhysicsSDKDesc desc;
    desc.flags = NX_SDKF_NO_HARDWARE;
    NxSDKCreateError error{};
    software = create(0x02060300, nullptr, &output, desc, &error);
    log("2.4.1 bridge: initialized 2.6.3 CPU backend %p, error=%u", software, error);
    return software != nullptr;
}

void RegisterScene(void* scene, const void* descriptor) {
    SelfTestAt("scene");
    auto [where, inserted] = scenes.try_emplace(scene);
    if (!inserted) return;
    const auto* bytes = static_cast<const char*>(descriptor);
    Scene& entry = where->second;
    memcpy(&entry.gravity, bytes, sizeof(entry.gravity));
    memcpy(&entry.maxTimeStep, bytes + 0x18, sizeof(entry.maxTimeStep));
    memcpy(&entry.maxIterations, bytes + 0x1C, sizeof(entry.maxIterations));
    unsigned timing;
    memcpy(&timing, bytes + 0x20, sizeof(timing));
    if (timing == NX_TIMESTEP_VARIABLE) entry.timing = NX_TIMESTEP_VARIABLE;
    entry.groundPlane = bytes[0x38] != 0;
    entry.boundsPlanes = bytes[0x39] != 0;
    const auto* bounds = *reinterpret_cast<const NxBounds3* const*>(bytes + 0x24);
    if (bounds) {
        entry.bounds = *bounds;
        entry.hasBounds = true;
    }
}

void ForgetScene(void* scene) {
    auto where = scenes.find(scene);
    if (where == scenes.end()) return;
    Close(where->second);
    scenes.erase(where);
}

void ForgetAll() {
    for (auto& [oldScene, entry] : scenes) Close(entry);
    scenes.clear();
    if (mirroredActors || skippedShapes)
        writeLog("2.4.1 bridge: level collision summary: %u actors, %u shapes, %u triangles, %u shapes skipped",
                 mirroredActors, mirroredShapes, mirroredTriangles, skippedShapes);
    mirroredActors = mirroredShapes = mirroredTriangles = skippedShapes = 0;
    if (moverActors)
        writeLog("2.4.1 bridge: moving actor summary: %u actors, %u shapes; skipped sphere=%u box=%u capsule=%u "
                 "wheel=%u convex=%u mesh=%u plane=%u other=%u",
                 moverActors, moverShapes, skippedMoverShapes[NX_SHAPE_SPHERE], skippedMoverShapes[NX_SHAPE_BOX],
                 skippedMoverShapes[NX_SHAPE_CAPSULE], skippedMoverShapes[4], skippedMoverShapes[NX_SHAPE_CONVEX],
                 skippedMoverShapes[NX_SHAPE_MESH], skippedMoverShapes[NX_SHAPE_PLANE], skippedMoverShapes[7]);
    moverActors = moverShapes = 0;
    std::fill(std::begin(skippedMoverShapes), std::end(skippedMoverShapes), 0u);
    ReleaseMeshes();
}

void ForgetActor(void* scene, void* actor241) {
    auto where = scenes.find(scene);
    if (where == scenes.end()) return;
    Scene& entry = where->second;
    entry.moverLast.erase(actor241);
    for (auto* copies : {&entry.movers, &entry.statics}) {
        auto found = copies->find(actor241);
        if (found == copies->end()) continue;
        if (entry.gpu) {
            SettleGpu();
            Bridge_ReleaseActor(entry.gpu, found->second);
        }
        else if (entry.twin) entry.twin->releaseActor(*static_cast<NxActor*>(found->second));
        copies->erase(found);
    }
    entry.watched.erase(actor241);
}

void CaptureCookedMesh(const void* desc) {
    pending.reset();
    if ((!software && !useGpu) || !desc) return;
    const NxU32 vertexCount = Read<NxU32>(desc, 0x00);
    const NxU32 triangleCount = Read<NxU32>(desc, 0x04);
    const NxU32 pointStride = Read<NxU32>(desc, 0x08);
    const NxU32 triangleStride = Read<NxU32>(desc, 0x0C);
    const auto* points = Read<const char*>(desc, 0x10);
    const auto* triangles = Read<const char*>(desc, 0x14);
    const NxU32 flags = Read<NxU32>(desc, 0x18);
    const bool shortIndices = (flags & NX_MF_16_BIT_INDICES) != 0;
    if (!vertexCount || !triangleCount || !points || !triangles || vertexCount > (1u << 22) ||
        triangleCount > (1u << 22) || pointStride < sizeof(NxVec3) ||
        triangleStride < (shortIndices ? 6u : 12u)) {
        writeLog("2.4.1 bridge: ignored an unexpected mesh descriptor (%u vertices, %u triangles)",
                 vertexCount, triangleCount);
        return;
    }
    auto mesh = std::make_shared<MeshData>();
    mesh->flags = flags & NX_MF_FLIPNORMALS;
    mesh->points.resize(vertexCount);
    for (NxU32 i = 0; i < vertexCount; ++i) memcpy(&mesh->points[i], points + i * pointStride, sizeof(NxVec3));
    mesh->indices.resize(triangleCount * 3);
    for (NxU32 i = 0; i < triangleCount; ++i) {
        const char* triangle = triangles + i * triangleStride;
        for (int corner = 0; corner < 3; ++corner) {
            const NxU32 index = shortIndices ? Read<NxU16>(triangle, corner * 2) : Read<NxU32>(triangle, corner * 4);
            if (index >= vertexCount) return;
            mesh->indices[i * 3 + corner] = index;
        }
    }
    pending = std::move(mesh);
}

void BindMesh(void* mesh241) {
    if (!mesh241) return;
    if (pending) meshes[mesh241] = std::move(pending);
    else meshes.erase(mesh241);
    pending.reset();
}

// GPU version of MirrorActor: the same 2.4.1 shape descriptors become bridge284
// shapes. Triangle meshes pass the captured vertex and index lists, which the
// bridge cooks with 2.8.3 cooking and caches per scene.
void MirrorActorGpu(Scene& entry, const void* desc, void* actor241, bool moving,
                    const void* const* begin, const void* const* end) {
    SelfTestAt("actor-before");
    std::vector<BrShape> shapes;
    std::vector<std::shared_ptr<void>> keep;
    unsigned triangles = 0, meshVertices = 0;
    bool hasPlane = false;
    for (auto shape = begin; shape != end; ++shape) {
        const void* old = *shape;
        if (!old) continue;
        const NxU32 type = Read<NxU32>(old, 0x04);
        if (Read<NxU32>(old, 0x38) & NX_TRIGGER_ENABLE) continue;
        if (type == NX_SHAPE_PLANE) hasPlane = true;
        BrShape bridged{};
        ToRowMajor(Read<NxMat34>(old, 0x08), bridged.pose);
        switch (type) {
        case NX_SHAPE_PLANE:
            if (moving) break;
            // Plane shapes ignore localPose; the plane is in actor space.
            bridged = PlaneAsMesh(Read<NxVec3>(old, 0x68), Read<float>(old, 0x74));
            break;
        case NX_SHAPE_SPHERE:
            bridged.type = BR_SPHERE;
            bridged.dims[0] = Read<float>(old, 0x68);
            break;
        case NX_SHAPE_BOX:
            bridged.type = BR_BOX;
            memcpy(bridged.dims, static_cast<const char*>(old) + 0x68, 3 * sizeof(float));
            break;
        case NX_SHAPE_CAPSULE:
            bridged.type = BR_CAPSULE;
            bridged.dims[0] = Read<float>(old, 0x68);
            bridged.dims[1] = Read<float>(old, 0x6C);
            break;
        case NX_SHAPE_MESH: {
            if (moving) break; // the 2.8.4 bridge only supports static triangle meshes
            auto found = meshes.find(Read<void*>(old, 0x68));
            if (found == meshes.end() || found->second->indices.empty()) break;
            MeshData& mesh = *found->second;
            if (!mesh.tessellated) {
                const size_t before = mesh.indices.size() / 3;
                // The original cooker can invert triangle normals without changing
                // the input indices. Apply the same winding in the GPU cooker.
                if (mesh.flags & NX_MF_FLIPNORMALS) {
                    for (size_t i = 0; i < mesh.indices.size(); i += 3)
                        std::swap(mesh.indices[i + 1], mesh.indices[i + 2]);
                    writeLog("2.4.1 bridge: preserved flipped level-mesh winding (%u triangles)",
                             static_cast<unsigned>(before));
                }
                Tessellate(mesh.points, mesh.indices, GpuMaxEdge);
                mesh.tessellated = true;
                if (mesh.indices.size() / 3 != before)
                    writeLog("2.4.1 bridge: split large level triangles for the GPU, %u -> %u",
                             static_cast<unsigned>(before), static_cast<unsigned>(mesh.indices.size() / 3));
            }
            bridged.type = BR_TRIMESH;
            bridged.meshKey = &mesh;
            bridged.verts = &mesh.points[0].x;
            bridged.nv = static_cast<unsigned>(mesh.points.size());
            bridged.tris = mesh.indices.data();
            bridged.nt = static_cast<unsigned>(mesh.indices.size() / 3);
            triangles += bridged.nt;
            meshVertices += bridged.nv;
            keep.push_back(found->second);
            break;
        }
        default:
            break;
        }
        if (!bridged.type) {
            if (moving) ++skippedMoverShapes[type < 7 ? type : 7];
            else ++skippedShapes;
            continue;
        }
        shapes.push_back(bridged);
    }
    if (shapes.empty() || !EnsureTwin(entry)) return;
    float pose[12];
    ToRowMajor(moving ? GamePose(actor241) : Read<NxMat34>(desc, 0x00), pose);
    SettleGpu();
    void* created = Bridge_CreateActor(entry.gpu, moving, pose, shapes.data(), static_cast<unsigned>(shapes.size()));
    if (!created) {
        static unsigned failures;
        if (failures++ < 8)
            writeLog("2.4.1 bridge: could not mirror a %s actor with %u shapes on the GPU", moving ? "moving" : "static",
                     static_cast<unsigned>(shapes.size()));
        return;
    }
    if (moving) {
        entry.movers[actor241] = created;
        ++moverActors;
        moverShapes += static_cast<unsigned>(shapes.size());
        SelfTestAt("actor-after");
        return;
    }
    entry.statics[actor241] = created;
    ++mirroredActors;
    mirroredShapes += static_cast<unsigned>(shapes.size());
    // Small static actors are watched; if the game moves one, SyncMovers turns
    // its copy into a kinematic one. Level geometry (large meshes) never moves.
    constexpr unsigned WatchedMeshVertices = 4096;
    if (!hasPlane && meshVertices <= WatchedMeshVertices && !getenv("BOS_NO_CONVERT"))
        entry.watched[actor241] = Scene::Watched{Read<NxMat34>(desc, 0x00), std::move(shapes), std::move(keep)};
    mirroredTriangles += triangles;
    if (triangles && mirroredActors <= 32)
        writeLog("2.4.1 bridge: mirrored level mesh on the GPU, %u triangles", triangles);
}

void MirrorActor(void* scene, const void* desc, void* actor241) {
    auto where = scenes.find(scene);
    if (where == scenes.end() || !desc || !actor241) return;
    // A 2.4.1 NxActorDesc starts with globalPose; body is at 0x30 and the
    // shape array is at 0x4C. Actors with a body (dynamic or kinematic) are
    // mirrored as kinematic copies that follow the game actor.
    const bool moving = Read<const void*>(desc, 0x30) != nullptr;
    const auto* begin = Read<const void* const*>(desc, 0x4C);
    const auto* end = Read<const void* const*>(desc, 0x50);
    if (!begin || end <= begin || end - begin > 4096) return;
    static unsigned described;
    if (!moving && described++ < 2)
        writeLog("2.4.1 bridge: static actor desc type=%u, shapes=%u", Read<NxU32>(desc, 0x48),
                 static_cast<unsigned>(end - begin));
    if (useGpu) {
        MirrorActorGpu(where->second, desc, actor241, moving, begin, end);
        return;
    }

    std::vector<std::unique_ptr<NxShapeDesc>> owned;
    NxActorDesc actor;
    actor.globalPose = moving ? GamePose(actor241) : Read<NxMat34>(desc, 0x00);
    NxBodyDesc body;
    if (moving) {
        body.flags |= NX_BF_KINEMATIC;
        body.mass = 1;
        body.massSpaceInertia.set(1, 1, 1);
        actor.body = &body;
        actor.density = 0;
    }
    unsigned triangles = 0;
    for (auto shape = begin; shape != end; ++shape) {
        const void* old = *shape;
        if (!old) continue;
        // A 2.4.1 NxShapeDesc has a vtable, type at 0x04, localPose at 0x08 and
        // shapeFlags at 0x38. The type-specific fields start at 0x68.
        const NxU32 type = Read<NxU32>(old, 0x04);
        const NxU32 flags = Read<NxU32>(old, 0x38);
        if (flags & NX_TRIGGER_ENABLE) continue;
        std::unique_ptr<NxShapeDesc> copy;
        switch (moving && type == NX_SHAPE_PLANE ? NX_SHAPE_COUNT : type) {
        case NX_SHAPE_PLANE: {
            auto plane = std::make_unique<NxPlaneShapeDesc>();
            plane->normal = Read<NxVec3>(old, 0x68);
            plane->d = Read<float>(old, 0x74);
            copy = std::move(plane);
            break;
        }
        case NX_SHAPE_SPHERE: {
            auto sphere = std::make_unique<NxSphereShapeDesc>();
            sphere->radius = Read<float>(old, 0x68);
            copy = std::move(sphere);
            break;
        }
        case NX_SHAPE_BOX: {
            auto box = std::make_unique<NxBoxShapeDesc>();
            box->dimensions = Read<NxVec3>(old, 0x68);
            copy = std::move(box);
            break;
        }
        case NX_SHAPE_CAPSULE: {
            auto capsule = std::make_unique<NxCapsuleShapeDesc>();
            capsule->radius = Read<float>(old, 0x68);
            capsule->height = Read<float>(old, 0x6C);
            copy = std::move(capsule);
            break;
        }
        case NX_SHAPE_MESH: {
            auto found = meshes.find(Read<void*>(old, 0x68));
            if (found == meshes.end()) break;
            const unsigned count = static_cast<unsigned>(found->second->indices.size() / 3);
            NxTriangleMesh* twin = TwinMesh(*found->second);
            if (!twin) break;
            auto mesh = std::make_unique<NxTriangleMeshShapeDesc>();
            mesh->meshData = twin;
            triangles += count ? count : twin->getCount(0, NX_ARRAY_TRIANGLES);
            copy = std::move(mesh);
            break;
        }
        default:
            break;
        }
        if (copy) {
            copy->localPose = Read<NxMat34>(old, 0x08);
            if (moving) copy->density = 1;
            if (!copy->isValid()) copy.reset();
        }
        if (!copy) {
            if (moving) ++skippedMoverShapes[type < 7 ? type : 7];
            else ++skippedShapes;
            continue;
        }
        actor.shapes.pushBack(copy.get());
        owned.push_back(std::move(copy));
    }
    if (owned.empty()) return;
    Scene& entry = where->second;
    if (!EnsureTwin(entry)) return;
    NxActor* created = entry.twin->createActor(actor);
    if (!created) {
        static unsigned failures;
        if (failures++ < 8)
            writeLog("2.4.1 bridge: could not mirror a %s actor with %u shapes", moving ? "moving" : "static",
                     static_cast<unsigned>(owned.size()));
        return;
    }
    if (moving) {
        entry.movers[actor241] = created;
        ++moverActors;
        moverShapes += static_cast<unsigned>(owned.size());
        return;
    }
    entry.statics[actor241] = created;
    ++mirroredActors;
    mirroredShapes += static_cast<unsigned>(owned.size());
    mirroredTriangles += triangles;
    if (triangles && mirroredActors <= 32)
        writeLog("2.4.1 bridge: mirrored level mesh, %u triangles", triangles);
}

void* CreateFluid(void* scene, const FluidDesc& desc) {
    SelfTestAt("fluid-before");
    auto where = scenes.find(scene);
    if (where == scenes.end()) return nullptr;
    Scene& entry = where->second;
    if (!EnsureTwin(entry)) return nullptr;
    static unsigned described;
    if (described++ < 12) {
        writeLog("2.4.1 fluid desc: max=%u rpm=%.3f rho=%.3f kernel=%.3f motion=%.3f packet=%u stiff=%.3f visc=%.3f damp=%.3f "
                 "acc=(%.2f %.2f %.2f) sRest=%.3f sAdh=%.3f dRest=%.3f dAdh=%.3f sim=%u coll=%u flags=%X",
                 desc.maxParticles, desc.restParticlesPerMeter, desc.restDensity, desc.kernelRadius, desc.motionLimit,
                 desc.packetSize, desc.stiffness, desc.viscosity, desc.damping, desc.externalAcceleration.x,
                 desc.externalAcceleration.y, desc.externalAcceleration.z, desc.staticRestitution, desc.staticAdhesion,
                 desc.dynamicRestitution, desc.dynamicAdhesion, desc.simulationMethod, desc.collisionMethod, desc.flags);
        for (auto e = desc.emitterBegin; e && e < desc.emitterEnd && e - desc.emitterBegin < 4; ++e)
            writeLog("2.4.1 emitter desc: pos=(%.2f %.2f %.2f) type=%u shape=%u size=%.3fx%.3f vel=%.3f rate=%.3f life=%.3f "
                     "rndAngle=%.3f max=%u flags=%X actor=%p",
                     e->pose.t.x, e->pose.t.y, e->pose.t.z, e->type, e->shape, e->width, e->height, e->velocity, e->rate,
                     e->lifetime, e->randomAngle, e->maxParticles, e->flags, e->frameActor);
        writeLog("2.4.1 scene gravity=(%.2f %.2f %.2f) maxStep=%.4f iter=%u timing=%u", entry.gravity.x, entry.gravity.y,
                 entry.gravity.z, entry.maxTimeStep, entry.maxIterations, entry.timing);
    }
    if (useGpu) {
        std::vector<BrEmitter> emitters;
        std::vector<const EmitterDesc*> sources;
        if (desc.emitterBegin && desc.emitterEnd) {
            const auto bytes = reinterpret_cast<uintptr_t>(desc.emitterEnd) - reinterpret_cast<uintptr_t>(desc.emitterBegin);
            if (bytes % sizeof(EmitterDesc) == 0 && bytes / sizeof(EmitterDesc) <= 64) {
                for (size_t i = 0; i < bytes / sizeof(EmitterDesc); ++i) {
                    if (desc.emitterBegin[i].frameActor) writeLog("2.4.1 bridge: emitter uses a legacy frame actor");
                    emitters.push_back(ToBridge(desc.emitterBegin[i]));
                    sources.push_back(&desc.emitterBegin[i]);
                }
            }
        }
        auto* fluid = new GpuFluid(nullptr, desc);
        const BrFluid bridged = fluid->Bridged();
        SettleGpu();
        fluid->handle = Bridge_CreateFluid(entry.gpu, &bridged, emitters.data(), static_cast<unsigned>(emitters.size()));
        if (!fluid->handle) {
            writeLog("2.4.1 bridge: GPU fluid creation failed, capacity=%u", desc.maxParticles);
            delete fluid;
            return nullptr;
        }
        for (const EmitterDesc* source : sources) fluid->emitters.push_back(new GpuEmitter(*fluid, *source));
        // 2.4.1 initial particle data becomes an addParticles call on the GPU fluid.
        if (desc.initial.count && *desc.initial.count) fluid->addParticles(desc.initial);
        entry.fluids.push_back(fluid);
        SelfTestAt("fluid-after");
        writeLog("2.4.1 bridge: created GPU fluid, capacity=%u, emitters=%u", desc.maxParticles, fluid->getEmitterCount());
        return fluid;
    }
    NxFluidDesc translated = Translate(desc);
    if (!translated.isValid()) {
        writeLog("2.4.1 bridge: invalid descriptor for %s, capacity=%u", desc.name ? desc.name : "unnamed fluid", desc.maxParticles);
        return nullptr;
    }
    auto* native = entry.twin->createFluid(translated);
    if (!native) return nullptr;
    auto fluid = std::make_unique<Fluid>(*native, desc);
    if (desc.emitterBegin && desc.emitterEnd) {
        const auto bytes = reinterpret_cast<uintptr_t>(desc.emitterEnd) - reinterpret_cast<uintptr_t>(desc.emitterBegin);
        if (bytes % sizeof(EmitterDesc) == 0 && bytes / sizeof(EmitterDesc) <= 64) {
            for (size_t i = 0; i < bytes / sizeof(EmitterDesc); ++i) fluid->createEmitter(desc.emitterBegin[i]);
        }
    }
    entry.fluids.push_back(fluid.get());
    writeLog("2.4.1 bridge: created CPU fluid, capacity=%u, emitters=%u", desc.maxParticles, fluid->getEmitterCount());
    return fluid.release();
}

bool ReleaseFluid(void* scene, void* fluid) {
    auto where = scenes.find(scene);
    if (where == scenes.end()) return false;
    Scene& entry = where->second;
    auto found = std::find(entry.fluids.begin(), entry.fluids.end(), fluid);
    if (found == entry.fluids.end()) return false;
    if (entry.gpu) {
        auto* adapter = static_cast<GpuFluid*>(fluid);
        SettleGpu();
        Bridge_ReleaseFluid(entry.gpu, adapter->handle);
        delete adapter;
    } else {
        auto* adapter = static_cast<Fluid*>(fluid);
        entry.twin->releaseFluid(adapter->impl);
        delete adapter;
    }
    entry.fluids.erase(found);
    return true;
}

bool GetFluids(void* scene, void*** fluids, unsigned* count) {
    auto where = scenes.find(scene);
    if (where == scenes.end()) return false;
    *fluids = where->second.fluids.data();
    *count = static_cast<unsigned>(where->second.fluids.size());
    return true;
}

void Simulate(void* scene, float timeStep) {
    auto where = scenes.find(scene);
    if (where != scenes.end() && std::isfinite(timeStep) && timeStep > 0)
        where->second.timeStep = timeStep;
}

void Fetch(void* scene) {
    auto where = scenes.find(scene);
    if (where == scenes.end()) return;
    Scene& entry = where->second;
    const float timeStep = entry.timeStep;
    entry.timeStep = 0;
    if (!entry.Ready() || entry.fluids.empty()) {
        if (entry.gpu && entry.gpuInFlight) Bridge_Fetch(entry.gpu);
        entry.gpuInFlight = false;
        entry.accumulated = 0;
        entry.moversSynced = false;
        return;
    }
    if (timeStep <= 0) return;
    using GetGravity = void (__thiscall*)(void*, NxVec3&);
    NxVec3 gravity;
    auto getGravity = reinterpret_cast<GetGravity>((*static_cast<void***>(scene))[4]);
    getGravity(scene, gravity);
    static unsigned traced;
    if (traced++ < 6)
        writeLog("2.4.1 fetch: dt=%.5f gravity=(%.2f %.2f %.2f) fluids=%u", timeStep, gravity.x, gravity.y, gravity.z,
                 static_cast<unsigned>(entry.fluids.size()));
    if (gravity.x != entry.gravity.x || gravity.y != entry.gravity.y || gravity.z != entry.gravity.z) {
        entry.gravity = gravity;
        if (entry.gpu) {
            const float bridged[3]{gravity.x, gravity.y, gravity.z};
            Bridge_SetGravity(entry.gpu, bridged);
        } else {
            entry.twin->setGravity(gravity);
        }
    }
    // AGEIA hardware fluids advanced in whole fixed steps. Passing the game's
    // frame time straight to the CPU scene makes the emitters behave differently
    // at high frame rates (faster jets, more particles), so the fluid scene only
    // ever advances by whole fixed steps here.
    const float step = entry.maxTimeStep > 0 ? entry.maxTimeStep : 1.f / 60.f;
    const unsigned maxSteps = entry.maxIterations ? entry.maxIterations : 8;
    entry.accumulated = std::min(entry.accumulated + timeStep, step * maxSteps);
    if (entry.accumulated < step) return;
    if (entry.gpu) {
        static bool selfTested;
        if (!selfTested && getenv("BOS_SELFTEST") && !strcmp(getenv("BOS_SELFTEST"), "fetch")) { selfTested = true; SelfTest(); }
        static unsigned fpTraced;
        if (fpTraced++ < 3) {
            unsigned int x87 = 0, sse = 0;
            __control87_2(0, 0, &x87, &sse);
            writeLog("2.4.1 bridge: FPU control x87=%08X sse=%08X", x87, sse);
        }
        // The last step of each frame runs on the GPU while the game renders and
        // is collected here at the next fetch. 2.8.4 writes the game's particle
        // buffers only inside fetchResults, so the game never sees a half update.
        if (entry.gpuInFlight) CollectGpu(entry);
        SyncMovers(entry);
        while (entry.accumulated >= step) {
            entry.accumulated -= step;
            for (void* fluid : entry.fluids) static_cast<GpuFluid*>(fluid)->Sync();
            Bridge_Simulate(entry.gpu, step);
            entry.gpuInFlight = true;
            if (entry.accumulated >= step || getenv("BOS_SYNC_GPU")) CollectGpu(entry);
        }
        return;
    }
    SyncMovers(entry);
    unsigned steps = 0;
    while (entry.accumulated >= step) {
        entry.accumulated -= step;
        ++steps;
        entry.twin->simulate(step);
        entry.twin->flushStream();
        entry.twin->fetchResults(NX_RIGID_BODY_FINISHED, true);
    }
    for (void* fluid : entry.fluids) {
        auto* cpuFluid = static_cast<Fluid*>(fluid);
        FillMissingDensity(cpuFluid->writeData);
        if (cpuFluid->impl.getSimulationMethod() == NX_F_SPH) TraceGas(fluid, cpuFluid->writeData, "CPU", steps * step);
    }
}
}
