# OpenBF2

OpenBF2 reconstructs the Battlefield 2 1.50 engine from the shipped Windows and Linux
binaries. The goal is a stable & secure dedicated server, modern client(that works on modern operating systems) and proper editor.
It should be indistinguishable from retail and provide all the features retail did.

This is an independent reconstruction in progress. Parts of the engine remain incomplete;
successful compilation or a diagnostic executable does not establish a playable game.

## Fork Status (`subsubl/OpenBF2`)

This fork adds mod compatibility and Linux/Wine client fixes on top of upstream OpenBF2, targeting standalone WWII mod playability (such as [bf2-slovenia-golovec](https://github.com/subsubl/bf2-slovenia-golovec) / `mods/fh2`) alongside vanilla `mods/bf2`:

- **SwiffPlayer / `gameswf` menu fixes (`Code/BF2/External/gameswf/gameswf_impl.cpp`):**
  - Execute `DoInitAction` tags up through the target frame before placing new sprites in `apply_goto_frame` and `execute_frame_tags`, ensuring `Object.registerClass` bindings (`InputField`, `CheckBox`, `Radio`, `ScrollTainer`, `SelectBox`, `ProgressBar`, `ToggleField`, `SortButton`, `Slider`) are active when `PlaceObject2` triggers `on_event_load -> bind_class_prototype`.
  - Drain `frame=0` actions in `on_event_load()` instead of discarding them, fixing FH2 Login and Singleplayer UI component initialization and map list rendering.
- **Mod HUD & CLI login support:**
  - `Code/BF2/Game/HudInformationLayer.cpp`: dynamically registers fallback slots for custom mod HUD variables without altering `HudInformationLayer::State` layout.
  - `Code/BF2/Menu/HudConsoleBindings.cpp`: safely ignores unimplemented mod HUD console bindings (such as `hudManager.setSpottedAngle`) instead of aborting.
  - `Code/BF2/Game/Main/BF2Engine.cpp`: supports password-free `+playerName <name>` offline quick-login.
- **Python 2.7.12 support on Windows (`CMakeLists.txt`):**
  - Extended `BF2_PYTHON27_DIR` to Windows/`xwin-x86` builds so `BF2.exe` can embed Python 2.7.12 (`python27.dll` + `pylib2.7.12.zip`), resolving FH2's `from . import ...` relative imports and Python 2.7 `.pyc` bytecode while keeping `mods/bf2` compatible.
- **Wine / DXVK runtime:**
  - Requires native `d3dx9_24=n,b;d3dx9_25=n,b` (alongside `d3d9=n,b;dinput8=n,b`) in `WINEDLLOVERRIDES` so `ID3DXEffectCompiler` compiles world shaders cleanly.
- **Native 64-bit Linux Vulkan client (in progress):**
  - Builds native x86-64 Linux `bf2_client` against all 4 native plugins (`libRendDX9.so` on DXVK-Native 3.2.1 + `vkd3d-shader 2.2`, `libSwiffPlayer.so`, `libBF2Audio.so`, `libTextureAtlasBuilder.so`) with zero Wine and zero retail DLLs, while keeping the working 32-bit Windows `BF2.exe` and all 4 Windows plugins intact and building cleanly.
  - Current milestone: live FH2 menu renders on Vulkan; `alam_halfa` loads past `Objects/` (1,959 particle templates, 376 HUD/minimap textures), `TerrainShader.fx` compilation (`techs=3, vs=12/12, ps=8/8`), `Terrain::load()` (all 64 `QuadPatch`es, 8 `SurroundingPatch`es, `TerrainCuller`), `Terrain::setupWater()`, and `Lightmanager.init`, reaching `RaShaderSTM` (`MetaFx::generate`).
  - Next up: Linux `MetaFx` / `EffectManager` `.mfx` shader permutation compilation for 3D world rendering, plus menu font/PNG polish.

## Start here

- [Getting started](docs/getting-started.md): toolchains, build targets, and runtime setup.
- [Engine architecture](docs/architecture.md): image boundaries, source layout, and lifecycle.
- [Development guide](docs/development.md): recovery evidence, code conventions, and validation.
- [Documentation index](docs/README.md): public engineering guides and contribution workflow.

## Contributing

Make sure to name precisely which retail gap your PR fills. If this is an extension on top
of retail make sure to link the issue in which this was discussed.

Read [AGENTS.md](AGENTS.md) before changing the tree; it contains the repository's working
rules and validation requirements. Reconstructed code defaults to the observed engine behavior;
record uncertain boundaries and validate the image you changed. Keep concise contracts and
important quirks beside the code. Engineering guides live under [docs](docs/README.md).

Non-retail fixes, improvements and features are welcome only when a linked issue already
contains discussion of the proposed approach before implementation begins. This includes
editor-only work. AI may assist with these changes. Link the issue in the change description
or documentation, and in source comments where needed to explain an intentional departure.
Clearly distinguish the new behavior from recovered code.

Agents working on recovered engine implementations must have IDA or Ghidra connected and
accessible with the relevant original Battlefield 2 1.50 binaries loaded. If the tool or
required evidence is missing, stop that recovery work rather than guess. Intentional changes
can follow the issue-discussed design, with original-binary verification where needed for
affected behavior and compatibility contracts.

Agents must not create or submit pull requests or reply to reviewer questions. The human
author must fully understand every submitted code change, its evidence and its validation.
The human submits the pull request, answers review questions and takes responsibility for
the contribution. See the [development guide](docs/development.md) for the full workflow.
