# Native 64-bit Linux Vulkan Client Porting Notes

> **Status:** Playable on vanilla BF2 (`Dalian_plant`, 1280×720, Max) with the native
> x86-64 Linux client (`bf2_client`, CMake target `bf2_linux_client`) and the ported
> `bf2fx` effect runtime (`e060139`). FH2 `alam_halfa` re-test and a terrain-decal crash
> fix are next. Build instructions live in [building.md](building.md#native-linux-x64-client-experimental);
> the working policy in [AGENTS.md](../AGENTS.md) governs every change here.

The retail client is 32-bit Windows: `BF2.exe` plus four DLL plugins on `d3d9.dll`,
`d3dx9_24/25.dll`, `BF2OpenAL.dll`, `binkw32.dll`, Win32 windowing/input and the
MSVC 2003 CRT. This port keeps the engine's Direct3D 9 code paths and rebuilds the
client and all four plugins natively for Linux x86-64, translating D3D9 to Vulkan
through DXVK-Native instead of replacing the renderer. The 32-bit Windows client and
its plugins remain intact and continue to build; both flavors share one source tree.

## Component substitutions and their current state

| Retail dependency | Native replacement | State |
| --- | --- | --- |
| `d3d9.dll` | DXVK-Native prebuilt x64 prefix (`libdxvk_d3d9.so`) | Working. `libRendDX9.so` links it; menu and shader tests render through Vulkan. |
| `d3dx9_24/25.dll` (`ID3DXEffect`, `.fx`/`.mfx` compilation) | `Code/BF2/Platform/Gfx/Effect/` (`bf2fx` from `kr4uzi/OpenBF2`) + `Code/RendDX9Abi/D3dx9EffectBf2fx.cpp` on `vkd3d-shader 2.2` (`d3dbc`) | Working. Compiles 1,372 effects on `Dalian_plant` with 0 shader failures, 0 missing `.fx` parameters, and 0 runtime refusals (including inline `asm { }` via `bf2fx::assemble()`, recursive CTAB struct parsing for `Lights[]`, and `~/.cache/openbf2_d3dbc/` disk cache). Legacy `D3dx9EffectLinux.cpp` remains available as fallback. |
| `BF2OpenAL.dll` | System OpenAL implementation (`libopenal.so.1`, OpenAL-Soft) with vendored Ogg/Vorbis compiled into `libBF2Audio.so` | Built (Milestone 15). `BfSoundModule::init` resolves it through `LD_LIBRARY_PATH` before the local-directory fallback. Runtime audio output is not yet validated in a session. |
| Win32 windowing/input (`HWND`, DirectInput8) | SDL2 with a Vulkan surface backend in `BF2Window` | Working for menu and level-load windows (Milestones: `port(linux-x64-client)` series). Remaining Win32 seams are guarded, not reimplemented. |
| `msvcr71.dll` / `msvcp71.dll` | g++/libstdc++ with the `RendDX9Abi` heap/string shims (`Msvcr71Heap`, `Vc71String`) | Working. Plugins compile with `-DBF2_PLUGIN_ABI_NATIVE=1`; no MSVC runtime crosses the plugin boundary. |
| Embedded Python 2.3.4 (`dice_py`) | External CPython 2.7 shared library via `BF2_PYTHON27_DIR` | Working for FH2/mod content that needs Python 2.7 semantics. The vendored 2.3.4 build remains the default for the dedicated-server images. |
| `binkw32.dll` (intro/menu movies) | None yet | Open. Only `Code/RendDX9Abi/Bink.h` and `binkw32.def` exist; no native decoder is wired, so movie playback on the native client is unhandled. |

## Artifact layout

The native client lives in its own CMake tree (not a checked-in preset; configure it
manually as documented in building.md):

- `out/build/linux-x64-py27/bin_linux/bf2_client` — the client executable
  (target `bf2_linux_client`, `EXCLUDE_FROM_ALL`, `/DDEDICATED=0`). It needs system
  SDL2, CPython 2.7 and ncurses at runtime; its runpath searches `$ORIGIN` and the
  DXVK-Native prefix.
- `out/build/linux-x64-py27/bin_linux/libRendDX9.so`, `libSwiffPlayer.so`,
  `libTextureAtlasBuilder.so`, `libBF2Audio.so` — the rebuilt plugins, built by
  `Code/Build/build_linux_plugins.py` beside the executable so the `$ORIGIN`
  runpath resolves them. The renderer additionally needs the vkd3d-shader prefix
  (`libvkd3d-shader.so.1`) at run time.
- The renderer and atlas plugin binaries bake absolute DXVK-Native prefix paths into
  their runpaths, and `bf2_linux_client` in the root `CMakeLists.txt` links and
  rpaths a hardcoded DXVK-Native prefix. Both are developer-machine defaults; point
  `BF2_DXVK_PREFIX`/`BF2_VKD3D_PREFIX` (plugin script) and the corresponding
  CMake properties elsewhere until they become cache variables.

There is no checked-in launcher script for the native client. Run it from a game
installation directory with the usual switches (for example
`+modPath mods/fh2 +menu 1 +restart 1`); keep test ports off 16567 per AGENTS.md.

## Milestone ledger (native client arc)

Oldest first; hashes are commits on this fork's `main`.

- `b657430` — these porting notes added (planning stage).
- `8c15730`..`ce807da` — `port(linux-x64-client)` series: guard x86 Menu/BFMeme
  static asserts and `__asm` FPU helpers, isolate the Win32 seams (cursor, shell,
  winsock, display mode), add the SDL2 Vulkan window backend, reach zero compile
  errors in `bf2_client_objects`, link the ELF against SDL2/Python 2.7/DXVK-Native,
  and fix UTF-16LE `File::read` and `@HOME@` substitution.
- `33715a2` (M8) — first native 64-bit `libRendDX9.so` against DXVK-Native.
- `3843a71` (M9) — x64 pointer/offset fixes across RendDX9 subsystems.
- `4cf1d27` (M10) — Geom/RendDX9 layouts fixed so `initDll()` succeeds.
- `7725f1d` (M11) — MemeTexture/Ref2System/TextureAtlas/Registry/BFMeme fixed so
  `initEngine()` completes.
- `a17406c` (M12) — `libSwiffPlayer.so` (Flash menu player) ported to 64-bit.
- `462c1f0` (M13) — `Renderer::initialize()` completed; 2100+ `mainLoop` frames run.
- `8f23527` (M14) — DDS image-info parsing and texture creation on Linux.
- `9d3dbd4`, `848d2ae` (M15) — `libTextureAtlasBuilder.so` and `libBF2Audio.so`
  native; audio module load-path fix.
- `b755336`, `6956683`, `f6e3840` (M16 phases 1-3) — vkd3d-shader `fx_2_0` probe for
  `D3DXCreateEffect`, then the native ID3DXEffect runtime with `d3dbc` compilation,
  then `StaticMesh.fx` and the CTAB constant wiring.
- `2eefe7d` (M17) — x64 heap overflows and ParticleSystemManager thunks fixed via ASan.
- `19e630c` (M18) — NativeD3DXEffect reflected parameters populated from HLSL globals.
- `7df464d` (M19) — gameswf hash sign-extension and Effect/ShaderManager ABI fixes;
  first live Vulkan rendering of the FH2 menu.
- `5c00d88` (M20) — `BF2_VKD3D_FX` default-enabled on Linux; x64 ABI/layout fixes
  across Geom, ParticleSystem, Terrain, RaShaderConstants and EffectManager.
  `alam_halfa` now loads past `Objects/` (particle templates, HUD/minimap textures),
  compiles `TerrainShader.fx`, runs `Terrain::load()` (all QuadPatches, surrounding
  patches, culler), `Terrain::setupWater()` and `Lightmanager.init`, and reaches
  `RaShaderSTM` (`MetaFx::generate`).
- `ca7706a`..`965eb6a` — Full SDL2 scancode-to-`IDKey_*` input mapping, `VideoOptions`
  Max-quality LOD seeding, `float4x3` bone matrix packing, `RaStreamDataEditable`
  `sizeof(void*)` stride, and `OverGrowthCell*` pointer-scaling fix (eliminated
  stretched sky triangles and black foliage).
- `0604e46`..`3a9e7f0` — Fixed inverted `RenderView::m_zoom` (`cotFov / cotRef`),
  removed dead `x64TexBuf` in `RenderQueues.cpp` (restored `HemiMap`, `SpecLUT64`,
  `NormalizationCube`, shadow/water maps), fixed tank-entry `SIGSEGV` in
  `psmDrainDestroy()` and widened `reserved13` to `std::intptr_t`, added
  `m_paramStatesDirty` tracking, `<param>` state refs, and bulk `FxStates`.
- `e060139` (M21) — Integrated `kr4uzi/OpenBF2`'s `bf2fx` effect runtime
  (`Code/BF2/Platform/Gfx/Effect/`) via `Code/RendDX9Abi/D3dx9EffectBf2fx.cpp`:
  `bf2fx::assemble()` for inline `asm { }` shaders, `GetString()` parameter-block
  matching, `sh.object` shader lookup maps, recursive CTAB struct parsing (`Lights[]`),
  clamped `knownF`/`knownI` constant uploads (256 VS / 224 PS float4 regs), and
  `~/.cache/openbf2_d3dbc/` disk cache. Visually confirmed on vanilla BF2
  `Dalian_plant` (1280×720, Max) with `effects=1372 sh-fail=0 refused=0`.

## Current frontier and next steps

1. **Terrain decal crash (`DecalObject::getTerrainPatch`).** A `SIGSEGV` was observed
   after ~49s in `Dalian_plant` inside `DecalObject::getTerrainPatch()` (from
   `DecalObject::buildProjected()` / `DecalObject::add()`). Fix and verify shooting/explosions.
2. **Re-test FH2 (`alam_halfa`) on `bf2fx`.** Verify shader compilation, world rendering,
   and HUD parity with the new effect runtime.
3. **Make `--bf2fx` the default** in `build_linux_plugins.py` once FH2 is verified.
4. **Movie playback decision** — wire a native Bink decoder (FFmpeg `bink`/`binkaudio`)
   or deliberately skip intro/menu movies with a visible diagnostic. Per AGENTS.md an
   intentional skip is a linked-issue discussion, not a silent stub.
5. **Reproducibility follow-ups** — move the hardcoded DXVK-Native prefix out of
   `bf2_linux_client`'s CMake properties into cache variables, and decide whether the
   native client deserves a preset or stays manual.

## Key risks

- **ID3DXEffect coverage:** BF2/FH2 lean heavily on `.fx` techniques, passes and
  annotations. Preprocessing and single-effect compilation work; the permutation
  machinery (`.mfx` string arrays, modifiers, fallbacks) is the remaining surface.
  A C++ fallback parser for `.mfx` string arrays exists for the case where the effect
  compiler returns null.
- **x64 layout drift:** the retail layout reference is x86/32-bit (AGENTS.md). Every
  recovered body that touches pointers, offsets or STL containers needs its own x64
  check; the Milestone 17 ASan pass and the working-tree `sizeof` sweep are the
  ongoing pattern, not a one-time fix.
- **Untested runtime domains:** audio output, movie playback and input beyond the
  menu have not been exercised in a full session; claims about them must name the
  path actually run.

## Future alternative: Path B (Native `RendVk` plugin)

Because rendering is already isolated behind `Code/RendDX9Abi/` (`IRenderer`,
`IShaderManager`, `ITextureManager`), a pure Vulkan `RendVk` plugin remains possible
without D3D9 translation, at the cost of re-implementing all BF2/FH2 render passes
and converting the `.fx` HLSL shaders to SPIRV-Cross output. Path A is preferred
while DXVK-Native covers the render set the mods use.

## Reference projects

- **doitsujin/dxvk** — native D3D9-over-Vulkan translation (dxvk-native lineage).
- **wine-mirror/wine (`dlls/d3dx9_36`) + vkd3d-shader** — `ID3DXEffect` reference and
  the HLSL compiler/back end used by `D3dx9EffectLinux.cpp`.
- **kcat/openal-soft** — the OpenAL provider `libBF2Audio.so` links against.
- **FFmpeg** (`libavcodec` `bink`/`binkaudio` decoders) — candidate for the open
  movie-playback item.
- **elmindreda/vk9**, **gamethich2020/VK9**, **NVIDIA/dxvk-remix** — D3D9-over-Vulkan
  architectural references.
- **KhronosGroup/SPIRV-Cross**, **Microsoft/DirectXShaderCompiler** — relevant only
  to Path B.