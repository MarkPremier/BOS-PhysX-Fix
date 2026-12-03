// Saigon's PhysX 2.6.3 adapter, based on CellFactor's mirror264.cpp.
#define NOMINMAX
#include <windows.h>
#include <vector>
#include <map>
#include <float.h>
#include <algorithm>
#include <mutex>
#include "SaigonGpu.h"
#include "NxPhysics.h"
#include "GpuMesh.h"
#include "bridge284.h"

static BridgeLogFn g_log;
static int g_state;                 // 0 = not tried, 1 = GPU ready, 2 = unavailable
static std::mutex g_mutex;
static double g_qpcMs;
using Lock = std::lock_guard<std::mutex>;

static LONGLONG Now() { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart; }

static void Pose(const NxMat34& m, float* out) { m.M.getRowMajor(out); out[9] = m.t.x; out[10] = m.t.y; out[11] = m.t.z; }

struct ActorTwin { void* ba; NxU32 ns; NxShape* first; unsigned frame; bool dyn; };
struct TScene {
    NxScene* s; void* bs; std::map<NxActor*, ActorTwin> actors; unsigned frame; float elapsed, step; unsigned maxSteps;
    unsigned nStatic, nDyn, nSkipped;
    double syncMs, fetchMs, fetchMax; unsigned steps; LONGLONG window;
};
struct TFluid {
    NxFluid* stub; void* bf; TScene* ts; BrFluid p; std::vector<BrEmitter> em; float dummy[8]; NxU32 dummyNum; float bb[6]; bool haveBB;
    std::vector<NxU32> ids;          // our particle ID buffer when the game has none
    std::vector<float> lastDensity;  // last real density per particle ID
    float meanDensity;
};
static std::vector<TScene*> g_scenes;
static std::vector<TFluid*> g_fluids;

// Scene bounds the game gave each 2.6.4 scene (NxSceneDesc.maxBounds / boundsPlanes).
struct SceneInfo { void* s; bool has; float bb[6]; int planes; };
static std::vector<SceneInfo> g_sceneInfo;
static const SceneInfo* Info(void* s) { for (size_t i = 0; i < g_sceneInfo.size(); i++) if (g_sceneInfo[i].s == s) return &g_sceneInfo[i]; return NULL; }

extern "C" void Gpu_OnSceneCreated(void* scene, const void* desc)
{
    Lock lk(g_mutex);
    const NxSceneDesc& d = *(const NxSceneDesc*)desc;
    SceneInfo si; si.s = scene; si.has = d.maxBounds != NULL; si.planes = d.boundsPlanes ? 1 : 0;
    if (si.has) { si.bb[0] = d.maxBounds->min.x; si.bb[1] = d.maxBounds->min.y; si.bb[2] = d.maxBounds->min.z;
                  si.bb[3] = d.maxBounds->max.x; si.bb[4] = d.maxBounds->max.y; si.bb[5] = d.maxBounds->max.z; }
    for (size_t i = 0; i < g_sceneInfo.size(); i++) if (g_sceneInfo[i].s == scene) { g_sceneInfo[i] = si; return; }
    g_sceneInfo.push_back(si);
    if (g_log) {
        if (si.has) g_log("gpu: game scene %p bounds %.1f %.1f %.1f .. %.1f %.1f %.1f, bounds planes %d", scene,
                          si.bb[0], si.bb[1], si.bb[2], si.bb[3], si.bb[4], si.bb[5], si.planes);
        else g_log("gpu: game scene %p has no scene bounds", scene);
    }
}

static TScene* FindScene(void* s) { for (size_t i = 0; i < g_scenes.size(); i++) if (g_scenes[i]->s == s) return g_scenes[i]; return NULL; }
static TFluid* FindFluid(void* f) { for (size_t i = 0; i < g_fluids.size(); i++) if (g_fluids[i]->stub == f) return g_fluids[i]; return NULL; }

extern "C" void Gpu_SetLog(BridgeLogFn log)
{
    g_log = log;
    LARGE_INTEGER f; QueryPerformanceFrequency(&f); g_qpcMs = 1000.0 / (double)f.QuadPart;
}

// ---------------------------------------------------------------- descriptor translation
static void ReadEmitter(NxFluidEmitter* e, unsigned origFlags, BrEmitter& o)
{
    Pose(e->getGlobalPose(), o.pose);
    NxVec3 rp = e->getRandomPos(); o.randomPos[0] = rp.x; o.randomPos[1] = rp.y; o.randomPos[2] = rp.z;
    o.randomAngle = e->getRandomAngle(); o.velocity = e->getFluidVelocityMagnitude();
    o.rate = e->getRate(); o.lifetime = e->getParticleLifetime();
    o.flags = (origFlags & ~NX_FEF_ENABLED) | (e->getFlag(NX_FEF_ENABLED) ? NX_FEF_ENABLED : 0);
}

static TScene* TwinScene(NxScene* s)
{
    TScene* ts = FindScene(s);
    if (ts) return ts;
    NxVec3 g; s->getGravity(g); float gv[3] = { g.x, g.y, g.z };
    NxReal maxTs = 0; NxU32 maxIter = 0; NxTimeStepMethod m = NX_TIMESTEP_FIXED;
    s->getTiming(maxTs, maxIter, m);
    unsigned groups[32];
    for (int i = 0; i < 32; i++) { groups[i] = 0; for (int j = 0; j < 32; j++) if (s->getGroupCollisionFlag((NxCollisionGroup)i, (NxCollisionGroup)j)) groups[i] |= 1u << j; }
    const SceneInfo* si = Info(s);
    if (!(maxTs > 0.f) || !_finite(maxTs)) maxTs = 1.f / 60.f;
    maxIter = std::clamp(maxIter, 1u, 8u);
    void* bs = Bridge_CreateScene(gv, maxTs, 1, NX_TIMESTEP_VARIABLE, groups, si && si->has ? si->bb : NULL, si ? si->planes : 0);
    if (!bs) return NULL;
    ts = new TScene(); ts->s = s; ts->bs = bs; ts->frame = 0; ts->elapsed = 0; ts->step = maxTs; ts->maxSteps = maxIter;
    ts->nStatic = ts->nDyn = ts->nSkipped = 0; ts->syncMs = ts->fetchMs = ts->fetchMax = 0; ts->steps = 0; ts->window = 0;
    g_scenes.push_back(ts);
    g_log("gpu: game scene %p now has a GPU twin", s);
    return ts;
}

extern "C" void* Gpu_CreateFluid(void* scene, void* edx, const void* desc, CreateFluidFn orig)
{
    Lock lk(g_mutex);
    NxScene* s = static_cast<NxScene*>(scene);
    const NxFluidDesc& d = *static_cast<const NxFluidDesc*>(desc);
    const NxParticleData& w = d.particlesWriteData;
    if (!w.bufferPos || !w.numParticlesPtr || !d.emitters.size() || d.initialParticleData.numParticlesPtr)
        return nullptr;

    if (g_state == 0) g_state = Bridge_Init(g_log) ? 1 : 2;
    if (g_state != 1) return nullptr;

    BrFluid p; memset(&p, 0, sizeof p);
    p.maxParticles = d.maxParticles;
    if (w.maxParticles && w.maxParticles < p.maxParticles) p.maxParticles = w.maxParticles;   // the game's buffer size
    p.packetSizeMultiplier = d.packetSizeMultiplier; p.simulationMethod = d.simulationMethod; p.collisionMethod = d.collisionMethod;
    p.flags = d.flags; p.collisionGroup = d.collisionGroup;
    p.groupsMask[0] = d.groupsMask.bits0; p.groupsMask[1] = d.groupsMask.bits1; p.groupsMask[2] = d.groupsMask.bits2; p.groupsMask[3] = d.groupsMask.bits3;
    p.restParticlesPerMeter = d.restParticlesPerMeter; p.restDensity = d.restDensity; p.kernelRadiusMultiplier = d.kernelRadiusMultiplier;
    p.motionLimitMultiplier = d.motionLimitMultiplier; p.collisionDistanceMultiplier = d.collisionDistanceMultiplier;
    p.stiffness = d.stiffness; p.viscosity = d.viscosity; p.damping = d.damping;
    p.externalAcceleration[0] = d.externalAcceleration.x; p.externalAcceleration[1] = d.externalAcceleration.y; p.externalAcceleration[2] = d.externalAcceleration.z;
    p.staticRestitution = d.staticCollisionRestitution; p.staticAdhesion = d.staticCollisionAdhesion;
    p.dynamicRestitution = d.dynamicCollisionRestitution; p.dynamicAdhesion = d.dynamicCollisionAdhesion;
    p.collisionResponse = d.collisionResponseCoefficient;
    p.numParticlesPtr = w.numParticlesPtr;
    p.pos = w.bufferPos; p.posStride = w.bufferPosByteStride; p.vel = w.bufferVel; p.velStride = w.bufferVelByteStride;
    p.life = w.bufferLife; p.lifeStride = w.bufferLifeByteStride; p.density = w.bufferDensity; p.densityStride = w.bufferDensityByteStride;
    p.id = w.bufferId; p.idStride = w.bufferIdByteStride; p.flag = w.bufferFlag; p.flagStride = w.bufferFlagByteStride;

    std::vector<BrEmitter> em(d.emitters.size());
    for (NxU32 i = 0; i < d.emitters.size(); i++) {
        const NxFluidEmitterDesc& e = d.emitters[i]; BrEmitter& o = em[i];
        NxMat34 gp = e.relPose; if (e.frameShape) gp = e.frameShape->getGlobalPose() * e.relPose;
        Pose(gp, o.pose);
        o.type = e.type; o.shape = e.shape; o.maxParticles = e.maxParticles; o.flags = e.flags;
        o.dimX = e.dimensionX; o.dimY = e.dimensionY;
        o.randomPos[0] = e.randomPos.x; o.randomPos[1] = e.randomPos.y; o.randomPos[2] = e.randomPos.z;
        o.randomAngle = e.randomAngle; o.velocity = e.fluidVelocityMagnitude; o.rate = e.rate; o.lifetime = e.particleLifetime;
    }

    TScene* ts = TwinScene(s);
    if (!ts) return NULL;
    TFluid* tf = new TFluid(); tf->haveBB = false; tf->ts = ts; tf->em = em; tf->dummyNum = 0; tf->meanDensity = 0;
    // FixDensity needs particle IDs. The game rarely asks for them, so the GPU
    // fluid writes them to a buffer of ours instead.
    if (!p.id) {
        tf->ids.assign(p.maxParticles, 0);
        p.id = tf->ids.data(); p.idStride = sizeof(NxU32);
    }
    tf->lastDensity.assign(p.maxParticles, 0.f);
    tf->p = p;
    void* bf = Bridge_CreateFluid(ts->bs, &p, em.empty() ? NULL : &em[0], (unsigned)em.size());
    if (!bf) { delete tf; return NULL; }
    tf->bf = bf;

    // The stub: same descriptor, but one particle at most, static collision only,
    // software, writing into a dummy buffer.
    NxFluidDesc stubDesc = d;
    stubDesc.maxParticles = 1;
    stubDesc.collisionMethod = NX_F_STATIC;
    stubDesc.flags &= ~NX_FF_HARDWARE;
    stubDesc.compartment = nullptr;
    stubDesc.particleCreationIdWriteData.setToDefault();
    stubDesc.particleDeletionIdWriteData.setToDefault();
    NxParticleData dw;
    dw.maxParticles = 1;
    dw.numParticlesPtr = &tf->dummyNum;
    dw.bufferPos = tf->dummy;
    dw.bufferPosByteStride = 12;
    stubDesc.particlesWriteData = dw;
    void* stub = orig(scene, edx, &stubDesc);
    if (!stub) { g_log("gpu: stub fluid creation failed, fluid left on the CPU"); Bridge_ReleaseFluid(ts->bs, bf); delete tf; return NULL; }
    tf->stub = (NxFluid*)stub;
    *p.numParticlesPtr = 0;
    g_fluids.push_back(tf);
    g_log("gpu: fluid %p (maxParticles %u, motionLimit %g, collision %u, %u emitters) runs on the GPU", stub, p.maxParticles,
          p.motionLimitMultiplier, p.collisionMethod, (unsigned)em.size());
    return stub;
}

// ---------------------------------------------------------------- per-step sync
static std::vector<BrShape> s_sh;
static std::vector<std::vector<NxVec3> > s_v;
static std::vector<std::vector<unsigned> > s_t;

static unsigned Gather(NxActor* a, NxShape* const* sh, NxU32 ns)
{
    s_sh.clear(); if (s_v.size() < ns) { s_v.resize(ns); s_t.resize(ns); }
    for (NxU32 k = 0; k < ns; k++) {
        NxShape* x = sh[k];
        if (x->getFlag(NX_TRIGGER_ON_ENTER) || x->getFlag(NX_TRIGGER_ON_LEAVE) || x->getFlag(NX_TRIGGER_ON_STAY)) continue;
        if (x->getFlag(NX_SF_FLUID_DISABLE_COLLISION)) continue;
        BrShape b; memset(&b, 0, sizeof b);
        Pose(x->getLocalPose(), b.pose);
        b.group = x->getGroup();
        if (x->getFlag(NX_SF_FLUID_DRAIN)) b.flags |= BR_SF_DRAIN;
        if (x->getFlag(NX_SF_FLUID_TWOWAY)) b.flags |= BR_SF_TWOWAY;
        std::vector<NxVec3>& v = s_v[k]; std::vector<unsigned>& t = s_t[k];
        switch (x->getType()) {
        case NX_SHAPE_BOX: { NxVec3 h = ((NxBoxShape*)x->is(NX_SHAPE_BOX))->getDimensions(); b.type = BR_BOX; b.dims[0] = h.x; b.dims[1] = h.y; b.dims[2] = h.z; break; }
        case NX_SHAPE_SPHERE: b.type = BR_SPHERE; b.dims[0] = ((NxSphereShape*)x->is(NX_SHAPE_SPHERE))->getRadius(); break;
        case NX_SHAPE_CAPSULE: { NxCapsuleShape* c = (NxCapsuleShape*)x->is(NX_SHAPE_CAPSULE); b.type = BR_CAPSULE; b.dims[0] = c->getRadius(); b.dims[1] = c->getHeight(); break; }
        case NX_SHAPE_PLANE: { NxPlane pl = ((NxPlaneShape*)x->is(NX_SHAPE_PLANE))->getPlane(); b.type = BR_PLANE;
            b.dims[0] = pl.normal.x; b.dims[1] = pl.normal.y; b.dims[2] = pl.normal.z; b.dims[3] = pl.d; break; }
        case NX_SHAPE_CONVEX: {
            NxConvexMesh& m = ((NxConvexShape*)x->is(NX_SHAPE_CONVEX))->getConvexMesh();
            NxConvexMeshDesc d; m.saveToDesc(d);
            v.resize(d.numVertices);
            for (NxU32 j = 0; j < d.numVertices; j++) { const NxVec3& q = *(const NxVec3*)((const NxU8*)d.points + j * d.pointStrideBytes); v[j] = q; }
            b.type = BR_CONVEX; b.meshKey = &m; b.verts = v.empty() ? NULL : &v[0].x; b.nv = d.numVertices; break; }
        case NX_SHAPE_MESH: {
            NxTriangleMesh& m = ((NxTriangleMeshShape*)x->is(NX_SHAPE_MESH))->getTriangleMesh();
            NxTriangleMeshDesc d; m.saveToDesc(d);
            v.resize(d.numVertices); t.resize(d.numTriangles * 3);
            for (NxU32 j = 0; j < d.numVertices; j++) { const NxVec3& q = *(const NxVec3*)((const NxU8*)d.points + j * d.pointStrideBytes); v[j] = q; }
            bool i16 = (d.flags & NX_MF_16_BIT_INDICES) != 0, flip = (d.flags & NX_MF_FLIPNORMALS) != 0;
            for (NxU32 j = 0; j < d.numTriangles; j++) {
                const NxU8* tp = (const NxU8*)d.triangles + j * d.triangleStrideBytes;
                for (int c = 0; c < 3; c++) t[j * 3 + c] = i16 ? ((const NxU16*)tp)[c] : ((const NxU32*)tp)[c];
                if (flip) { unsigned q = t[j * 3 + 1]; t[j * 3 + 1] = t[j * 3 + 2]; t[j * 3 + 2] = q; }
            }
            if (v.empty() || t.empty()) continue;
            Tessellate(v, t, GpuMaxEdge);
            b.type = BR_TRIMESH; b.meshKey = &m; b.verts = v.empty() ? NULL : &v[0].x; b.nv = d.numVertices;
            b.nv = static_cast<unsigned>(v.size());
            b.tris = t.data(); b.nt = static_cast<unsigned>(t.size() / 3); break; }
        default: continue;   // wheels, height fields: not copied
        }
        s_sh.push_back(b);
    }
    return (unsigned)s_sh.size();
}

static void SyncActors(TScene* ts)
{
    NxScene* s = ts->s; unsigned frame = ++ts->frame;
    NxU32 na = s->getNbActors(); NxActor** acts = s->getActors();
    for (NxU32 i = 0; i < na; i++) {
        NxActor* a = acts[i];
        NxU32 ns = a->getNbShapes(); NxShape* const* sh = a->getShapes(); NxShape* first = ns ? sh[0] : NULL;
        std::map<NxActor*, ActorTwin>::iterator it = ts->actors.find(a);
        if (it != ts->actors.end() && (it->second.ns != ns || it->second.first != first)) {   // address reused by a new actor
            Bridge_ReleaseActor(ts->bs, it->second.ba); ts->actors.erase(it); it = ts->actors.end();
        }
        float pose[12];
        if (it == ts->actors.end()) {
            ActorTwin t; t.ns = ns; t.first = first; t.frame = frame; t.dyn = a->isDynamic();
            Pose(a->getGlobalPose(), pose);
            unsigned n = Gather(a, sh, ns);
            t.ba = n ? Bridge_CreateActor(ts->bs, t.dyn, pose, &s_sh[0], n) : NULL;
            if (!t.ba) ts->nSkipped++; else if (t.dyn) ts->nDyn++; else ts->nStatic++;
            ts->actors[a] = t;
        } else {
            it->second.frame = frame;
            if (it->second.dyn && it->second.ba && !a->isSleeping()) { Pose(a->getGlobalPose(), pose); Bridge_MoveActor(it->second.ba, pose); }
        }
    }
    for (std::map<NxActor*, ActorTwin>::iterator it = ts->actors.begin(); it != ts->actors.end(); ) {
        if (it->second.frame != frame) {
            if (it->second.ba) { Bridge_ReleaseActor(ts->bs, it->second.ba); if (it->second.dyn) ts->nDyn--; else ts->nStatic--; }
            else ts->nSkipped--;
            ts->actors.erase(it++);
        } else ++it;
    }
}

static void SyncFluids(TScene* ts)
{
    std::vector<BrEmitter> em;
    for (size_t i = 0; i < g_fluids.size(); i++) {
        TFluid* tf = g_fluids[i]; if (tf->ts != ts) continue;
        NxFluid* f = tf->stub; BrFluid p = tf->p;
        NxVec3 ea = f->getExternalAcceleration(); p.externalAcceleration[0] = ea.x; p.externalAcceleration[1] = ea.y; p.externalAcceleration[2] = ea.z;
        p.stiffness = f->getStiffness(); p.viscosity = f->getViscosity(); p.damping = f->getDamping();
        p.staticRestitution = f->getStaticCollisionRestitution(); p.staticAdhesion = f->getStaticCollisionAdhesion();
        p.dynamicRestitution = f->getDynamicCollisionRestitution(); p.dynamicAdhesion = f->getDynamicCollisionAdhesion();
        p.collisionResponse = f->getCollisionResponseCoefficient();
        p.flags = (p.flags & ~(NX_FF_ENABLED | NX_FF_DISABLE_GRAVITY)) | (f->getFlag(NX_FF_ENABLED) ? NX_FF_ENABLED : 0) | (f->getFlag(NX_FF_DISABLE_GRAVITY) ? NX_FF_DISABLE_GRAVITY : 0);
        NxU32 ne = f->getNbEmitters(); NxFluidEmitter** e = f->getEmitters();
        em.resize(ne);
        for (NxU32 k = 0; k < ne; k++) { em[k] = k < tf->em.size() ? tf->em[k] : tf->em.empty() ? BrEmitter() : tf->em[0]; ReadEmitter(e[k], em[k].flags, em[k]); }
        Bridge_SyncFluid(tf->bf, &p, em.empty() ? NULL : &em[0], ne);
    }
}

struct TFluid;
static void UpdateBounds(TFluid* tf);
static void FixDensity(TFluid* tf);

static void Stats(TScene* ts, LONGLONG now)
{
    if (!ts->window) ts->window = now;
    if ((now - ts->window) * g_qpcMs < 10000.0 || !ts->steps) return;
    unsigned nf = 0, np = 0;
    for (size_t i = 0; i < g_fluids.size(); i++) if (g_fluids[i]->ts == ts) { nf++; np += Bridge_FluidParticles(g_fluids[i]->bf); }
    MEMORYSTATUSEX ms; ms.dwLength = sizeof ms; GlobalMemoryStatusEx(&ms);
    g_log("gpu: scene %p: %u fluids, %u particles | collision copy: %u static, %u moving, %u skipped | sync %.2f ms, GPU wait avg %.2f ms max %.2f (%u steps) | address space free %u of %u MB",
          ts->s, nf, np, ts->nStatic, ts->nDyn, ts->nSkipped, ts->syncMs / ts->steps, ts->fetchMs / ts->steps, ts->fetchMax, ts->steps,
          (unsigned)(ms.ullAvailVirtual >> 20), (unsigned)(ms.ullTotalVirtual >> 20));
    for (size_t i = 0; i < g_fluids.size(); i++) if (g_fluids[i]->ts == ts) {
        const float* bb = g_fluids[i]->bb;
        { // what the renderer reads: value ranges in the game's particle buffer
            const BrFluid& p = g_fluids[i]->p; unsigned n = *p.numParticlesPtr;
            float lmin = 1e30f, lmax = -1e30f, dmin = 1e30f, dmax = -1e30f; int bad = 0;
            for (unsigned k = 0; k < n; k++) {
                const float* q = (const float*)((const char*)p.pos + k * p.posStride);
                if (!_finite(q[0]) || !_finite(q[1]) || !_finite(q[2])) bad++;
                if (p.life) { float v = *(const float*)((const char*)p.life + k * p.lifeStride); if (v < lmin) lmin = v; if (v > lmax) lmax = v; }
                if (p.density) { float v = *(const float*)((const char*)p.density + k * p.densityStride); if (v < dmin) dmin = v; if (v > dmax) dmax = v; }
            }
            g_log("  fluid %p buffer: %u particles (max %u), life %g..%g, density %g..%g, non-finite positions %d",
                  g_fluids[i]->stub, n, p.maxParticles, lmin, lmax, dmin, dmax, bad);
        }
        g_log("  fluid %p: %u particles, bounds %.1f %.1f %.1f .. %.1f %.1f %.1f", g_fluids[i]->stub, Bridge_FluidParticles(g_fluids[i]->bf),
              bb[0], bb[1], bb[2], bb[3], bb[4], bb[5]);
    }
    ts->syncMs = ts->fetchMs = ts->fetchMax = 0; ts->steps = 0; ts->window = now;
}

extern "C" void Gpu_OnSimulate(void* scene, float dt)
{
    Lock lk(g_mutex);
    TScene* ts = FindScene(scene);
    if (ts && dt > 0.f && _finite(dt))
        ts->elapsed = std::min(ts->elapsed + dt, ts->step * ts->maxSteps);
}

// PhysX 2.6.4 writes a real density for every particle (the game's fluid renderer
// relies on it: zero density there made Fueling Station crawl and then crash in
// the D3D9 renderer). In mixed mode the 2.8.4 GPU path writes 0 for every particle
// on the steps without SPH, so a fixed fill value made the sprites jump in size
// from frame to frame. Each particle keeps its last real density (by particle ID);
// particles with none yet get the fluid's mean, or the rest density.
static void FixDensity(TFluid* tf)
{
    const BrFluid& p = tf->p; if (!p.density || !p.numParticlesPtr) return;
    unsigned n = *p.numParticlesPtr; if (n > p.maxParticles) n = p.maxParticles;
    const unsigned dStride = p.densityStride ? p.densityStride : sizeof(float);
    const unsigned iStride = p.idStride ? p.idStride : sizeof(NxU32);
    auto density = [&](unsigned k) -> float& { return *(float*)((char*)p.density + k * dStride); };
    auto id = [&](unsigned k) -> NxU32 { return p.id ? *(const NxU32*)((const char*)p.id + k * iStride) : ~0u; };
    double sum = 0; unsigned known = 0;
    for (unsigned k = 0; k < n; k++) {
        const float v = density(k);
        if (!(v > 0.f) || !_finite(v)) continue;
        const NxU32 i = id(k);
        if (i < tf->lastDensity.size()) tf->lastDensity[i] = v;
        sum += v; ++known;
    }
    if (known == n) return;
    if (known) tf->meanDensity = (float)(sum / known);
    const float fallback = tf->meanDensity > 0.f ? tf->meanDensity : p.restDensity;
    for (unsigned k = 0; k < n; k++) {
        float& v = density(k);
        if (v > 0.f && _finite(v)) continue;
        const NxU32 i = id(k);
        const float last = i < tf->lastDensity.size() ? tf->lastDensity[i] : 0.f;
        v = last > 0.f ? last : fallback;
    }
}

extern "C" void Gpu_OnFetched(void* scene)
{
    Lock lk(g_mutex);
    TScene* ts = FindScene(scene);
    if (!ts || ts->elapsed + 0.000001f < ts->step) return;

    const LONGLONG started = Now();
    SyncActors(ts);
    SyncFluids(ts);
    ts->syncMs += (Now() - started) * g_qpcMs;
    while (ts->elapsed + 0.000001f >= ts->step) {
        ts->elapsed = std::max(0.f, ts->elapsed - ts->step);
        Bridge_Simulate(ts->bs, ts->step);
        const double ms = Bridge_Fetch(ts->bs);
        ts->fetchMs += ms;
        ts->fetchMax = std::max(ts->fetchMax, ms);
        ++ts->steps;
    }
    for (TFluid* tf : g_fluids) if (tf->ts == ts) {
        FixDensity(tf);
        UpdateBounds(tf);
    }
    Stats(ts, Now());
}

// Bounds the engine gets from getWorldBounds. Computed right after each twin step
// (the engine asks every frame, often while the twin is mid-step on its own
// thread), and never empty, inverted, non-finite or outside the scene bounds:
// the engine sizes its fluid rendering by them.
static void UpdateBounds(TFluid* tf)
{
    float bb[6];
    bool ok = Bridge_FluidBounds(tf->bf, bb) && Bridge_FluidParticles(tf->bf) > 0;
    for (int k = 0; k < 3 && ok; k++) ok = _finite(bb[k]) && _finite(bb[k + 3]) && bb[k] <= bb[k + 3];
    if (!ok) {
        const float* e = tf->em.empty() ? NULL : tf->em[0].pose;
        for (int k = 0; k < 3; k++) { float c = e ? e[9 + k] : 0.f; bb[k] = c - 0.5f; bb[k + 3] = c + 0.5f; }
    }
    const SceneInfo* si = Info(tf->ts->s);
    if (si && si->has) for (int k = 0; k < 3; k++) {
        if (bb[k] < si->bb[k]) bb[k] = si->bb[k];
        if (bb[k + 3] > si->bb[k + 3]) bb[k + 3] = si->bb[k + 3];
        if (bb[k] > bb[k + 3]) bb[k] = bb[k + 3];
    }
    memcpy(tf->bb, bb, sizeof bb); tf->haveBB = true;
}

// ---------------------------------------------------------------- lifetime
extern "C" void Gpu_BeforeReleaseFluid(void* scene, void* fluid)
{
    Lock lk(g_mutex);
    for (size_t i = 0; i < g_fluids.size(); i++) if (g_fluids[i]->stub == fluid) {
        TFluid* tf = g_fluids[i];
        Bridge_ReleaseFluid(tf->ts->bs, tf->bf);
        g_fluids.erase(g_fluids.begin() + i); delete tf;
        g_log("gpu: fluid %p released", fluid);
        return;
    }
}

static void DropScene(TScene* ts)
{
    for (size_t i = 0; i < g_fluids.size(); )
        if (g_fluids[i]->ts == ts) { Bridge_ReleaseFluid(ts->bs, g_fluids[i]->bf); delete g_fluids[i]; g_fluids.erase(g_fluids.begin() + i); }
        else i++;
    Bridge_ReleaseScene(ts->bs);   // releases the twin actors with it
    delete ts;
}

extern "C" void Gpu_BeforeReleaseScene(void* scene)
{
    Lock lk(g_mutex);
    for (size_t i = 0; i < g_sceneInfo.size(); i++) if (g_sceneInfo[i].s == scene) { g_sceneInfo.erase(g_sceneInfo.begin() + i); break; }
    for (size_t i = 0; i < g_scenes.size(); i++) if (g_scenes[i]->s == scene) {
        DropScene(g_scenes[i]); g_scenes.erase(g_scenes.begin() + i);
        g_log("gpu: game scene %p released, twin dropped", scene);
        return;
    }
}

extern "C" void Gpu_ReleaseAll(void)
{
    Lock lk(g_mutex);
    if (g_scenes.empty()) return;
    for (size_t i = 0; i < g_scenes.size(); i++) DropScene(g_scenes[i]);
    g_scenes.clear(); g_sceneInfo.clear();
    g_log("gpu: Saigon SDK released, all twins dropped");
}

extern "C" int Gpu_WorldBounds(void* fluid, void* out)
{
    Lock lk(g_mutex);
    TFluid* tf = FindFluid(fluid); if (!tf) return 0;
    if (!tf->haveBB) UpdateBounds(tf);   // (not stepped yet: the twin is idle)
    NxBounds3& b = *(NxBounds3*)out;
    b.min = NxVec3(tf->bb[0], tf->bb[1], tf->bb[2]); b.max = NxVec3(tf->bb[3], tf->bb[4], tf->bb[5]);
    return 1;
}

extern "C" int Gpu_IsBridged(void* fluid) { Lock lk(g_mutex); return FindFluid(fluid) != NULL; }
