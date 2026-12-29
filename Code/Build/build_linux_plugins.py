#!/usr/bin/env python3
"""Build the 64-bit native Linux client plugins against DXVK-Native.

Produces libRendDX9.so, libSwiffPlayer.so, libTextureAtlasBuilder.so and
libBF2Audio.so in the native client build tree's bin_linux directory beside
bf2_client. The renderer and atlas plugins link a prebuilt DXVK-Native
prefix; the renderer additionally links a prebuilt vkd3d-shader prefix that
backs the native ID3DXEffect shim (D3dx9EffectLinux.cpp).

Paths and overrides:

- The repository root is derived from this script's location.
- BF2_DXVK_PREFIX  DXVK-Native install prefix (contains include/dxvk and
                   lib/libdxvk_d3d9.so). Defaults to the developer machine
                   install under /media/ator/Tera/OpenBF2_dev.
- BF2_VKD3D_PREFIX vkd3d-shader install prefix (contains include/vkd3d and
                   lib/libvkd3d-shader.so). Same default location.
- BF2_LINUX_CLIENT_TREE  client build tree relative to the repository root
                   (default out/build/linux-x64-py27). Objects and outputs
                   land under <tree>/plugins_obj and <tree>/bin_linux.

System dependencies: g++/gcc, libSDL2 development headers, and the Ogg/Vorbis
sources vendored under Code/BF2/External (compiled in, not linked).

Usage:

    python3 Code/Build/build_linux_plugins.py            # all, full
    python3 Code/Build/build_linux_plugins.py --incremental
    python3 Code/Build/build_linux_plugins.py --renddx9 --asan

With no plugin selection flags every plugin is built. --incremental reuses
objects whose timestamp is not older than their source; object file names are
positional (NNN_Basename.o) and must stay stable for incremental builds to
keep working across source-list changes only by append.
"""
import concurrent.futures
import os
import re
import subprocess
import sys
from pathlib import Path

REPO = str(Path(__file__).resolve().parents[2])
CODE = f"{REPO}/Code"
BF2 = f"{CODE}/BF2"
RD9ABI = f"{CODE}/RendDX9Abi"


def _prefix(env_name, default):
    value = os.environ.get(env_name, default)
    if not os.path.isdir(value):
        raise SystemExit(
            f"{env_name} points at '{value}', which does not exist.\n"
            f"Set {env_name} to a {'DXVK-Native' if 'DXVK' in env_name else 'vkd3d-shader'} "
            "install prefix containing include/ and lib/, then retry.")
    return value


DXVK_PREFIX = _prefix("BF2_DXVK_PREFIX", "/media/ator/Tera/OpenBF2_dev/dxvk_native_x64/usr")
VKD3D_PREFIX = _prefix("BF2_VKD3D_PREFIX", "/media/ator/Tera/OpenBF2_dev/vkd3d_x64")
TREE = os.environ.get("BF2_LINUX_CLIENT_TREE", "out/build/linux-x64-py27")
BIN_LINUX = f"{REPO}/{TREE}/bin_linux"
OBJ_ROOT = f"{REPO}/{TREE}/plugins_obj"

BASE_CFLAGS = [
    "g++", "-c", "-fPIC", "-O2", "-std=gnu++14", "-fms-extensions", "-fpermissive", "-w",
    "-DBF2_PLUGIN_ABI_NATIVE=1", "-D_ITERATOR_DEBUG_LEVEL=0",
    "-DDEDICATED=0", "-D_LINUX",
    f"-include{BF2}/Core/BuildConfig.h",
    f"-include{BF2}/Core/PlatformCompat.h",
    f"-I{DXVK_PREFIX}/include/dxvk",
    "-I/usr/include/SDL2",
]


def compile_jobs(jobs, flags, incremental=False):
    def one(job):
        src, obj = job
        if incremental and os.path.exists(obj) and os.path.getmtime(obj) >= os.path.getmtime(src):
            return obj, False, None
        r = subprocess.run(flags + ["-o", obj, src], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        if r.returncode != 0:
            return obj, False, f"FAIL {src}:\n{r.stdout}"
        return obj, True, None

    with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count() or 8) as ex:
        results = list(ex.map(one, jobs))
    errs = [err for _, _, err in results if err]
    if errs:
        raise RuntimeError(f"{len(errs)} file(s) failed:\n" + "\n".join(errs))
    rebuilt = sum(1 for _, did, _ in results if did)
    return [obj for obj, _, _ in results], rebuilt


def build_renddx9(incremental=False, asan=False):
    mode = "incremental" if incremental else "full"
    tag = ", ASan" if asan else ""
    print(f"=== Building libRendDX9.so (DXVK-Native, {mode}{tag}) ===")
    out = f"{OBJ_ROOT}/renddx9_asan" if asan else f"{OBJ_ROOT}/renddx9"
    os.makedirs(out, exist_ok=True)
    os.makedirs(BIN_LINUX, exist_ok=True)

    cmd_txt = open(f"{CODE}/Build/renddx9.cmd").read()
    srcs = []
    for m in re.finditer(r'"(%(?:ABI|BF2)%\\[^"]+\.cpp)"', cmd_txt):
        s = m.group(1)
        if "EditorOnly" in s:
            continue
        s = s.replace("%ABI%", RD9ABI).replace("%BF2%", BF2).replace("\\", "/")
        if s not in srcs:
            srcs.append(s)
    if not srcs:
        raise SystemExit("No renderer sources parsed from Code/Build/renddx9.cmd; manifest format changed.")
    srcs.append(f"{RD9ABI}/D3dx9LinuxShim.cpp")

    flags = BASE_CFLAGS + [
        "-DBF2_IMAGE_RENDDX9",
        f"-I{VKD3D_PREFIX}/include",
        f"-I{VKD3D_PREFIX}/include/vkd3d",
        f"-I{RD9ABI}", f"-I{BF2}",
        f"-I{BF2}/RendDX9/TextureAtlas/TextureAtlasBuilder",
        f"-I{BF2}/External/zlib-1.2.3",
    ]
    if asan:
        flags += ["-fsanitize=address", "-g", "-fno-omit-frame-pointer"]
    jobs = [(s, f"{out}/{i:03d}_{os.path.splitext(os.path.basename(s))[0]}.o") for i, s in enumerate(srcs)]
    objs, rebuilt = compile_jobs(jobs, flags, incremental=incremental)
    fx_objs, fx_rebuilt = compile_jobs(
        [(f"{RD9ABI}/D3dx9EffectLinux.cpp", f"{out}/{len(srcs):03d}_D3dx9EffectLinux.o")],
        flags + ["-fno-rtti"],
        incremental=incremental,
    )
    objs.extend(fx_objs)
    rebuilt += fx_rebuilt

    out_so = f"{BIN_LINUX}/libRendDX9.so"
    link_cmd = [
        "g++", "-shared", "-fPIC", "-Wl,--no-undefined",
        *(["-fsanitize=address"] if asan else []),
        *objs,
        f"-L{DXVK_PREFIX}/lib",
        f"-L{VKD3D_PREFIX}/lib",
        f"-Wl,-rpath,$ORIGIN:{DXVK_PREFIX}/lib:{VKD3D_PREFIX}/lib",
        "-ldxvk_d3d9", "-lvkd3d-shader", "-lSDL2", "-ldl", "-lpthread",
        "-o", out_so,
    ]
    r = subprocess.run(link_cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if r.returncode != 0:
        raise RuntimeError(f"Link failed ({r.returncode}):\n{r.stdout}")
    print(f"  -> OK: {out_so} ({rebuilt}/{len(objs)} rebuilt)")
    return out_so


def build_swiffplayer(incremental=False):
    mode = "incremental" if incremental else "full"
    print(f"=== Building libSwiffPlayer.so ({mode}) ===")
    out = f"{OBJ_ROOT}/swiffplayer"
    os.makedirs(out, exist_ok=True)
    os.makedirs(BIN_LINUX, exist_ok=True)

    ext = f"{BF2}/External"
    abi = f"{CODE}/SwiffPlayerAbi"
    swf = f"{ext}/gameswf/SwiffPlayer"

    cmd_txt = open(f"{CODE}/Build/swiffplayer.cmd").read()
    m_block = re.search(r"set SOURCES=\^(.+?)\n\s*\n", cmd_txt, re.S)
    if not m_block:
        raise RuntimeError("Could not find SOURCES block in swiffplayer.cmd")
    srcs = []
    for m in re.finditer(r'"(%(?:EXT|RD9ABI|ABI|SWF)%\\[^"]+\.cpp)"', m_block.group(1)):
        s = (
            m.group(1)
            .replace("%EXT%", ext)
            .replace("%RD9ABI%", RD9ABI)
            .replace("%ABI%", abi)
            .replace("%SWF%", swf)
            .replace("\\", "/")
        )
        if s not in srcs:
            srcs.append(s)

    flags = BASE_CFLAGS + [
        "-ffunction-sections", "-fdata-sections",
        "-DBF2_IMAGE_SWIFFPLAYER", "-DNDEBUG",
        f"-I{ext}", f"-I{ext}/gameswf", f"-I{RD9ABI}", f"-I{BF2}",
    ]
    jobs = [(s, f"{out}/{i:03d}_{os.path.splitext(os.path.basename(s))[0]}.o") for i, s in enumerate(srcs)]
    objs, rebuilt = compile_jobs(jobs, flags, incremental=incremental)

    frontier_src = f"{RD9ABI}/Frontier.cpp"
    frontier_obj = f"{out}/{len(srcs):03d}_Frontier.o"
    frontier_flags = flags + [
        '-DRD9ABI_LOG_FILENAME="SwiffPlayerRebuilt.log"',
        '-DRD9ABI_FRONTIER_ENV="BF2_SWIFFPLAYER_FRONTIER"',
        '-DRD9ABI_LOG_BANNER="SwiffPlayer_replacement"',
    ]
    f_objs, f_rebuilt = compile_jobs([(frontier_src, frontier_obj)], frontier_flags, incremental=incremental)
    objs.extend(f_objs)
    rebuilt += f_rebuilt

    out_so = f"{BIN_LINUX}/libSwiffPlayer.so"
    link_cmd = [
        "g++", "-shared", "-fPIC", "-Wl,--no-undefined", "-Wl,--gc-sections",
        *objs,
        "-Wl,-rpath,$ORIGIN",
        "-ldl", "-lpthread",
        "-o", out_so,
    ]
    r = subprocess.run(link_cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if r.returncode != 0:
        raise RuntimeError(f"Link failed ({r.returncode}):\n{r.stdout}")
    print(f"  -> OK: {out_so} ({rebuilt}/{len(objs)} rebuilt)")
    return out_so


def build_textureatlasbuilder(incremental=False):
    mode = "incremental" if incremental else "full"
    print(f"=== Building libTextureAtlasBuilder.so ({mode}) ===")
    out = f"{OBJ_ROOT}/textureatlasbuilder"
    os.makedirs(out, exist_ok=True)
    os.makedirs(BIN_LINUX, exist_ok=True)

    src_dir = f"{BF2}/RendDX9/TextureAtlas/TextureAtlasBuilder"
    srcs = [
        f"{src_dir}/TextureFormat.cpp",
        f"{src_dir}/Packer.cpp",
        f"{src_dir}/TextureAtlas.cpp",
        f"{src_dir}/DllMain.cpp",
        f"{src_dir}/TextureAtlasConfiguration.cpp",
        f"{src_dir}/TextureAtlasD3D9.cpp",
        f"{src_dir}/DxErr9StandIn.cpp",
    ]
    flags = BASE_CFLAGS + [
        "-ffunction-sections", "-fdata-sections",
        "-DBF2_IMAGE_TEXTUREATLASBUILDER", "-DNDEBUG",
        f"-I{src_dir}", f"-I{RD9ABI}", f"-I{BF2}",
    ]
    jobs = [(s, f"{out}/{i:03d}_{os.path.splitext(os.path.basename(s))[0]}.o") for i, s in enumerate(srcs)]
    objs, rebuilt = compile_jobs(jobs, flags, incremental=incremental)

    out_so = f"{BIN_LINUX}/libTextureAtlasBuilder.so"
    link_cmd = [
        "g++", "-shared", "-fPIC", "-Wl,--gc-sections",
        *objs,
        f"-L{DXVK_PREFIX}/lib",
        f"-Wl,-rpath,$ORIGIN:{DXVK_PREFIX}/lib",
        "-ldxvk_d3d9", "-ldl", "-lpthread",
        "-o", out_so,
    ]
    r = subprocess.run(link_cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if r.returncode != 0:
        raise RuntimeError(f"Link failed ({r.returncode}):\n{r.stdout}")
    print(f"  -> OK: {out_so} ({rebuilt}/{len(objs)} rebuilt)")
    return out_so


def build_bf2audio(incremental=False):
    mode = "incremental" if incremental else "full"
    print(f"=== Building libBF2Audio.so ({mode}) ===")
    out = f"{OBJ_ROOT}/bf2audio"
    os.makedirs(out, exist_ok=True)
    os.makedirs(BIN_LINUX, exist_ok=True)

    snd = f"{BF2}/Sound/SoundEngine"
    ogg = f"{BF2}/External/libogg-1.3.6"
    vorbis = f"{BF2}/External/libvorbis-1.3.7"

    cpp_srcs = [
        f"{RD9ABI}/BfMemory.cpp",
        f"{RD9ABI}/Msvcr71Heap.cpp",
        f"{BF2}/Sound/NullSound.cpp",
        f"{snd}/Ambient.cpp",
        f"{snd}/BfOpenAL.cpp",
        f"{snd}/BfSoundEngine.cpp",
        f"{snd}/Music.cpp",
        f"{snd}/OpenALProvider.cpp",
        f"{snd}/OpenALSample.cpp",
        f"{snd}/Reverb.cpp",
        f"{snd}/Sample.cpp",
        f"{snd}/Sound.cpp",
        f"{snd}/SoundDefaults.cpp",
        f"{snd}/SoundEvaluator.cpp",
        f"{snd}/SoundFile.cpp",
        f"{snd}/SoundTrigger.cpp",
        f"{snd}/WavFileFormat.cpp",
        f"{snd}/Win32System.cpp",
    ]
    c_srcs = [
        f"{ogg}/src/bitwise.c", f"{ogg}/src/framing.c",
        f"{vorbis}/lib/analysis.c", f"{vorbis}/lib/bitrate.c", f"{vorbis}/lib/block.c",
        f"{vorbis}/lib/codebook.c", f"{vorbis}/lib/envelope.c", f"{vorbis}/lib/floor0.c",
        f"{vorbis}/lib/floor1.c", f"{vorbis}/lib/info.c", f"{vorbis}/lib/lookup.c",
        f"{vorbis}/lib/lpc.c", f"{vorbis}/lib/lsp.c", f"{vorbis}/lib/mapping0.c",
        f"{vorbis}/lib/mdct.c", f"{vorbis}/lib/psy.c", f"{vorbis}/lib/registry.c",
        f"{vorbis}/lib/res0.c", f"{vorbis}/lib/sharedbook.c", f"{vorbis}/lib/smallft.c",
        f"{vorbis}/lib/synthesis.c", f"{vorbis}/lib/vorbisfile.c", f"{vorbis}/lib/window.c",
    ]

    cpp_flags = BASE_CFLAGS + [
        "-ffunction-sections", "-fdata-sections",
        "-DBF2_IMAGE_BF2AUDIO", "-DBF2AUDIO_WITH_VORBIS=1", "-DNDEBUG",
        f"-I{ogg}/include", f"-I{vorbis}/include",
        f"-I{RD9ABI}", f"-I{BF2}",
    ]
    c_flags = [
        "gcc", "-c", "-fPIC", "-O2", "-w", "-DNDEBUG",
        f"-I{ogg}/include", f"-I{vorbis}/include", f"-I{vorbis}/lib",
    ]

    cpp_jobs = [(s, f"{out}/{i:03d}_{os.path.splitext(os.path.basename(s))[0]}.o") for i, s in enumerate(cpp_srcs)]
    c_jobs = [(s, f"{out}/{len(cpp_srcs)+i:03d}_{os.path.splitext(os.path.basename(s))[0]}.o") for i, s in enumerate(c_srcs)]

    objs, rebuilt = compile_jobs(cpp_jobs, cpp_flags, incremental=incremental)
    c_objs, c_rebuilt = compile_jobs(c_jobs, c_flags, incremental=incremental)
    objs.extend(c_objs)
    rebuilt += c_rebuilt

    frontier_src = f"{RD9ABI}/Frontier.cpp"
    frontier_obj = f"{out}/{len(cpp_srcs)+len(c_srcs):03d}_Frontier.o"
    frontier_flags = cpp_flags + [
        '-DRD9ABI_LOG_FILENAME="BF2AudioRebuilt.log"',
        '-DRD9ABI_FRONTIER_ENV="BF2_BF2AUDIO_FRONTIER"',
        '-DRD9ABI_LOG_BANNER="BF2Audio_replacement"',
    ]
    f_objs, f_rebuilt = compile_jobs([(frontier_src, frontier_obj)], frontier_flags, incremental=incremental)
    objs.extend(f_objs)
    rebuilt += f_rebuilt

    out_so = f"{BIN_LINUX}/libBF2Audio.so"
    link_cmd = [
        "g++", "-shared", "-fPIC", "-Wl,--gc-sections",
        *objs,
        "-Wl,-rpath,$ORIGIN",
        "-lopenal", "-ldl", "-lpthread", "-lm",
        "-o", out_so,
    ]
    r = subprocess.run(link_cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if r.returncode != 0:
        raise RuntimeError(f"Link failed ({r.returncode}):\n{r.stdout}")
    print(f"  -> OK: {out_so} ({rebuilt}/{len(objs)} rebuilt)")
    return out_so


if __name__ == "__main__":
    inc = "--incremental" in sys.argv
    asan = "--asan" in sys.argv
    want_rd9 = "--renddx9" in sys.argv
    want_swf = "--swiffplayer" in sys.argv
    want_tab = "--textureatlasbuilder" in sys.argv
    want_aud = "--bf2audio" in sys.argv
    if not want_rd9 and not want_swf and not want_tab and not want_aud:
        want_rd9 = want_swf = want_tab = want_aud = True
    if want_rd9:
        build_renddx9(incremental=inc, asan=asan)
    if want_swf:
        build_swiffplayer(incremental=inc)
    if want_tab:
        build_textureatlasbuilder(incremental=inc)
    if want_aud:
        build_bf2audio(incremental=inc)
