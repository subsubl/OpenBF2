// [PLATFORM] Linux-only D3DXCreateEffect implementation backed by vkd3d-shader 2.2.
// Phase 1: forwards BF2's D3DXMACRO array and ID3DXInclude callbacks directly into
// vkd3d_shader_compile(fx_2_0) and logs per-shader compile results and bytecode sizes.
// Windows builds ignore this file entirely.

#ifndef _WIN32

#include <d3d9.h>
#ifndef LF_FACESIZE
#define LF_FACESIZE 32
#endif
#ifndef STDAPI
#define STDAPI extern "C" HRESULT
#endif
#ifndef LPGUID
typedef GUID* LPGUID;
#endif
#ifndef DOUBLE
typedef double DOUBLE;
#endif
struct tagTEXTMETRICA; typedef struct tagTEXTMETRICA TEXTMETRICA;
struct tagTEXTMETRICW; typedef struct tagTEXTMETRICW TEXTMETRICW;
struct IStream;
struct _GLYPHMETRICSFLOAT; typedef struct _GLYPHMETRICSFLOAT GLYPHMETRICSFLOAT;

#include <d3dx9.h>
#include <vkd3d/vkd3d_shader.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {

int vkd3dOpenInclude(const char* filename, bool local, const char* parentData,
                     void* context, struct vkd3d_shader_code* out)
{
    if (!context || !filename || !out)
        return VKD3D_ERROR;

    ID3DXInclude* inc = static_cast<ID3DXInclude*>(context);
    const void* data = 0;
    UINT bytes = 0;
    const HRESULT hr = inc->Open(local ? D3DXINC_LOCAL : D3DXINC_SYSTEM,
                                 filename, parentData, &data, &bytes);
    if (FAILED(hr) || !data)
        return VKD3D_ERROR;

    out->code = data;
    out->size = bytes;
    return VKD3D_OK;
}

void vkd3dCloseInclude(const struct vkd3d_shader_code* code, void* context)
{
    if (!context || !code || !code->code)
        return;

    ID3DXInclude* inc = static_cast<ID3DXInclude*>(context);
    inc->Close(code->code);
}

} // anonymous namespace

extern "C" HRESULT WINAPI D3DXCreateEffect(
    IDirect3DDevice9* /*device*/,
    const void* srcData,
    UINT srcDataLen,
    const D3DXMACRO* defines,
    ID3DXInclude* include,
    DWORD /*flags*/,
    ID3DXEffectPool* /*pool*/,
    ID3DXEffect** effect,
    ID3DXBuffer** compilationErrors)
{
    if (effect) *effect = 0;
    if (compilationErrors) *compilationErrors = 0;
    if (!srcData || srcDataLen == 0)
        return E_INVALIDARG;

    static const bool s_probe = (std::getenv("BF2_VKD3D_FX_PROBE") != 0);
    if (!s_probe)
        return E_NOTIMPL;

    std::vector<vkd3d_shader_macro> macros;
    if (defines)
    {
        for (const D3DXMACRO* m = defines; m->Name; ++m)
        {
            vkd3d_shader_macro vm;
            vm.name = m->Name;
            vm.value = m->Definition ? m->Definition : "";
            macros.push_back(vm);
        }
    }

    vkd3d_shader_preprocess_info preproc;
    std::memset(&preproc, 0, sizeof(preproc));
    preproc.type = VKD3D_SHADER_STRUCTURE_TYPE_PREPROCESS_INFO;
    preproc.next = 0;
    preproc.macros = macros.empty() ? 0 : macros.data();
    preproc.macro_count = static_cast<unsigned int>(macros.size());
    preproc.pfn_open_include = include ? &vkd3dOpenInclude : 0;
    preproc.pfn_close_include = include ? &vkd3dCloseInclude : 0;
    preproc.include_context = include;

    vkd3d_shader_hlsl_source_info hlsl;
    std::memset(&hlsl, 0, sizeof(hlsl));
    hlsl.type = VKD3D_SHADER_STRUCTURE_TYPE_HLSL_SOURCE_INFO;
    hlsl.next = &preproc;
    hlsl.entry_point = 0;
    hlsl.profile = "fx_2_0";

    vkd3d_shader_compile_option opt;
    opt.name = VKD3D_SHADER_COMPILE_OPTION_API_VERSION;
    opt.value = VKD3D_SHADER_API_VERSION_1_14;

    vkd3d_shader_compile_info info;
    std::memset(&info, 0, sizeof(info));
    info.type = VKD3D_SHADER_STRUCTURE_TYPE_COMPILE_INFO;
    info.next = &hlsl;
    info.source.code = srcData;
    info.source.size = srcDataLen;
    info.source_type = VKD3D_SHADER_SOURCE_HLSL;
    info.target_type = VKD3D_SHADER_TARGET_FX;
    info.options = &opt;
    info.option_count = 1;
    info.log_level = VKD3D_SHADER_LOG_ERROR;

    struct vkd3d_shader_code outCode;
    std::memset(&outCode, 0, sizeof(outCode));
    char* messages = 0;

    static int s_callIdx = 0;
    const int idx = ++s_callIdx;
    const int ret = vkd3d_shader_compile(&info, &outCode, &messages);

    if (ret == VKD3D_OK && outCode.code && outCode.size > 0)
    {
        std::fprintf(stderr, "[vkd3d-fx #%02d] COMPILED OK: src=%u bytes, %zu macros -> fx_2_0=%zu bytes\n",
                     idx, srcDataLen, macros.size(), outCode.size);
        if (messages && messages[0])
            std::fprintf(stderr, "[vkd3d-fx #%02d] warnings:\n%.600s\n", idx, messages);
        vkd3d_shader_free_shader_code(&outCode);
    }
    else
    {
        std::fprintf(stderr, "[vkd3d-fx #%02d] COMPILE FAIL ret=%d: src=%u bytes, %zu macros\n",
                     idx, ret, srcDataLen, macros.size());
        if (messages && messages[0])
            std::fprintf(stderr, "[vkd3d-fx #%02d] messages:\n%.600s\n", idx, messages);
    }
    std::fflush(stderr);
    if (messages)
        vkd3d_shader_free_messages(messages);

    // Phase 1: compile-probe only; Phase 2 attaches a native ID3DXEffect runner.
    return E_NOTIMPL;
}

#endif // !_WIN32
