# OpenBF2 (`subsubl/OpenBF2`)

This fork of [OpenBF2](https://github.com/OpenBF2) focuses on running **Battlefield 2 1.50** (and standalone mods such as **FH2**) natively on **64-bit Linux with Vulkan** — no Wine, no retail DLLs — while keeping the 32-bit Windows client and plugins building from the same source tree.

> **Upstream goal:** OpenBF2 reconstructs the Battlefield 2 1.50 engine from the shipped Windows and Linux binaries. Parts of the engine remain incomplete; see [AGENTS.md](AGENTS.md) and [docs/development.md](docs/development.md) for recovery rules and validation standards.

## Current Status

| Area | Status |
| --- | --- |
| **Native Linux x64 client (`bf2_client`)** | Builds and runs against 4 native plugins: `libRendDX9.so` (DXVK-Native + `vkd3d-shader 2.2`), `libSwiffPlayer.so`, `libBF2Audio.so`, `libTextureAtlasBuilder.so`. |
| **Effect runtime (`bf2fx` + `vkd3d-shader 2.2`)** | Integrated from `kr4uzi/OpenBF2` via [`D3dx9EffectBf2fx.cpp`](Code/RendDX9Abi/D3dx9EffectBf2fx.cpp). Compiles **1,372 effects** on `Dalian_plant` with **0 shader failures**, **0 missing `.fx` parameters**, and **0 runtime refusals** (with `~/.cache/openbf2_d3dbc/` disk cache and inline `asm { }` support via `bf2fx::assemble()`). |
| **Vanilla BF2 (`Dalian_plant`, 1280×720, Max)** | Confirmed visually working on Vulkan: terrain, sky, buildings, cranes, tank & wheels, 1P gun, underside/shadows/highlights, tree leaves, zoom LOD, tank goggles HUD border, and keyboard/mouse input. |
| **Forgotten Hope 2 (`mods/fh2`)** | Main menu renders live on Vulkan; Python 2.7.12 support, `gameswf` widget binding fixes, and custom mod HUD console tolerances are in place. Full re-test of `alam_halfa` on the new `bf2fx` runtime is next. |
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

### Build `libRendDX9.so` with `bf2fx`
```bash
python3 /media/ator/Tera/OpenBF2_dev/build_linux_plugins.py --renddx9 --incremental --bf2fx
```
*(Omit `--bf2fx` to build against the legacy `D3dx9EffectLinux.cpp` backend.)*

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
- `DecalObject::getTerrainPatch()` `SIGSEGV` when placing a terrain decal (seen in `Dalian_plant` after ~49s).
- Re-test FH2 (`alam_halfa`) on the new `bf2fx` runtime.
- `binkw32.dll` movie playback (intro/menu `.bik` files) has no native decoder yet.
- Make `--bf2fx` the default in `build_linux_plugins.py` once FH2 is verified, and move developer-machine DXVK/vkd3d paths into CMake cache variables.

## Documentation

- [Vulkan native porting notes](docs/vulkan-native-porting-notes.md): component substitutions, milestone ledger, and open frontier.
- [Getting started](docs/getting-started.md): toolchains, build targets, and runtime setup.
- [Building](docs/building.md): CMake targets and build checks.
- [Engine architecture](docs/architecture.md): image boundaries, source layout, and lifecycle.
- [Development guide](docs/development.md): recovery evidence, code conventions, and validation.
- [Documentation index](docs/README.md): full list of engineering guides.

## Contributing & Credits

This fork builds on upstream **OpenBF2** and integrates the `bf2fx` effect runtime from **`kr4uzi/OpenBF2`**. See [AGENTS.md](AGENTS.md) and [docs/development.md](docs/development.md) for working rules, binary-recovery requirements, and PR guidelines.
