#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <intrin.h>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include "Legacy241.h"
#include "SaigonGpu.h"

extern "C" void* __cdecl ShimNxGetCookingLib(unsigned version);

#pragma comment(lib, "advapi32.lib")

namespace {
constexpr unsigned Version241 = 0x02040100;
constexpr unsigned Version263 = 0x02060300;
constexpr unsigned Version262 = 0x02060200;

// RVAs for NVIDIA PhysX Legacy System Software's 32-bit 2.6.3 core.
constexpr unsigned CreateSceneRva = 0x11DB30;
constexpr unsigned HardwareVersionRva = 0x11C550;
constexpr unsigned PpuCountRva = 0x11C570;
constexpr unsigned SceneTableRva = 0x237438;
constexpr unsigned CreateFluidRva = 0x12E3B0;
constexpr unsigned CreateClothRva = 0x12FD70;

using CreateObject = void* (__fastcall*)(void*, void*, const void*);
using GetHardware = unsigned (__fastcall*)(void*, void*);
using GetInterface = void* (__cdecl*)();

HMODULE core;
unsigned coreVersion;
HMODULE cooking262;
HMODULE cooking263;
HANDLE logFile = INVALID_HANDLE_VALUE;
wchar_t settingsPath[MAX_PATH];
CreateObject originalCreateScene;
CreateObject originalCreateFluid;
CreateObject originalCreateCloth;
GetHardware originalHardwareVersion;
GetHardware originalPpuCount;
bool enableEffects;
bool saigonGpu;
bool LoadGpuModule();

void Log(const char* format, ...) {
    if (logFile == INVALID_HANDLE_VALUE) return;
    char line[1024];
    va_list args;
    va_start(args, format);
    int count = _vsnprintf_s(line, sizeof(line) - 2, _TRUNCATE, format, args);
    va_end(args);
    if (count < 0) count = static_cast<int>(strlen(line));
    line[count++] = '\r';
    line[count++] = '\n';
    DWORD written;
    WriteFile(logFile, line, count, &written, nullptr);
}

HMODULE LoadEngine(unsigned version, const wchar_t* name) {
    wchar_t base[MAX_PATH];
    DWORD bytes = sizeof(base);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\AGEIA Technologies",
                     L"PhysXCore Path", RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ,
                     nullptr, base, &bytes) != ERROR_SUCCESS) {
        Log("PhysXCore Path is missing from the 32-bit AGEIA registry");
        return nullptr;
    }
    wchar_t path[MAX_PATH];
    if (swprintf_s(path, L"%ls\\v%u.%u.%u\\%ls", base, version >> 24,
                   (version >> 16) & 255, (version >> 8) & 255, name) < 0) return nullptr;
    HMODULE module = LoadLibraryExW(path, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!module) Log("LoadLibrary failed for %ls (%lu)", path, GetLastError());
    else Log("Loaded %ls", path);
    return module;
}

unsigned Rva(const void* address) {
    return static_cast<unsigned>(reinterpret_cast<uintptr_t>(address) -
                                 reinterpret_cast<uintptr_t>(core));
}

bool CalledFromGame(const void* address) {
    HMODULE caller = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                            GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(address), &caller)) return false;
    return caller == GetModuleHandleW(nullptr) || caller == GetModuleHandleW(L"KT_Game.dll") ||
           caller == GetModuleHandleW(L"Bos.dll") || caller == GetModuleHandleW(L"Bos_Release.dll");
}

template<class Function>
bool Patch(void** table, unsigned index, unsigned expected, Function hook, Function& original) {
    void* replacement = reinterpret_cast<void*>(hook);
    if (table[index] == replacement) return true;
    if (Rva(table[index]) != expected) {
        Log("Slot %u expected %X, got %X", index, expected, Rva(table[index]));
        return false;
    }
    DWORD previous;
    if (!VirtualProtect(table + index, sizeof(void*), PAGE_READWRITE, &previous)) return false;
    original = reinterpret_cast<Function>(table[index]);
    InterlockedExchangePointer(table + index, replacement);
    DWORD ignored;
    VirtualProtect(table + index, sizeof(void*), previous, &ignored);
    return true;
}

using Release263 = void (__fastcall*)(void*, void*, void*);
using Simulate263 = void (__fastcall*)(void*, void*, float);
using Fetch263 = bool (__fastcall*)(void*, void*, unsigned, bool, unsigned*);
using Bounds263 = void (__fastcall*)(void*, void*, void*);
Release263 original263ReleaseFluid, original263ReleaseScene;
Simulate263 original263Simulate;
Fetch263 original263Fetch;
Bounds263 original263Bounds;

void __fastcall Release263Fluid(void* scene, void*, void* fluid) {
    Gpu_BeforeReleaseFluid(scene, fluid);
    original263ReleaseFluid(scene, nullptr, fluid);
}

void __fastcall Release263Scene(void* sdk, void*, void* scene) {
    Gpu_BeforeReleaseScene(scene);
    original263ReleaseScene(sdk, nullptr, scene);
}

void __fastcall Simulate263Scene(void* scene, void*, float dt) {
    original263Simulate(scene, nullptr, dt);
    Gpu_OnSimulate(scene, dt);
}

bool __fastcall Fetch263Scene(void* scene, void*, unsigned status, bool block, unsigned* error) {
    bool ready = original263Fetch(scene, nullptr, status, block, error);
    if (ready && (status & 1u)) Gpu_OnFetched(scene);
    return ready;
}

void __fastcall Bounds263Fluid(void* fluid, void*, void* bounds) {
    if (!Gpu_WorldBounds(fluid, bounds)) original263Bounds(fluid, nullptr, bounds);
}

void* __fastcall CreateFluid(void* scene, void*, const void* descriptor) {
    if (!enableEffects)
        return originalCreateFluid(scene, nullptr, descriptor);

    // PhysX 2.6.3 supports software fluids through the same NxFluid interface.
    // A software fluid cannot be assigned to an AGEIA fluid compartment.
    unsigned copy[0x128 / sizeof(unsigned)];
    memcpy(copy, descriptor, sizeof(copy));
    const bool hardware = (copy[0x104 / 4] & 0x10u) || copy[0x110 / 4] || copy[0x114 / 4];
    if (saigonGpu) {
        void* stub = Gpu_CreateFluid(scene, nullptr, descriptor, originalCreateFluid);
        if (stub) {
            Patch(*static_cast<void***>(stub), 55, 0xF91E0, Bounds263Fluid, original263Bounds);
            return stub;
        }
    }
    if (!hardware) return originalCreateFluid(scene, nullptr, descriptor);
    copy[0x104 / 4] &= ~0x10u;
    copy[0x110 / 4] = 0;
    copy[0x114 / 4] = 0;
    void* fluid = originalCreateFluid(scene, nullptr, copy);
    static LONG reported;
    if (InterlockedIncrement(&reported) <= 12)
        Log("createFluid HW -> CPU: %p, maxParticles=%u", fluid, copy[0x3C / 4]);
    return fluid;
}

void* __fastcall CreateCloth(void* scene, void*, const void* descriptor) {
    const auto words = static_cast<const unsigned*>(descriptor);
    if (!enableEffects || (!(words[0xE8 / 4] & 0x2000u) && !words[0xF4 / 4]))
        return originalCreateCloth(scene, nullptr, descriptor);

    unsigned copy[0xF8 / sizeof(unsigned)];
    memcpy(copy, descriptor, sizeof(copy));
    copy[0xE8 / 4] &= ~0x2000u;
    copy[0xF4 / 4] = 0;
    void* cloth = originalCreateCloth(scene, nullptr, copy);
    static unsigned reported = 0;
    if (reported++ < 12) Log("createCloth HW -> CPU: %p", cloth);
    return cloth;
}

void* __fastcall CreateScene(void* sdk, void*, const void* descriptor) {
    const unsigned requested = static_cast<const unsigned*>(descriptor)[0x30 / 4];
    const bool convert = enableEffects && requested == 1;
    unsigned software[0x78 / sizeof(unsigned)];
    if (convert) {
        memcpy(software, descriptor, sizeof(software));
        software[0x30 / 4] = 0;
        descriptor = software;
    }
    void* scene = originalCreateScene(sdk, nullptr, descriptor);
    Log("createScene mode=%u%s -> %p", requested, convert ? " (CPU)" : "", scene);
    if (scene && enableEffects) {
        auto table = *static_cast<void***>(scene);
        if (Rva(table) == SceneTableRva) {
            Patch(table, 90, CreateFluidRva, CreateFluid, originalCreateFluid);
            Patch(table, 99, CreateClothRva, CreateCloth, originalCreateCloth);
            if (saigonGpu) {
                const bool hooked = Patch(table, 91, 0x12C050, Release263Fluid, original263ReleaseFluid) &&
                                    Patch(table, 104, 0x128140, Simulate263Scene, original263Simulate) &&
                                    Patch(table, 106, 0x12D400, Fetch263Scene, original263Fetch);
                if (hooked) Gpu_OnSceneCreated(scene, descriptor);
                else saigonGpu = false;
            }
        } else {
            Log("Unexpected scene vtable %X", Rva(table));
        }
    }
    return scene;
}

unsigned __fastcall HardwareVersion(void* sdk, void*) {
    unsigned actual = originalHardwareVersion(sdk, nullptr);
    if (!enableEffects || actual || !CalledFromGame(_ReturnAddress())) return actual;
    return 1;
}

unsigned __fastcall PpuCount(void* sdk, void*) {
    unsigned actual = originalPpuCount(sdk, nullptr);
    if (!enableEffects || actual || !CalledFromGame(_ReturnAddress())) return actual;
    return 1;
}

using SdkRelease = void (__fastcall*)(void*, void*);
using ObjectRelease = void (__fastcall*)(void*, void*, void*);
using CountFluids = unsigned (__fastcall*)(void*, void*);
using ListFluids = void** (__fastcall*)(void*, void*);
using Simulate = void (__fastcall*)(void*, void*, float);
using Fetch = bool (__fastcall*)(void*, void*, unsigned, bool, unsigned*);

SdkRelease original241SdkRelease;
ObjectRelease original241SceneRelease;
ObjectRelease original241FluidRelease;
CountFluids original241FluidCount;
ListFluids original241FluidList;
Simulate original241Simulate;
Fetch original241Fetch;

void __fastcall Release241Sdk(void* sdk, void*) {
    Legacy241::ForgetAll();
    original241SdkRelease(sdk, nullptr);
}

void __fastcall Release241Scene(void* sdk, void*, void* scene) {
    Legacy241::ForgetScene(scene);
    original241SceneRelease(sdk, nullptr, scene);
}

void* __fastcall Create241Fluid(void* scene, void*, const void* desc) {
    void** fluids;
    unsigned count;
    if (!Legacy241::GetFluids(scene, &fluids, &count))
        return originalCreateFluid(scene, nullptr, desc);
    return Legacy241::CreateFluid(scene, *static_cast<const Legacy241::FluidDesc*>(desc));
}

void __fastcall Release241Fluid(void* scene, void*, void* fluid) {
    if (!Legacy241::ReleaseFluid(scene, fluid)) original241FluidRelease(scene, nullptr, fluid);
}

unsigned __fastcall Count241Fluids(void* scene, void*) {
    void** fluids;
    unsigned count;
    return Legacy241::GetFluids(scene, &fluids, &count) ? count : original241FluidCount(scene, nullptr);
}

void** __fastcall List241Fluids(void* scene, void*) {
    void** fluids;
    unsigned count;
    return Legacy241::GetFluids(scene, &fluids, &count) ? fluids : original241FluidList(scene, nullptr);
}

void __fastcall Simulate241(void* scene, void*, float dt) {
    original241Simulate(scene, nullptr, dt);
    Legacy241::Simulate(scene, dt);
}

bool __fastcall Fetch241(void* scene, void*, unsigned status, bool block, unsigned* error) {
    bool done = original241Fetch(scene, nullptr, status, block, error);
    if (done && (status & 1u)) Legacy241::Fetch(scene);
    return done;
}

CreateObject original241CreateActor;
CreateObject original241CreateMesh;
using CookMesh = bool (__cdecl*)(const void*, void*);
CookMesh original241Cook;

void* __fastcall Create241Actor(void* scene, void*, const void* desc) {
    void* actor = original241CreateActor(scene, nullptr, desc);
    if (actor && enableEffects) Legacy241::MirrorActor(scene, desc, actor);
    return actor;
}

ObjectRelease original241ReleaseActor;

void __fastcall Release241Actor(void* scene, void*, void* actor) {
    // The copy must go before the game actor, which SyncMovers reads every step.
    Legacy241::ForgetActor(scene, actor);
    original241ReleaseActor(scene, nullptr, actor);
}

void* __fastcall Create241Mesh(void* sdk, void*, const void* stream) {
    void* mesh = original241CreateMesh(sdk, nullptr, stream);
    if (enableEffects) Legacy241::BindMesh(mesh);
    return mesh;
}

bool __cdecl Cook241(const void* desc, void* stream) {
    const bool cooked = original241Cook(desc, stream);
    if (cooked && enableEffects) Legacy241::CaptureCookedMesh(desc);
    return cooked;
}

// Redirects one named import of a loaded module. Returns the previous target.
void* HookImport(HMODULE module, const char* dll, const char* name, void* hook) {
    if (!module) return nullptr;
    auto base = reinterpret_cast<const char*>(module);
    auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    auto nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
    const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return nullptr;
    for (auto entry = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress);
         entry->Name; ++entry) {
        if (_stricmp(base + entry->Name, dll) != 0) continue;
        auto names = reinterpret_cast<const IMAGE_THUNK_DATA32*>(
            base + (entry->OriginalFirstThunk ? entry->OriginalFirstThunk : entry->FirstThunk));
        auto slots = reinterpret_cast<IMAGE_THUNK_DATA32*>(const_cast<char*>(base) + entry->FirstThunk);
        for (; names->u1.AddressOfData; ++names, ++slots) {
            if (IMAGE_SNAP_BY_ORDINAL32(names->u1.Ordinal)) continue;
            auto byName = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData);
            if (strcmp(reinterpret_cast<const char*>(byName->Name), name) != 0) continue;
            void* previous = reinterpret_cast<void*>(static_cast<uintptr_t>(slots->u1.Function));
            if (previous == hook) return previous;
            DWORD protect;
            if (!VirtualProtect(&slots->u1.Function, sizeof(slots->u1.Function), PAGE_READWRITE, &protect))
                return nullptr;
            slots->u1.Function = static_cast<DWORD>(reinterpret_cast<uintptr_t>(hook));
            VirtualProtect(&slots->u1.Function, sizeof(slots->u1.Function), protect, &protect);
            return previous;
        }
    }
    return nullptr;
}

void HookGameCooking() {
    static const wchar_t* const games[] = {L"KT_Game.dll", L"KT_Game_Release.dll"};
    for (const wchar_t* game : games) {
        void* previous = HookImport(GetModuleHandleW(game), "NxCooking.dll", "NxCookTriangleMesh",
                                    reinterpret_cast<void*>(&Cook241));
        if (!previous) continue;
        if (previous != reinterpret_cast<void*>(&Cook241)) original241Cook = reinterpret_cast<CookMesh>(previous);
        Log("2.4.1 bridge: level mesh cooking hooked in %ls", game);
    }
}

void* __fastcall Create241Scene(void* sdk, void*, const void* descriptor) {
    unsigned software[0x58 / sizeof(unsigned)];
    auto words = static_cast<const unsigned*>(descriptor);
    unsigned requested = words[0x2C / 4];
    if (requested == 1) {
        memcpy(software, descriptor, sizeof(software));
        software[0x2C / 4] = 0;
        words = software;
    }
    void* scene = originalCreateScene(sdk, nullptr, words);
    if (scene) Legacy241::RegisterScene(scene, descriptor);
    Log("2.4.1 scene requested=%u, native CPU scene=%p", requested, scene);
    return scene;
}

bool LoadGpuModule() {
    HMODULE self = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&LoadGpuModule), &self)) return false;
    wchar_t path[MAX_PATH];
    DWORD length = GetModuleFileNameW(self, path, _countof(path));
    if (!length || length >= _countof(path)) return false;
    auto* leaf = wcsrchr(path, L'\\');
    if (!leaf || wcscpy_s(leaf + 1, _countof(path) - (leaf + 1 - path), L"BoSPhysXGpu284.dll")) return false;
    static HMODULE gpuModule;
    if (gpuModule) return true;
    gpuModule = LoadLibraryExW(path, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (gpuModule) return true;
    Log("GPU bridge unavailable at %ls (error %lu); using CPU fluids", path, GetLastError());
    return false;
}

bool Patch241(void** sdk) {
    auto scene = reinterpret_cast<void**>(reinterpret_cast<char*>(core) + 0x199380);
    if (Rva(sdk[1]) != 0xBB370 || Rva(sdk[4]) != 0xBC430 || Rva(sdk[5]) != 0xBB700 ||
        Rva(sdk[23]) != 0xBB4F0 || Rva(sdk[24]) != 0xBB3E0 ||
        Rva(scene[70]) != 0xCD450 || Rva(scene[71]) != 0xCAFB0 || Rva(scene[72]) != 0xC7660 ||
        Rva(scene[73]) != 0x13A60 || Rva(scene[82]) != 0xC7500 || Rva(scene[84]) != 0xCC640) {
        Log("2.4.1 bridge: unrecognized SDK or scene vtable");
        return false;
    }

    // GPU fluids are on unless BoS-PhysX.ini beside this DLL says [PhysX] Gpu=0.
    const bool allowGpu = GetPrivateProfileIntW(L"PhysX", L"Gpu", 1, settingsPath) != 0 && LoadGpuModule();
    if (!Legacy241::Initialize(LoadEngine(Version263, L"PhysXCore.dll"), Log, ShimNxGetCookingLib, allowGpu)) return false;
    HookGameCooking();
    // 2.4.1 has no getNbPPUs: slot 24 is getFoundationSDK, so it is left alone.
    // Scene slot 5 is createActor and SDK slot 8 is createTriangleMesh(NxStream&).
    // Scene slot 6 is releaseActor. The release hook goes in before createActor,
    // so no copy can exist whose game actor might be released unseen.
    // Primitive shapes need only the actor hooks. Triangle meshes also need the
    // game's cooking import and createTriangleMesh.
    if (Rva(scene[5]) != 0xC7730 || Rva(scene[6]) != 0xC8550 || Rva(sdk[8]) != 0xBC8D0)
        Log("2.4.1 bridge: collision hooks unavailable");
    else if (!Patch(scene, 6, 0xC8550, Release241Actor, original241ReleaseActor) ||
             !Patch(scene, 5, 0xC7730, Create241Actor, original241CreateActor))
        Log("2.4.1 bridge: collision hooks failed");
    else if (!original241Cook)
        Log("2.4.1 bridge: game cooking import not found, level meshes will not collide");
    else if (!Patch(sdk, 8, 0xBC8D0, Create241Mesh, original241CreateMesh))
        Log("2.4.1 bridge: mesh hook failed");
    return Patch(scene, 70, 0xCD450, Create241Fluid, originalCreateFluid) &&
           Patch(scene, 71, 0xCAFB0, Release241Fluid, original241FluidRelease) &&
           Patch(scene, 72, 0xC7660, Count241Fluids, original241FluidCount) &&
           Patch(scene, 73, 0x13A60, List241Fluids, original241FluidList) &&
           Patch(scene, 82, 0xC7500, Simulate241, original241Simulate) &&
           Patch(scene, 84, 0xCC640, Fetch241, original241Fetch) &&
           Patch(sdk, 1, 0xBB370, Release241Sdk, original241SdkRelease) &&
           Patch(sdk, 5, 0xBB700, Release241Scene, original241SceneRelease) &&
           Patch(sdk, 4, 0xBC430, Create241Scene, originalCreateScene) &&
           Patch(sdk, 23, 0xBB4F0, HardwareVersion, originalHardwareVersion);
}

void* CoreInterface(const char* name) {
    auto get = core ? reinterpret_cast<GetInterface>(GetProcAddress(core, name)) : nullptr;
    return get ? get() : nullptr;
}
}

extern "C" void* __cdecl ShimNxCreatePhysicsSDK(unsigned version, void* allocator, void* output,
                                          const void* descriptor, int* error) {
    if (version != Version263 && version != Version241) return nullptr;
    if (!core) {
        core = LoadEngine(version, L"PhysXCore.dll");
        if (core) coreVersion = version;
    }
    if (!core || coreVersion != version) {
        if (version == Version263 && error) *error = 1;
        return nullptr;
    }
    FARPROC entry = GetProcAddress(core, "NpCreatePhysicsSDK");
    using Create = void* (__cdecl*)(unsigned, void*, void*, const void*, int*);
    using Create241 = void* (__cdecl*)(unsigned, void*, void*, const void*);
    int localError = 0;
    void* sdk = nullptr;
    if (entry && version == Version241) {
        sdk = reinterpret_cast<Create241>(entry)(version, allocator, output, descriptor);
    } else if (entry) {
        sdk = reinterpret_cast<Create>(entry)(version, allocator, output, descriptor, &localError);
    }
    if (version == Version263 && error) *error = entry ? localError : 1;
    Log("createSDK %08X -> %p, error=%d", version, sdk, localError);
    if (!sdk) return nullptr;

    auto table = *static_cast<void***>(sdk);
    if (version == Version241) {
        if (Rva(table[23]) == 0xBB4F0) {
            wchar_t setting[8];
            const bool disabled = GetEnvironmentVariableW(L"BOS_PHYSX_DISABLE", setting, _countof(setting)) == 1 &&
                                  setting[0] == L'1';
            const auto hardware = reinterpret_cast<GetHardware>(table[23]);
            enableEffects = !disabled && hardware(sdk, nullptr) == 0 && Patch241(table);
            Log("2.4.1 bridge enabled=%d", enableEffects);
        }
        return sdk;
    }
    if (Rva(table[23]) == HardwareVersionRva) {
        wchar_t setting[8];
        const bool disabled = GetEnvironmentVariableW(L"BOS_PHYSX_DISABLE", setting, _countof(setting)) == 1 &&
                              setting[0] == L'1';
        const auto getHardware = reinterpret_cast<GetHardware>(table[23]);
        enableEffects = !disabled && getHardware(sdk, nullptr) == 0;
        saigonGpu = enableEffects && GetPrivateProfileIntW(L"PhysX", L"Gpu", 1, settingsPath) != 0 &&
                    LoadGpuModule() && Patch(table, 5, 0x11D010, Release263Scene, original263ReleaseScene);
        if (saigonGpu) Gpu_SetLog(Log);
        Log("Saigon effects=%d, GPU bridge=%d", enableEffects, saigonGpu);
    }
    if (enableEffects) {
        Patch(table, 4, CreateSceneRva, CreateScene, originalCreateScene);
        Patch(table, 23, HardwareVersionRva, HardwareVersion, originalHardwareVersion);
        Patch(table, 24, PpuCountRva, PpuCount, originalPpuCount);
    }
    return sdk;
}

extern "C" void __cdecl ShimNxReleasePhysicsSDK(void* sdk) {
    if (coreVersion == Version241) {
        auto instance = CoreInterface("NpGetPhysicsSDK");
        if (!instance) return;
        auto release = reinterpret_cast<SdkRelease>((*static_cast<void***>(instance))[1]);
        release(instance, nullptr);
        return;
    }
    if (!sdk || !core) return;
    auto release = reinterpret_cast<int (__cdecl*)(void*)>(GetProcAddress(core, "NpReleasePhysicsSDK"));
    if (release && release(sdk) == 0 && saigonGpu) Gpu_ReleaseAll();
}

extern "C" void* __cdecl ShimNxGetCookingLib(unsigned version) {
    if (version != Version262 && version != Version263) return nullptr;
    HMODULE& module = version == Version262 ? cooking262 : cooking263;
    if (!module) module = LoadEngine(version, L"PhysXCooking.dll");
    using GetCooking = void* (__cdecl*)(unsigned);
    auto get = module ? reinterpret_cast<GetCooking>(GetProcAddress(module, "NxGetCookingInterface")) : nullptr;
    return get ? get(version) : nullptr;
}

extern "C" void* __cdecl ShimNxGetFoundationSDK() { return CoreInterface("NpGetFoundationSDK"); }
extern "C" void* __cdecl ShimNxGetPhysicsSDKAllocator() { return CoreInterface("NpGetPhysicsSDKAllocator"); }
extern "C" void* __cdecl ShimNxGetPhysicsSDK() { return CoreInterface("NpGetPhysicsSDK"); }
extern "C" void* __cdecl ShimNxGetUtilLib() { return CoreInterface("NpGetUtilLib"); }

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(module);
        wchar_t path[MAX_PATH];
        DWORD length = GetModuleFileNameW(module, path, _countof(path));
        if (length && length < _countof(path)) {
            wchar_t* leaf = wcsrchr(path, L'\\');
            if (leaf && wcscpy_s(leaf + 1, _countof(path) - (leaf + 1 - path), L"BoS-PhysX.ini") == 0)
                wcscpy_s(settingsPath, path);
            if (leaf && wcscpy_s(leaf + 1, _countof(path) - (leaf + 1 - path), L"BoS-PhysX.log") == 0) {
                // Each launch appends, so a test session's runs stay together. Past
                // 1 MB the log moves to BoS-PhysX.prev.log (replacing the older one).
                WIN32_FILE_ATTRIBUTE_DATA info;
                if (GetFileAttributesExW(path, GetFileExInfoStandard, &info) &&
                    (info.nFileSizeHigh || info.nFileSizeLow > 1024 * 1024)) {
                    wchar_t previous[MAX_PATH];
                    if (wcscpy_s(previous, path) == 0 && wcscpy_s(previous + (leaf + 1 - path),
                                                                  _countof(previous) - (leaf + 1 - path), L"BoS-PhysX.prev.log") == 0)
                        MoveFileExW(path, previous, MOVEFILE_REPLACE_EXISTING);
                }
                logFile = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                      nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            }
        }
    } else if (reason == DLL_PROCESS_DETACH && logFile != INVALID_HANDLE_VALUE) {
        CloseHandle(logFile);
    }
    return TRUE;
}
