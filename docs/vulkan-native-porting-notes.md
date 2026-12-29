# Native 64-bit Vulkan Client Porting Notes

> **Status:** Planning / architectural notes only (not yet started). Current client builds target 32-bit Windows (`xwin-x86` -> `BF2.exe` + native 32-bit plugins), while 64-bit builds target the dedicated server (`linux-x64` / `bf2_w64ded`).

## Current Client Dependencies

OpenBF2 already has C++ source for all four engine plugins (`RendDX9`, `SwiffPlayer`, `BF2Audio`, `TextureAtlasBuilder`). The remaining closed-source / 32-bit Win32 dependencies on the client are:

1. **`d3d9.dll` + `d3dx9_24.dll` / `d3dx9_25.dll`** — Direct3D 9 and `ID3DXEffect` (`.fx` shader compiler/runtime used by `shaders_client.zip` in BF2 and FH2).
2. **`BF2OpenAL.dll`** — OpenAL 3D audio runtime.
3. **`binkw32.dll`** — Bink `.bik` video/audio playback for intro and menu movies.
4. **Win32 windowing & input** — `HWND`, message loop, `DirectInput8`.
5. **`msvcr71.dll` / `msvcp71.dll`** — MSVC 2003 32-bit CRT (obsolete once compiled natively as 64-bit).

---

## Chosen Direction: Path A (`RendDX9` + DXVK-Native)

Keep `RendDX9`'s existing Direct3D 9 code path and compile the client + plugins natively as 64-bit (Linux x86-64 / Windows x64) on top of **DXVK-Native**:

| Component | Current (32-bit Win32) | Target (64-bit Native Vulkan) |
| --- | --- | --- |
| **D3D9 API** | `d3d9.dll` (Wine / DXVK) | **DXVK-Native** (`doitsujin/dxvk`) translating D3D9 -> Vulkan without Wine |
| **`.fx` Shaders / Math** | `d3dx9_24.dll` / `d3dx9_25.dll` | Open-source `ID3DXEffect` + HLSL compiler (e.g. **Wine `d3dx9_36` + `vkd3d-shader`**, or `.fx` parser + **DXC / SPIRV-Cross**) |
| **Windowing & Input** | Win32 `HWND` + `DirectInput8` | **SDL2 / SDL3** (`SDL_Window*`, `SDL_Vulkan_CreateSurface`, SDL keyboard/mouse/gamepad events) |
| **Audio** | `BF2OpenAL.dll` | **OpenAL-Soft** (`kcat/openal-soft`) |
| **Video (`.bik`)** | `binkw32.dll` | **FFmpeg** (`libavcodec` `bink` / `binkaudio` decoders) or optional movie stub |
| **64-bit Client ABI** | 32-bit x86 (`bf2_client`) | Audit pointer-sized fields and `static_assert`s in `Code/BF2/Menu`, `SwiffPlayer`, and `RendDX9` |

### Key Risks / Hardest Pieces for Path A
- **`d3dx9_24/25.dll` (`ID3DXEffect`):** BF2 and FH2 rely heavily on `.fx` effect techniques, passes, and annotations. Replacing `D3DXCreateEffect` cleanly (likely via `vkd3d-shader` + `d3dx9` effect runtime) is the main graphics blocker.
- **64-bit `SwiffPlayer` / `Menu` / `RendDX9` ABI:** Dedicated server already builds cleanly on `linux-x64`; client-only modules will need pointer-width and `offsetof` cleanup.

---

## Future Alternative: Path B (Native `RendVk` Plugin)

Because rendering is already isolated behind `Code/RendDX9Abi/` (`IRenderer`, `IShaderManager`, `ITextureManager`), a pure Vulkan `RendVk` plugin is possible long-term without D3D9 translation, at the cost of re-implementing all BF2/FH2 render passes and converting all `.fx` HLSL shaders to SPIR-V.

---

## Reference Projects

- **`doitsujin/dxvk`** (includes `dxvk-native`, formerly `misyltoad/dxvk-native`) — Native Linux/SDL D3D9/10/11-over-Vulkan without Wine.
- **`wine-mirror/wine` (`dlls/d3dx9_36`) + `vkd3d-shader`** — Reference/source for `ID3DXEffect` and D3D9 shader bytecode translation.
- **`kcat/openal-soft`** — 64-bit cross-platform OpenAL replacement for `BF2OpenAL.dll`.
- **`FFmpeg/FFmpeg`** — Native `bink` / `binkaudio` decoding to replace `binkw32.dll`.
- **`elmindreda/vk9`** / **`gamethich2020/VK9`** & **`NVIDIA/dxvk-remix`** — D3D9-over-Vulkan architectural references.
- **`KhronosGroup/SPIRV-Cross` & `Microsoft/DirectXShaderCompiler`** — HLSL-to-SPIR-V shader tooling.
