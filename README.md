# Bet on Soldier trilogy PhysX fix

This project restores the legacy PhysX fluid effects on modern Windows. It supports **Bet on Soldier 1.3** and **Blood of Sahara** (PhysX 2.4.1) and **Black Out Saigon** (PhysX 2.6.3). Use a game build with the AGEIA effects, such as the base game's 1.3 build. The base game's Steam 1.2 executable lacks the fluid code.

## Build and install

1. Install Visual Studio with the Desktop development with C++ workload and a Windows SDK.
2. Obtain the PhysX [2.6.4 SDK headers](https://github.com/akw0088/PhysX_2.6.4_SDK) and [2.8.4 SDK headers](https://github.com/q4a/physx-sdk2.8.4-win). Open an **x86 Native Tools Command Prompt for Visual Studio**. Set `BOS_SDK264` and `BOS_SDK284` to the respective `SDKs` directories, each containing `Foundation` and `Physics`, and run `build.cmd`.
3. Install the NVIDIA PhysX legacy runtime components used by the games. The loader uses the installed 2.4.1 and 2.6.3 cores and the 2.6.3 cooking library. The GPU companion also uses NVIDIA's common PhysX loader, the 2.8.4 engine and the 2.8.3 cooking library. GPU fluids require an NVIDIA driver and GPU that support the runtime's 32-bit CUDA path.
4. Close the game. Back up the original `PhysXLoader.dll` beside `BoS.exe` if it exists. Copy the built `PhysXLoader.dll` and `BoSPhysXGpu284.dll` into that folder. To undo the installation, restore the original loader or remove the added loader if there was none, and remove the companion DLL.

In **Bet on Soldier 1.3** and **Blood of Sahara**, enable **Fluids Quality** under Options → Graphics. In **Black Out Saigon**, the options also include **PhysX Hardware** and **Dynamic Foliage**. Saigon uses its original 2.6.3 simulation for cloth. The companion uses 2.8.4 for GPU fluids. Check `BoS-PhysX.log` beside the executable to see which backend loaded. Each launch appends to the log. Once it passes 1 MB, the loader moves it to `BoS-PhysX.prev.log` and starts a new one.

GPU fluids are enabled by default when the runtime supports them. To use CPU fluids, put `BoS-PhysX.ini` beside the executable and restart:

```ini
[PhysX]
Gpu=0
```

## Fullscreen startup

Bet on Soldier 1.3 and Blood of Sahara launched in exclusive fullscreen when their release settings matched the desktop's native display mode. The verified mode was **3440×1440 at 144 Hz** on Windows 11. Use the resolution and refresh rate configured for your own display. Black Out Saigon already launched in fullscreen and needs no change for this workaround.

Close the games, then run the script in PowerShell from the repository. Use an elevated PowerShell session if Windows requires it to write to the install directory.

```powershell
.\Set-Fullscreen.ps1 -InstallRoot 'C:\Program Files (x86)\Kylotonn Entertainment' `
    -Width 3440 -Height 1440 -RefreshRate 144
```

Use `-Game BetOnSoldier` or `-Game BloodOfSahara` for one title, or add `-WhatIf` to preview. The script writes `Fullscreen_Release`, `Width_Release`, `Height_Release` and `Refresh_Release` in the installed `Video.cfg` files. It keeps the original bytes in adjacent `Video.cfg.before-fullscreen` backups. To revert, close the game and copy the backup over `Video.cfg`.

### Launch at a different resolution

Use `Start-Fullscreen.ps1` when the game resolution differs from the current desktop mode. It switches the primary display before the game starts to avoid a Direct3D 9 reset during startup. On exit it restores the desktop mode and the four fullscreen settings. The launcher also applies a Windows fullscreen compatibility setting to the game process.

```powershell
.\Start-Fullscreen.ps1 -ListModes
.\Start-Fullscreen.ps1 -InstallRoot 'C:\Program Files (x86)\Kylotonn Entertainment' -Game BetOnSoldier -Width 2560 -Height 1440 -RefreshRate 144
.\Start-Fullscreen.ps1 -InstallRoot 'C:\Program Files (x86)\Kylotonn Entertainment' -Game BloodOfSahara -Width 1024 -Height 768 -RefreshRate 60
```

Keep the two PowerShell scripts together. Use a mode reported by `-ListModes`, and restart through the launcher to change resolution. If you omit `-RefreshRate`, the launcher chooses the available rate closest to the current desktop rate. Both titles were verified at 2560×1440 at 144 Hz and 1024×768 at 60 Hz. The monitor or GPU settings control how a smaller mode is scaled on the panel.


### Change resolution in-game

Bet on Soldier 1.3 and Blood of Sahara can use the [DXVK 2.7.1 release](https://github.com/doitsujin/dxvk/releases/tag/v2.7.1) to handle the Direct3D 9 reset when changing fullscreen resolution. DXVK 2.7.1 also renders the flamethrower glow point sprites. In a render test, those sprites did not draw with DXVK 3.2. With the game closed, back up any existing `d3d9.dll` beside `BoS.exe`, then copy the release's `x32/d3d9.dll` into that folder. DXVK uses Vulkan and requires a compatible graphics driver. The PhysX loader and GPU companion install separately.

The stock configuration was verified on Windows 11 with an RTX 4080 SUPER. Both games' resolution-change routine switched between 3440×1440, 2560×1440, and 1024×768 while the game was running. To revert, restore the old `d3d9.dll` if there was one, or remove the added DLL.


## Flame glow

`Install-FlameGlow.ps1` gives the flamethrower and the fire grenade the red-orange glow seen in AGEIA's Bet on Soldier video. With the script, the glow shows from the nozzle onward instead of only on fluid that has come to rest. The script works for Bet on Soldier 1.3 and Blood of Sahara. Close the game and run:

```powershell
.\Install-FlameGlow.ps1 -InstallRoot 'C:\Program Files (x86)\Kylotonn Entertainment'
```

`-Game BetOnSoldier` or `-Game BloodOfSahara` patches one game only. `-Uninstall` removes the changes. The first run keeps the original files with the extension `.before-flame-glow`.

The glow is the post pass `bostest2_glow1.fef`: point sprites of `ef_flare5.tga`, drawn by the `LAYER_HUB` technique in `FluidRender.fx` with a modulate-2x blend. The flare texture is neutral grey with a warm centre, so the glow comes from many overlapping sprites. `LAYER_HUB` multiplies each sprite's size by `2·(FluidLife − life) + 0.05`. `NxFluidRender.dll` sets `FluidLife` to a constant 4 s. Fire particles start with 5 s of life, so for about the first second the sprite size is zero or negative, and only fluid that has come to rest glowed. The script adds a `LAYER_HUB_FIRE_RIM` technique to `FluidRender.fx`. It sizes each sprite as a fully aged `LAYER_HUB` sprite at any age (`FLAME_GLOW_SIZE`, 3.5 against `LAYER_HUB`'s 3), and adds a red rim pass (`FLAME_RIM_COLOR`). The script then creates `bostest2_flame_rim.fef` from `bostest2_glow1.fef` with that technique, and points `bostest2.fef` (flamethrower) and `bostest23.fef` (fire grenade) to it. Acid and gas are unchanged. Black Out Saigon has a different `FluidRender.fx` and is not patched. The glow from the nozzle onward was confirmed in Bet on Soldier on 2026-12-03.

## Verification

After building, run these commands from the same x86 tools prompt:

- `tests\test-legacy.cmd` checks 2.4.1 emission, particle writeback, ground collision and SDK recreation.
- `tests\test-level-collision.cmd` checks a cooked floor mesh through the base game's cooking import, including reversed triangle winding. If the base game is installed outside the default directory, set `BOS_GAME_DIR` to its installation folder.
- `tests\test-saigon.cmd` checks 2.6.3 cooking, CPU cloth and GPU fluid emission, density and cooked-floor collision at a 240 FPS game tick.
- `tests\test-gpu-fire.cmd` exercises emission directly through the built GPU companion.
- `tests\gas-density.exe <loader>` simulates the hallucinogen gas grenade and reports its density and sprite opacity over the cloud's life (see [Hallucinogen gas](#hallucinogen-gas)).

The original game and Blood of Sahara were play-tested with GPU fluids. Saigon's fluid path was verified in the harness. A live Saigon campaign fluid effect remains to be verified.


## Legacy simulation and collision details

### Fixed fluid stepping

The game passes its real frame time to `simulate` (0.003 to 0.06 s were observed). Passing that straight to the CPU fluid scene made the 2.6.3 emitters frame-rate dependent. At 250 fps the flamethrower jet left about three times faster and emitted about 50% more particles than at 60 fps. `Fetch` now accumulates frame time and advances the fluid scene in whole steps of the game's `maxTimestep` (1/60 s, at most `maxIter` per frame), as the AGEIA hardware did. The twin scene uses variable timing, so each call is exactly one step. `tests\flame-speed.cpp` emits the flamethrower fluid with the values the game passes (`bostest2.fef` scaled by its `fluidScaleFactor` of 10.16: velocity 818.8, rest spacing 1/0.869). It prints the jet front over one second, which should match at any frame-time argument.

### Level collision

The game disables the scene ground plane, so without level geometry the fluid particles fall through the world. The loader mirrors static collision into each CPU fluid scene:

- `KT_Game.dll` imports `NxCookTriangleMesh` from the game's 2.4.1 `NxCooking.dll`. The loader redirects that import and copies each successfully cooked vertex and index list.
- 2.4.1 SDK slot 8 (`createTriangleMesh(NxStream&)`, RVA `0xBC8D0`) binds the copied geometry to the new mesh pointer.
- 2.4.1 scene slot 5 (`createActor`, RVA `0xC7730`) reads the actor descriptor. Static actors (body pointer at `+0x30` is null) are recreated in the 2.6.3 fluid scene. Their mesh, box, sphere, capsule and plane shapes are kept, and trigger and convex shapes are skipped. Meshes are re-cooked with the 2.6.3 `PhysXCooking.dll`.

2.4.1 layouts, taken from the game's own compiled code:
- **`NxActorDesc`:** `globalPose` +0, `body` +0x30, `type` +0x48 (1), `shapes` begin/end/capacity +0x4C/+0x50/+0x54.
- **`NxShapeDesc`:** vtable (`dtor`, `setToDefault`, `isValid`), `type` +0x04, `localPose` +0x08, `shapeFlags` +0x38, type-specific data from +0x68.
- **`NxTriangleMeshDesc`:** `numVertices`, `numTriangles`, `pointStrideBytes`, `triangleStrideBytes`, `points`, `triangles`, `flags`, with offsets +0x00 to +0x18.
- **SDK vtable:** slot 24 is `getFoundationSDK`. 2.4.1 has no `getNbPPUs`.

### Density for new particles

The flamethrower and most effects use `NX_F_MIXED_MODE`. The 2.6.3 CPU solver alternates SPH steps with steps without particle interaction, and particles emitted on those steps are written with density 0 until the next SPH step. The game's fluid renderer uses density, so the newest particles at the nozzle blinked every other step, and the muzzle stream pulsed. The AGEIA hardware always wrote a density. After each fluid step, `FillMissingDensity` gives any zero-density particle the mean density of that fluid. `flame-speed.exe <loader> 0.0166667 density` prints the zero-density count per step, which should stay at 0.

The GPU fluids have the same gap, and every particle on the steps without SPH gets density 0. The Bet on Soldier, Blood of Sahara and Saigon GPU paths fill these gaps by particle ID with each particle's last real density. Particles that have no real density yet get the fluid's mean. If the game doesn't request particle IDs, the loader writes them to a buffer of its own. Previously, Saigon filled the gaps with the rest density. `test-saigon.cmd` showed about half of a mixed-mode fluid's particles stuck at that one value, so they were drawn at one fixed sprite size. The test now fails if more than 10% stay there.

Each bridge call that changes the GPU scene first waits for the step in flight, and that wait writes the game's particle buffers. In Bet on Soldier and Blood of Sahara, the game can create or release an actor, a fluid or write buffers between frames. `SettleGpu` collects the step first through the same path as `Fetch`, so the density fix runs and the fluids don't blink for a frame.

### Hallucinogen gas

The gas grenade (`hallu_explo.fef`) and the gas launcher's hallucinogen mode (`hallu.fef`) are the only pure SPH fluids. They use a constant-flow-rate emitter and rise under a fluid acceleration of +7.4 (×10.16 in game units). `FluidRender.fx` sizes and fades each sprite by its density, so a puff with too low a density is drawn nearly invisible. Once per simulated second, the loader logs each SPH fluid to `BoS-PhysX.log` with its particle count, density range, mean sprite opacity, count of nearly invisible puffs, and height, plus the cloud's lifetime and peak count when it disappears.

`tests\gas-density.cpp` emits the grenade gas with the values the game passes and prints the same figures. With the original `.fef` values it reports about 59 particles, a median density near 350 on the GPU and 420 on the CPU, no invisible puffs, and a cloud rising about 10 m in 7 s. An in-game grenade on 2026-12-03 logged the same: 59 particles, and the cloud was gone after 8.4 s. The overrides `GAS_RATE`, `GAS_EMIT`, `GAS_EMAX`, `GAS_FMAX`, `GAS_SIZE` and `GAS_VEL` (in game units) try other emitter settings.

The original gas cloud is sparse. For a fuller grenade cloud, change the emitter block of `hallu_explo.fef` as follows:
- `Psf_rate`: 40 → 200
- `Psf_maxParticles`: 200 → 300
- `Psf_dimensionX` and `Psf_dimensionY`: 0.655 → 1.31

That gives about 296 puffs at the original sprite size. Raising only the rate packs the puffs closer, which raises their density and halves their sprite size, so the cloud doesn't grow. Keep the file's CRLF line endings when editing it.

### Moving objects

Every game actor with a body (dynamic or kinematic) gets a kinematic copy in the fluid scene. Its mass comes from the body (mass 1, unit inertia), so mesh shapes need no mass computation. Before each fixed fluid step, `SyncMovers` reads the game actor's pose through 2.4.1 actor slot 9 (`getGlobalPose`, which returns through a hidden pointer) and calls `moveGlobalPose`. That gives the copy a real velocity, so fluid collides with it as with a moving object. The first sync after the fluid scene has been idle uses `setGlobalPose`, so a large jump is not turned into a huge velocity. Scene slot 6 (`releaseActor`, RVA `0xC8550`) is hooked before `createActor`, and it removes a moving or static copy before the game actor is freed. Planes on moving actors are skipped, and convex shapes are skipped everywhere. The level-unload summary reports skipped moving shapes by type. On 2026-12-02 a Trenches match mirrored 11 moving actors, and none of their shapes were skipped.

Characters are among these moving actors. Bos.dll gives each one a `Physics::CAPSULE`, and KT_Game creates it as a kinematic capsule (radius 4, height 3, in game decimetres). On 2026-12-03 a campaign session logged 116 character capsules, and their copies followed the walking characters. Fire splashed off NPCs in play. The game creates characters at the origin and then places them, so a copy's first sync, or any jump of more than 6 m in one sync, uses `setGlobalPose`. A kinematic move would sweep the copy across the level at huge speed for one step and fling any fluid in its path. The conversion of moved static actors (`ConvertMovedStatics`) is kept for other content. No small static actors were seen in that session.

2.4.1 `NxBodyDesc` uses the 2.6 order (`CCDMotionThreshold` at +0x68, `flags` at +0x6C). With shapes and a body, the core requires either actor density > 0 with zero body mass and inertia, or density 0 with mass and inertia set. `tests\moving-collision.cpp` creates a dynamic box away from a particle's path and teleports it into the path each frame with `setGlobalPose`. The particle must bounce off it. After `releaseActor`, a new particle must fly straight through.

`tests\test-level-collision.cmd` builds a stand-in `KT_Game.dll` that cooks through the game's real `NxCooking.dll`, then creates a static floor mesh the way the game does. A particle over the floor must come to rest on it, and one beside the floor must fall past it. On 2026-12-02 an installed Bet on Soldier multiplayer map (CargoBay) mirrored about 266k triangles at load, and fire, acid and gas fluids were created during play with no bridge errors.
