// Stand-in for the game's KT_Game.dll. It imports the game's 2.4.1 NxCooking.dll
// the same way, so the loader's import hook applies to it.
extern "C" __declspec(dllimport) bool __cdecl NxInitCooking(void*, void*);
extern "C" __declspec(dllimport) bool __cdecl NxCookTriangleMesh(const void* desc, void* stream);

extern "C" __declspec(dllexport) bool __cdecl TestInitCooking() { return NxInitCooking(nullptr, nullptr); }
extern "C" __declspec(dllexport) bool __cdecl TestCookTriangleMesh(const void* desc, void* stream) {
    return NxCookTriangleMesh(desc, stream);
}
