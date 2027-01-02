# OpenBF2 (`subsubl/OpenBF2`)

This fork of [OpenBF2](https://github.com/OpenBF2) focuses on running **Battlefield 2 1.50** (and standalone mods such as **FH2**) natively on **64-bit Linux with Vulkan** — no Wine, no retail DLLs — while keeping the 32-bit Windows client and plugins building from the same source tree.

> **Upstream goal:** OpenBF2 reconstructs the Battlefield 2 1.50 engine from the shipped Windows and Linux binaries. Parts of the engine remain incomplete; see [AGENTS.md](AGENTS.md) and [docs/development.md](docs/development.md) for recovery rules and validation standards.

## Current Status

| Area | Status |
| --- | --- |
| **Native Linux x64 client (`bf2_client`)** | Builds and runs against 4 native plugins: `libRendDX9.so` (DXVK-Native + `vkd3d-shader 2.2`), `libSwiffPlayer.so`, `libBF2Audio.so`, `libTextureAtlasBuilder.so`. |
| **Effect runtime (`bf2fx` + `vkd3d-shader 2.2`)** | Default backend in `build_linux_plugins.py` (`--no-bf2fx` / `BF2_USE_BF2FX=0` falls back to `D3dx9EffectLinux.cpp`). Integrated from `kr4uzi/OpenBF2` via [`D3dx9EffectBf2fx.cpp`](Code/RendDX9Abi/D3dx9EffectBf2fx.cpp). Compiles **1,372 effects** on both `Dalian_plant` and FH2 `alam_halfa` with **0 shader failures**, **0 missing `.fx` parameters**, and **0 runtime refusals**. |
| **Vanilla BF2 (`Dalian_plant`, 1280×720, Max)** | Confirmed visually working on Vulkan with **`NVIDIA=1` hardware PCF shadows**: terrain, fog, sky, sun-flare occlusion, buildings, cranes, tank & road wheels, 1P gun, real-time vehicle/buggy dynamic shadows, tree leaves, zoom LOD, HUD, spawn menu, circular minimap, tank goggles border, and keyboard/mouse input. |
| **Forgotten Hope 2 (`mods/fh2`, `alam_halfa`)** | Confirmed playable on `bf2fx` with **1,372/1,372 effects (`fail=0`)**, zero crashes, Lee-Enfield + ammo counter, tents, stone walls, camouflage netting, British truck + dynamic shadow, desert haze, and minimap. |
| **32-bit Windows / Wine client** | Preserved intact and builds alongside the Linux x64 target. |

## Key Additions in This Fork

### 1. Native Linux x64 Vulkan Client & `bf2fx` Effect Runtime
- **`Code/BF2/Platform/Gfx/Effect/` (`bf2fx`):** Ported from `kr4uzi/OpenBF2` (`FxParser`, `FxBuild`, `FxStates`, `D3DAsm`, `Runtime`, `Cache`) to replace ad-hoc `.fx` parsing with a complete D3DX9 effect runtime.
- **`Code/RendDX9Abi/D3dx9EffectBf2fx.cpp`:** Linux `ID3DXEffect` adapter backed by `bf2fx` and `vkd3d-shader 2.2` (`VKD3D_SHADER_TARGET_D3D_BYTECODE`):
  - Preprocesses BF2 `.fx` files (including the pre-preprocess `SinglePointColor` `#if _LIGHTMAP_` guard).
  - Compiles HLSL to `d3dbc` with `VKD3D_SHADER_COMPILE_OPTION_BACKCOMPAT_ALLOW_HALF_GLOBALS` and `vs_2_0 → vs_3_0` fallback on `E9015`.
  - Assembles inline `asm { }` shaders natively with `bf2fx::assemble()`.
  - Parses `CTAB` reflection recursively (including `D3DXSHADER_TYPEINFO` struct members for `Lights[]`).
  - Persists compiled bytecode in `~/.cache/openbf2_d3dbc/` for fast restarts.
  - Maps `sh.object` IDs cleanly to D3D9 vertex/pixel shaders, implements `GetString()` for parameter blocks, clamps `knownF`/`knownI` constant uploads to `StateManager` limits (256 VS / 224 PS float4 regs), and saves/restores leaky DX9 render/sampler states across `BeginPass`/`EndPass`.
- **`Code/RendDX9Abi/D3dx9EffectLinux.cpp`:** Kept intact as the fallback backend when `--bf2fx` / `BF2_USE_BF2FX=1` is not set.

### 2. Confirmed x64 Rendering, Layout & Input Fixes
- **Real-time dynamic shadows (`NVIDIA=1` hardware PCF):**
  - Enabled `ObjectTemplate.castsDynamicShadow` (`0x800`) in `ObjectManagerConsole.cpp`.
  - Implemented `QuadPatch::gatherShadowRanges()` and x64-safe `TerrainShadowRange` records in `Terrain.h`, `QuadPatch.cpp`, and `TerrainDraw.cpp`.
  - Fixed x64 `__fastcall` dummy-`edx` parameter shifts across six geometry dispatch helpers in `XpLightManager.cpp`, pre-reserved shadow record storage to prevent dangling pointers, fixed `StaticMesh::m_dword34C` 32-bit pointer truncation, fixed `XpRenderRecordLayout` quality-3 flag offset (`0x495 → 0x4A9`), fixed `SkinnedMeshLodRecord::palettes` x64 offsets, fixed `BundledMesh::drawShadowMap()` null projection guard, fixed `DeviceCaps::d3d9` x64 offset, and fixed the TSM projective matrix typo (`projective.m[14] → m[12]`) in `calculateDirectionalShadowMatrix()`.
  - Added `dxvk.conf` (`d3d9.invariantPosition = True`, `d3d9.floatEmulation = Strict`) for `bf2_client` since upstream DXVK only auto-matches `BF2.exe`.
- **Lighting, HUD & minimap:**
  - Fixed 2× `CEXP` overexposure in `RaCommon.fx` (`PSVERSION=13`), implemented FX2 shader constant states `148..163` (fixes pitch-black shaded hills), implemented `GetAnnotation()`/`GetAnnotationByName()` and fixed 21 `D3DRS_*` IDs in `bf2fx`, read frame ordinal from `rawBase()+0x104` (sun-flare occlusion), and wired `texture2` mask handle for the circular minimap.
- **LOD & zoom (`Code/BF2/RendMisc/RenderView.cpp`):** Fixed inverted `m_zoom = cotFov / cotRef` calculation.
- **Global textures (`Code/BF2/RendDX9/RenderQueues.cpp`):** Removed dead `x64TexBuf` path so `HemiMap`, `SpecLUT64`, `NormalizationCube`, and shadow/water maps bind properly.
- **OverGrowth & foliage:** Typed `cellCentre(const OverGrowthCell*)` properly for x64 pointer scaling (fixed stretched sky triangles) and fixed `RaStreamDataEditable` `sizeof(void*)` stride.
- **Particles & tank entry:** Scrubbed destroyed instances from `m_renderBuckets[0..9]` and `psmReclassification` in `psmDrainDestroy()` (fixed tank-entry `SIGSEGV`) and widened `reserved13` to `std::intptr_t`.
- **Keyboard & graphics defaults:** Full SDL2 scancode-to-`IDKey_*` mapping (Esc, Shift, Ctrl, etc.) and Max-quality LOD scale seeding in `VideoOptions`.

### 3. Mod & Python 2.7 Compatibility
- **SwiffPlayer / `gameswf` (`Code/BF2/External/gameswf/gameswf_impl.cpp`):** Execute `DoInitAction` tags before placing sprites and drain `frame=0` actions in `on_event_load()`, fixing FH2 login/menu widget binding and map list rendering.
- **HUD & CLI login:** Dynamic fallback slots in `HudInformationLayer.cpp`, safe ignoring of unimplemented mod console bindings in `HudConsoleBindings.cpp`, and password-free `+playerName <name>` offline quick-login in `BF2Engine.cpp`.
- **Python 2.7.12 (`CMakeLists.txt`):** `BF2_PYTHON27_DIR` supported on both Linux x64 and Windows/`xwin-x86` builds for mods using Python 2.7 syntax and bytecode.

## Build & Run (Linux x64)

### Build `libRendDX9.so` (`bf2fx` default)
```bash
python3 /media/ator/Tera/OpenBF2_dev/build_linux_plugins.py --renddx9 --incremental
```
*(Pass `--no-bf2fx` or `BF2_USE_BF2FX=0` to build against the legacy `D3dx9EffectLinux.cpp` backend.)*

### Run Vanilla BF2 (`Dalian_plant`, 1280×720 Windowed)
```bash
cd "<path-to>/Battlefield 2"
DISPLAY=:1 DXVK_WSI_DRIVER=SDL2 BF2_RENDDX9_FRONTIER=continue \
  BF2_AUTO_MAP=Dalian_plant BF2_AUTO_JOIN=1 BF2_AUTO_SPAWN=1 \
  /home/ator/OpenBF2/out/build/linux-x64-py27/bin_linux/bf2_client \
  +modPath mods/bf2 +multi 1 +fullscreen 0 +szx 1280 +szy 720
```
*(For Wine / 32-bit Windows builds, include native `d3dx9_24=n,b;d3dx9_25=n,b` alongside `d3d9=n,b;dinput8=n,b` in `WINEDLLOVERRIDES`.)*

## Known Open Items
- Investigate the slightly brighter terrain patch around the trenches/stone wall in FH2 `alam_halfa` (lightmap / `TerrainShader_Hi.fx` `p7` interaction).
- `DecalObject::getTerrainPatch()` / `Heightmap::getWaterLevelFromGrid()` rare `SIGSEGV`s on extended play sessions.
- `binkw32.dll` movie playback (intro/menu `.bik` files) has no native decoder yet.
- Move developer-machine DXVK/vkd3d paths in `build_linux_plugins.py` into CMake cache variables.

## Documentation

- [Vulkan native porting notes](docs/vulkan-native-porting-notes.md): component substitutions, milestone ledger, and open frontier.
- [Getting started](docs/getting-started.md): toolchains, build targets, and runtime setup.
- [Building](docs/building.md): CMake targets and build checks.
- [Engine architecture](docs/architecture.md): image boundaries, source layout, and lifecycle.
- [Development guide](docs/development.md): recovery evidence, code conventions, and validation.
- [Documentation index](docs/README.md): full list of engineering guides.

## Contributing & Credits

This fork builds on upstream **OpenBF2** and integrates the `bf2fx` effect runtime from **`kr4uzi/OpenBF2`**. See [AGENTS.md](AGENTS.md) and [docs/development.md](docs/development.md) for working rules, binary-recovery requirements, and PR guidelines.
