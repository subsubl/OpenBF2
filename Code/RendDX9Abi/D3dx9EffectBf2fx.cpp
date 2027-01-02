// [CHOSEN, not recovered] Linux ID3DXEffect adapter backed by kr4uzi/OpenBF2's bf2fx runtime
// (FxParser, FxBuild, FxStates, D3DAsm, Runtime). Shader compilation uses vkd3d-shader 2.2
// to D3D9 bytecode (d3dbc) and CTAB reflection; no MojoShader or Wine required.
#if !defined(_WIN32)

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

#include "../BF2/Platform/Gfx/Effect/D3DAsm.h"
#include "../BF2/Platform/Gfx/Effect/FxBuild.h"
#include "../BF2/Platform/Gfx/Effect/FxStates.h"
#include "../BF2/Platform/Gfx/Effect/Runtime.h"

#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

inline uint16_t readU16LE(const unsigned char* p)
{
    return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
}

inline uint32_t readU32LE(const unsigned char* p)
{
    return static_cast<uint32_t>(p[0])
         | (static_cast<uint32_t>(p[1]) << 8)
         | (static_cast<uint32_t>(p[2]) << 16)
         | (static_cast<uint32_t>(p[3]) << 24);
}

inline std::string toLowerAscii(std::string s)
{
    for (char& c : s)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// FX2 render-state ID (0..102) -> D3DRENDERSTATETYPE.
D3DRENDERSTATETYPE fx2ToD3dRenderState(uint32_t id)
{
    static const uint16_t kMap[103] = {
        7,   8,   9,   14,  15,  16,  19,  20,  22,  23,  // 0..9
        24,  25,  26,  27,  28,  29,  34,  35,  36,  37,  // 10..19
        38,  48,  52,  53,  54,  55,  56,  57,  58,  59,  // 20..29
        60,  128, 129, 130, 131, 132, 133, 134, 135, 198, // 30..39 (Wrap8=198)
        199, 200, 201, 202, 203, 204, 205, 136, 137, 139, // 40..49 (Wrap9..15=199..205)
        140, 141, 142, 143, 145, 146, 147, 148, 151, 152, // 50..59
        154, 155, 157, 158, 159, 160, 161, 161, 162, 163, // 60..69
        164, 166, 167, 168, 170, 171, 172, 173, 174, 175, // 70..79
        176, 178, 179, 180, 181, 182, 183, 184, 185, 186, // 80..89 (AntialiasedLineEnable=176..CCW_StencilFail=186)
        187, 188, 189, 168, 169, 170, 193, 194, 195, 206, // 90..99 (CCW_StencilZFail=187..CCW_StencilFunc=189)
        207, 208, 209                                     // 100..102
    };
    if (id < 103)
    {
        // Correct exact FX2->D3DRS indices for 47..75 (D3D9 fixed table):
        switch (id)
        {
        case 47: return D3DRS_CLIPPING;
        case 48: return D3DRS_LIGHTING;
        case 49: return D3DRS_AMBIENT;
        case 50: return D3DRS_FOGVERTEXMODE;
        case 51: return D3DRS_COLORVERTEX;
        case 52: return D3DRS_LOCALVIEWER;
        case 53: return D3DRS_NORMALIZENORMALS;
        case 54: return D3DRS_DIFFUSEMATERIALSOURCE;
        case 55: return D3DRS_SPECULARMATERIALSOURCE;
        case 56: return D3DRS_AMBIENTMATERIALSOURCE;
        case 57: return D3DRS_EMISSIVEMATERIALSOURCE;
        case 58: return D3DRS_VERTEXBLEND;
        case 59: return D3DRS_CLIPPLANEENABLE;
        case 60: return D3DRS_POINTSIZE;
        case 61: return D3DRS_POINTSIZE_MIN;
        case 62: return D3DRS_POINTSPRITEENABLE;
        case 63: return D3DRS_POINTSCALEENABLE;
        case 64: return D3DRS_POINTSCALE_A;
        case 65: return D3DRS_POINTSCALE_B;
        case 66: return D3DRS_POINTSCALE_C;
        case 67: return D3DRS_MULTISAMPLEANTIALIAS;
        case 68: return D3DRS_MULTISAMPLEMASK;
        case 69: return D3DRS_PATCHEDGESTYLE;
        case 70: return D3DRS_DEBUGMONITORTOKEN;
        case 71: return D3DRS_POINTSIZE_MAX;
        case 72: return D3DRS_INDEXEDVERTEXBLENDENABLE;
        case 73: return D3DRS_COLORWRITEENABLE;
        case 74: return D3DRS_TWEENFACTOR;
        case 75: return D3DRS_BLENDOP;
        case 93: return D3DRS_COLORWRITEENABLE1;
        case 94: return D3DRS_COLORWRITEENABLE2;
        case 95: return D3DRS_COLORWRITEENABLE3;
        default: break;
        }
        return static_cast<D3DRENDERSTATETYPE>(kMap[id]);
    }
    return static_cast<D3DRENDERSTATETYPE>(0);
}

// FX2 texture-stage state ID (103..120) -> D3DTEXTURESTAGESTATETYPE.
D3DTEXTURESTAGESTATETYPE fx2ToD3dStageState(uint32_t id)
{
    switch (id)
    {
    case 103: return D3DTSS_COLOROP;
    case 104: return D3DTSS_COLORARG0;
    case 105: return D3DTSS_COLORARG1;
    case 106: return D3DTSS_COLORARG2;
    case 107: return D3DTSS_ALPHAOP;
    case 108: return D3DTSS_ALPHAARG0;
    case 109: return D3DTSS_ALPHAARG1;
    case 110: return D3DTSS_ALPHAARG2;
    case 111: return D3DTSS_RESULTARG;
    case 112: return D3DTSS_BUMPENVMAT00;
    case 113: return D3DTSS_BUMPENVMAT01;
    case 114: return D3DTSS_BUMPENVMAT10;
    case 115: return D3DTSS_BUMPENVMAT11;
    case 116: return D3DTSS_TEXCOORDINDEX;
    case 117: return D3DTSS_BUMPENVLSCALE;
    case 118: return D3DTSS_BUMPENVLOFFSET;
    case 119: return D3DTSS_TEXTURETRANSFORMFLAGS;
    case 120: return D3DTSS_CONSTANT;
    default:  return static_cast<D3DTEXTURESTAGESTATETYPE>(0);
    }
}

// FX2 sampler-state ID (165..177) -> D3DSAMPLERSTATETYPE.
D3DSAMPLERSTATETYPE fx2ToD3dSamplerState(uint32_t id)
{
    switch (id)
    {
    case 165: return D3DSAMP_ADDRESSU;
    case 166: return D3DSAMP_ADDRESSV;
    case 167: return D3DSAMP_ADDRESSW;
    case 168: return D3DSAMP_BORDERCOLOR;
    case 169: return D3DSAMP_MAGFILTER;
    case 170: return D3DSAMP_MINFILTER;
    case 171: return D3DSAMP_MIPFILTER;
    case 172: return D3DSAMP_MIPMAPLODBIAS;
    case 173: return D3DSAMP_MAXMIPLEVEL;
    case 174: return D3DSAMP_MAXANISOTROPY;
    case 175: return D3DSAMP_SRGBTEXTURE;
    case 176: return D3DSAMP_ELEMENTINDEX;
    case 177: return D3DSAMP_DMAPOFFSET;
    default:  return static_cast<D3DSAMPLERSTATETYPE>(0);
    }
}

// Upgrade legacy SM1 profiles to SM2 for vkd3d-shader 2.2 d3dbc output.
std::string normalizeProfile(const std::string& p)
{
    const std::string lp = toLowerAscii(p);
    if (lp == "vs_1_0" || lp == "vs_1_1") return "vs_2_0";
    if (lp == "ps_1_0" || lp == "ps_1_1" || lp == "ps_1_2" || lp == "ps_1_3" || lp == "ps_1_4")
        return "ps_2_0";
    return lp;
}

void replaceAllStr(std::string& s, const char* from, const char* to)
{
    const size_t fl = std::strlen(from);
    const size_t tl = std::strlen(to);
    size_t pos = 0;
    while ((pos = s.find(from, pos)) != std::string::npos)
    {
        s.replace(pos, fl, to);
        pos += tl;
    }
}

// Patch known BF2 HLSL constructs accepted by fxc/d3dx9_25 but rejected by vkd3d-shader 2.2.
void patchHlslForVkd3d(std::string& s)
{
    replaceAllStr(s, "sampler2D inHeightSampler", "sampler inHeightSampler");
    replaceAllStr(s, "pow(fogVals.x, 3)", "pow(saturate(fogVals.x), 3)");
    replaceAllStr(s, "pow(fogVals.x,3)", "pow(saturate(fogVals.x), 3)");
    replaceAllStr(s, "pow(fogVals.x, 3.0)", "pow(saturate(fogVals.x), 3.0)");
    replaceAllStr(s, "pow(fogVals.x,3.0)", "pow(saturate(fogVals.x), 3.0)");
    // Strip legacy profile prefix inside register(vs_2_0, c12) -> register(c12).
    size_t pos = 0;
    auto isId = [](char c) {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
    };
    while ((pos = s.find("register", pos)) != std::string::npos)
    {
        const bool prevOk = (pos == 0) || !isId(s[pos - 1]);
        if (!prevOk || (pos + 8 < s.size() && isId(s[pos + 8]))) { pos += 8; continue; }
        size_t p = pos + 8;
        while (p < s.size() && std::isspace(static_cast<unsigned char>(s[p]))) ++p;
        if (p >= s.size() || s[p] != '(') { pos = p; continue; }
        const size_t openParen = p++;
        while (p < s.size() && std::isspace(static_cast<unsigned char>(s[p]))) ++p;
        const size_t tokStart = p;
        while (p < s.size() && isId(s[p])) ++p;
        const std::string tok = toLowerAscii(s.substr(tokStart, p - tokStart));
        if (tok.size() >= 6 && (tok.compare(0, 3, "vs_") == 0 || tok.compare(0, 3, "ps_") == 0))
        {
            while (p < s.size() && std::isspace(static_cast<unsigned char>(s[p]))) ++p;
            if (p < s.size() && s[p] == ',')
            {
                s.erase(openParen + 1, (p + 1) - (openParen + 1));
                pos = openParen + 1;
                continue;
            }
        }
        pos = p;
    }
}

void patchRawBf2Source(std::string& s)
{
    static const char kFrom[] = "diffuse += lightmap.r * CEXP(SinglePointColor);";
    static const char kTo[]   = "#if _LIGHTMAP_\ndiffuse += lightmap.r * CEXP(SinglePointColor);\n#endif";
    const size_t pos = s.find(kFrom);
    if (pos != std::string::npos)
        s.replace(pos, sizeof(kFrom) - 1, kTo);
    // D3dx9EffectBf2fx compiles ps_1_x HLSL to ps_2_0 bytecode, and the CPU supplies
    // un-halved Linear/1X lighting constants (Lights[0].color=0.84, StaticSkyColor=0.55,
    // SinglePointColor=0.80). Disabling RaCommon.fx's legacy ps_1_x 2x CEXP expansion
    // prevents 2x overexposure on sunlit facades, cranes, and buildings.
    replaceAllStr(s, "#define CEXP(constant) (2.f * constant)", "#define CEXP(constant) constant");
}

void parseCtabTypeInfo(const unsigned char* ctab, size_t ctabSize, uint32_t typeOff,
                       bf2fx::Type& out, int depth = 0)
{
    if (depth > 8 || static_cast<size_t>(typeOff) + 10 > ctabSize) return;
    out.cls = readU16LE(ctab + typeOff + 0);
    out.type = readU16LE(ctab + typeOff + 2);
    out.rows = readU16LE(ctab + typeOff + 4);
    out.columns = readU16LE(ctab + typeOff + 6);
    out.elements = readU16LE(ctab + typeOff + 8);
    if (static_cast<size_t>(typeOff) + 16 <= ctabSize)
    {
        const uint16_t memberCount = readU16LE(ctab + typeOff + 10);
        const uint32_t memberInfoOff = readU32LE(ctab + typeOff + 12);
        if (memberCount > 0 && memberInfoOff > 0)
        {
            out.members.reserve(memberCount);
            for (uint16_t m = 0; m < memberCount; ++m)
            {
                const size_t mo = static_cast<size_t>(memberInfoOff) + static_cast<size_t>(m) * 8;
                if (mo + 8 > ctabSize) break;
                const uint32_t mNameOff = readU32LE(ctab + mo);
                const uint32_t mTypeOff = readU32LE(ctab + mo + 4);
                bf2fx::Type mt;
                if (mNameOff < ctabSize)
                {
                    const char* np = reinterpret_cast<const char*>(ctab + mNameOff);
                    mt.name.assign(np, strnlen(np, ctabSize - mNameOff));
                }
                parseCtabTypeInfo(ctab, ctabSize, mTypeOff, mt, depth + 1);
                out.members.push_back(std::move(mt));
            }
        }
    }
}

bool parseD3dbcCtabToBf2fx(const bf2fx::Bytes& bc, bf2fx::Shader& shader)
{
    if (bc.size() < 4) return false;
    const unsigned char* raw = bc.data();
    const uint32_t ver = readU32LE(raw);
    shader.major = (ver >> 8) & 0xFFu;
    shader.minor = ver & 0xFFu;
    const size_t wordCountTotal = bc.size() / 4;
    for (size_t i = 1; i < wordCountTotal; )
    {
        const uint32_t tok = readU32LE(raw + i * 4);
        if (tok == 0x0000FFFFu) break;
        const uint32_t opcode = tok & 0xFFFFu;
        if (opcode == 0xFFFEu)
        {
            const uint32_t cWords = (tok >> 16) & 0x7FFFu;
            if (i + 1 + cWords > wordCountTotal) break;
            if (cWords >= 8 && readU32LE(raw + (i + 1) * 4) == 0x42415443u) // "CTAB"
            {
                const unsigned char* ctab = raw + (i + 2) * 4;
                const size_t ctabSize = static_cast<size_t>(cWords - 1) * 4;
                if (ctabSize >= 28)
                {
                    const uint32_t numConsts = readU32LE(ctab + 12);
                    const uint32_t infoOff = readU32LE(ctab + 16);
                    for (uint32_t c = 0; c < numConsts; ++c)
                    {
                        const size_t entryOff = static_cast<size_t>(infoOff) + static_cast<size_t>(c) * 20;
                        if (entryOff + 20 > ctabSize) break;
                        const uint32_t nameOff = readU32LE(ctab + entryOff);
                        if (nameOff >= ctabSize) continue;
                        const char* namePtr = reinterpret_cast<const char*>(ctab + nameOff);
                        const size_t nameLen = strnlen(namePtr, ctabSize - nameOff);
                        if (!nameLen) continue;

                        bf2fx::Binding b;
                        b.type.name.assign(namePtr, nameLen);
                        b.set = readU16LE(ctab + entryOff + 4);
                        b.index = readU16LE(ctab + entryOff + 6);
                        b.count = readU16LE(ctab + entryOff + 8);
                        const uint32_t typeOff = readU32LE(ctab + entryOff + 12);
                        parseCtabTypeInfo(ctab, ctabSize, typeOff, b.type);
                        shader.bindings.push_back(std::move(b));
                    }
                }
                return true;
            }
            i += 1 + cWords;
            continue;
        }
        const uint32_t instWords = (tok >> 24) & 0xFu;
        i += 1 + instWords;
    }
    return true;
}

class Vkd3dShaderBackend final : public bf2fx::ShaderBackend
{
public:
    bool compile(const bf2fx::ShaderJob& job, const std::string& shaderText,
                 bf2fx::Bytes& bytecode, std::string& error) override
    {
        if (job.function.empty() && !job.asmText.empty())
            return bf2fx::assemble(job.asmText, bytecode, error);
        std::string full = shaderText;
        if (!job.wrapper.empty())
            full += "\n" + job.wrapper;
        patchHlslForVkd3d(full);
        const std::string prof = normalizeProfile(job.profile);
        return compileHlsl(full, prof, job.entry, bytecode, error);
    }

    bool reflect(bf2fx::Shader& shader, const std::vector<bf2fx::SamplerSlot>&, std::string&) override
    {
        return parseD3dbcCtabToBf2fx(shader.bytecode, shader);
    }

private:
    static uint64_t fnv1a64(uint64_t h, const void* data, size_t n)
    {
        const auto* p = static_cast<const unsigned char*>(data);
        for (size_t i = 0; i < n; ++i)
        {
            h ^= p[i];
            h *= 1099511628211ULL;
        }
        return h;
    }

    static std::string cachePath(const std::string& hlsl, const std::string& profile,
                                 const std::string& entry)
    {
        if (std::getenv("BF2_NO_SHADER_CACHE")) return {};
        static std::string s_dir;
        static bool s_inited = false;
        if (!s_inited)
        {
            s_inited = true;
            std::string base = std::getenv("XDG_CACHE_HOME") ? std::getenv("XDG_CACHE_HOME")
                             : (std::getenv("HOME") ? std::string(std::getenv("HOME")) + "/.cache" : "/tmp");
            ::mkdir(base.c_str(), 0755);
            s_dir = base + "/openbf2_d3dbc";
            ::mkdir(s_dir.c_str(), 0755);
        }
        uint64_t h = 14695981039346656037ULL;
        const char z = '\0';
        h = fnv1a64(h, profile.data(), profile.size());
        h = fnv1a64(h, &z, 1);
        h = fnv1a64(h, entry.data(), entry.size());
        h = fnv1a64(h, &z, 1);
        h = fnv1a64(h, hlsl.data(), hlsl.size());
        char name[256];
        std::snprintf(name, sizeof(name), "%s/%016llx_%zu.d3dbc",
                      s_dir.c_str(), static_cast<unsigned long long>(h), hlsl.size());
        return name;
    }

    static bool compileHlsl(const std::string& hlsl, const std::string& profile,
                            const std::string& entry, bf2fx::Bytes& out, std::string& error)
    {
        const std::string cpath = cachePath(hlsl, profile, entry);
        if (!cpath.empty())
        {
            if (FILE* f = std::fopen(cpath.c_str(), "rb"))
            {
                std::fseek(f, 0, SEEK_END);
                const long sz = std::ftell(f);
                std::fseek(f, 0, SEEK_SET);
                if (sz > 0)
                {
                    out.resize(static_cast<size_t>(sz));
                    const size_t got = std::fread(out.data(), 1, static_cast<size_t>(sz), f);
                    std::fclose(f);
                    if (got == static_cast<size_t>(sz))
                        return true;
                    out.clear();
                }
                else
                {
                    std::fclose(f);
                }
            }
        }
        vkd3d_shader_compile_option opts[2];
        opts[0].name = VKD3D_SHADER_COMPILE_OPTION_API_VERSION;
        opts[0].value = VKD3D_SHADER_API_VERSION_1_14;
        opts[1].name = VKD3D_SHADER_COMPILE_OPTION_BACKWARD_COMPATIBILITY;
        opts[1].value = VKD3D_SHADER_COMPILE_OPTION_BACKCOMPAT_ALLOW_HALF_GLOBALS;

        vkd3d_shader_hlsl_source_info hlslInfo;
        std::memset(&hlslInfo, 0, sizeof(hlslInfo));
        hlslInfo.type = VKD3D_SHADER_STRUCTURE_TYPE_HLSL_SOURCE_INFO;
        hlslInfo.profile = profile.c_str();
        hlslInfo.entry_point = entry.c_str();

        vkd3d_shader_compile_info info;
        std::memset(&info, 0, sizeof(info));
        info.type = VKD3D_SHADER_STRUCTURE_TYPE_COMPILE_INFO;
        info.next = &hlslInfo;
        info.source.code = hlsl.data();
        info.source.size = hlsl.size();
        info.source_type = VKD3D_SHADER_SOURCE_HLSL;
        info.target_type = VKD3D_SHADER_TARGET_D3D_BYTECODE;
        info.options = opts;
        info.option_count = 2;
        info.log_level = VKD3D_SHADER_LOG_ERROR;

        vkd3d_shader_code code;
        std::memset(&code, 0, sizeof(code));
        char* msgs = 0;
        int ret = vkd3d_shader_compile(&info, &code, &msgs);
        if (ret != VKD3D_OK && profile == "vs_2_0" && msgs &&
            std::strstr(msgs, "E9015") != 0)
        {
            vkd3d_shader_free_messages(msgs);
            msgs = 0;
            hlslInfo.profile = "vs_3_0";
            ret = vkd3d_shader_compile(&info, &code, &msgs);
        }
        if (msgs)
        {
            error.assign(msgs);
            vkd3d_shader_free_messages(msgs);
        }
        if (ret != VKD3D_OK || !code.code || !code.size)
            return false;
        const auto* bytes = static_cast<const uint8_t*>(code.code);
        out.assign(bytes, bytes + code.size);
        vkd3d_shader_free_shader_code(&code);
        if (!cpath.empty())
        {
            const std::string tmp = cpath + "." + std::to_string(static_cast<long>(::getpid())) + ".tmp";
            if (FILE* f = std::fopen(tmp.c_str(), "wb"))
            {
                const size_t wrote = std::fwrite(out.data(), 1, out.size(), f);
                std::fclose(f);
                if (wrote == out.size()) std::rename(tmp.c_str(), cpath.c_str());
                else std::remove(tmp.c_str());
            }
        }
        return true;
    }
};

struct RawTexHolder
{
    IDirect3DBaseTexture9* tex = 0;
    explicit RawTexHolder(IDirect3DBaseTexture9* t) : tex(t)
    {
        if (tex) tex->AddRef();
    }
    ~RawTexHolder()
    {
        if (tex) tex->Release();
    }
};

inline bool isLeakyRenderState(D3DRENDERSTATETYPE st)
{
    return st == D3DRS_COLORWRITEENABLE || st == D3DRS_COLORWRITEENABLE1 ||
           st == D3DRS_COLORWRITEENABLE2 || st == D3DRS_COLORWRITEENABLE3 ||
           st == D3DRS_FOGENABLE || st == D3DRS_STENCILENABLE ||
           st == D3DRS_SCISSORTESTENABLE || st == D3DRS_BLENDOP ||
           st == D3DRS_DEPTHBIAS || st == D3DRS_SLOPESCALEDEPTHBIAS ||
           st == D3DRS_FILLMODE || st == D3DRS_ZFUNC || st == D3DRS_ALPHAFUNC;
}

class Bf2fxD3DXEffect final : public ID3DXEffect
{
public:
    Bf2fxD3DXEffect(IDirect3DDevice9* dev, bf2fx::Description desc)
        : m_device(dev), m_runtime(std::move(desc))
    {
        if (m_device) m_device->AddRef();
        const auto& d = m_runtime.description();
        for (size_t i = 0; i < d.shaders.size(); ++i)
        {
            const auto& sh = d.shaders[i];
            if (sh.bytecode.empty() || !m_device) continue;
            if (sh.stage == bf2fx::VertexShader)
            {
                IDirect3DVertexShader9* vs = 0;
                const HRESULT hr = m_device->CreateVertexShader(reinterpret_cast<const DWORD*>(sh.bytecode.data()), &vs);
                if (SUCCEEDED(hr) && vs)
                    m_vsByObject[sh.object] = vs;
                else
                {
                    static int s_vsFail = 0;
                    if (s_vsFail < 10) { ++s_vsFail; std::fprintf(stderr, "[bf2fx CreateVS FAIL] obj=%u hr=0x%lx sz=%zu\n", sh.object, (unsigned long)hr, sh.bytecode.size()); std::fflush(stderr); }
                }
            }
            else if (sh.stage == bf2fx::PixelShader)
            {
                IDirect3DPixelShader9* ps = 0;
                const HRESULT hr = m_device->CreatePixelShader(reinterpret_cast<const DWORD*>(sh.bytecode.data()), &ps);
                if (SUCCEEDED(hr) && ps)
                    m_psByObject[sh.object] = ps;
                else
                {
                    static int s_psFail = 0;
                    if (s_psFail < 10) { ++s_psFail; std::fprintf(stderr, "[bf2fx CreatePS FAIL] obj=%u hr=0x%lx sz=%zu\n", sh.object, (unsigned long)hr, sh.bytecode.size()); std::fflush(stderr); }
                }
            }
        }
        // Select first technique by default.
        if (!d.techniques.empty())
            m_currentTech = 0;
    }

    ~Bf2fxD3DXEffect()
    {
        for (auto& kv : m_vsByObject) if (kv.second) kv.second->Release();
        for (auto& kv : m_psByObject) if (kv.second) kv.second->Release();
        if (m_stateManager) m_stateManager->Release();
        if (m_device) m_device->Release();
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void** out) override
    {
        if (!out) return E_POINTER;
        *out = static_cast<ID3DXEffect*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(++m_refCount); }
    ULONG STDMETHODCALLTYPE Release() override
    {
        const long r = --m_refCount;
        if (r == 0) delete this;
        return static_cast<ULONG>(r);
    }

    HRESULT STDMETHODCALLTYPE GetDesc(D3DXEFFECT_DESC* desc) override
    {
        if (!desc) return E_INVALIDARG;
        std::memset(desc, 0, sizeof(*desc));
        const auto& d = m_runtime.description();
        desc->Parameters = static_cast<UINT>(d.parameters.size());
        desc->Techniques = static_cast<UINT>(d.techniques.size());
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetParameterDesc(D3DXHANDLE h, D3DXPARAMETER_DESC* desc) override
    {
        if (!desc) return E_INVALIDARG;
        std::memset(desc, 0, sizeof(*desc));
        if (const bf2fx::Value* ann = decodeAnnotation(h))
        {
            desc->Name = cachedName(ann->type.name);
            desc->Semantic = ann->semantic.empty() ? 0 : cachedName(ann->semantic);
            desc->Class = static_cast<D3DXPARAMETER_CLASS>(ann->type.cls);
            desc->Type = static_cast<D3DXPARAMETER_TYPE>(ann->type.type);
            desc->Rows = ann->type.rows;
            desc->Columns = ann->type.columns;
            desc->Elements = ann->type.elements;
            desc->Bytes = static_cast<UINT>(ann->type.rows * ann->type.columns * std::max<uint32_t>(1u, ann->type.elements) * 4u);
            return S_OK;
        }
        bf2fx::ParameterDesc pd;
        if (!m_runtime.getParameterDesc(decodeParam(h), pd)) return E_INVALIDARG;
        desc->Name = cachedName(pd.type.name);
        desc->Semantic = pd.semantic.empty() ? 0 : cachedName(pd.semantic);
        desc->Class = static_cast<D3DXPARAMETER_CLASS>(pd.type.cls);
        desc->Type = static_cast<D3DXPARAMETER_TYPE>(pd.type.type);
        desc->Rows = pd.type.rows;
        desc->Columns = pd.type.columns;
        desc->Elements = pd.type.elements;
        desc->Bytes = pd.bytes;
        desc->Annotations = pd.annotations;
        desc->Flags = pd.flags;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetTechniqueDesc(D3DXHANDLE h, D3DXTECHNIQUE_DESC* desc) override
    {
        if (!desc) return E_INVALIDARG;
        const int ti = decodeTech(h);
        const auto& techs = m_runtime.description().techniques;
        if (ti < 0 || static_cast<size_t>(ti) >= techs.size()) return E_INVALIDARG;
        std::memset(desc, 0, sizeof(*desc));
        desc->Name = techs[ti].name.c_str();
        desc->Passes = static_cast<UINT>(techs[ti].passes.size());
        desc->Annotations = static_cast<UINT>(techs[ti].annotations.size());
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPassDesc(D3DXHANDLE h, D3DXPASS_DESC* desc) override
    {
        if (!desc) return E_INVALIDARG;
        std::memset(desc, 0, sizeof(*desc));
        (void)h;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetFunctionDesc(D3DXHANDLE, D3DXFUNCTION_DESC* desc) override
    {
        if (!desc) return E_INVALIDARG;
        std::memset(desc, 0, sizeof(*desc));
        return S_OK;
    }
    D3DXHANDLE STDMETHODCALLTYPE GetParameter(D3DXHANDLE parent, UINT index) override
    {
        if (!parent)
        {
            if (index >= m_runtime.description().parameters.size()) return 0;
            bf2fx::Handle h;
            h.parameter = index;
            return encodeParam(h);
        }
        return encodeParam(m_runtime.getParameterMember(decodeParam(parent), index));
    }
    D3DXHANDLE STDMETHODCALLTYPE GetParameterByName(D3DXHANDLE parent, const char* name) override
    {
        if (!name) return 0;
        if (!parent)
        {
            bf2fx::Handle h = m_runtime.getParameterByName(name);
            if (!h)
            {
                const std::string lname = toLowerAscii(name);
                const auto& params = m_runtime.description().parameters;
                for (uint32_t i = 0; i < params.size(); ++i)
                {
                    if (toLowerAscii(params[i].value.type.name) == lname)
                    {
                        h.parameter = i;
                        break;
                    }
                }
            }
            return encodeParam(h);
        }
        return encodeParam(m_runtime.getParameterMember(decodeParam(parent), name));
    }
    D3DXHANDLE STDMETHODCALLTYPE GetParameterBySemantic(D3DXHANDLE, const char* sem) override
    {
        if (!sem) return 0;
        const std::string lsem = toLowerAscii(sem);
        const auto& params = m_runtime.description().parameters;
        for (uint32_t i = 0; i < params.size(); ++i)
        {
            if (toLowerAscii(params[i].value.semantic) == lsem)
            {
                bf2fx::Handle h;
                h.parameter = i;
                return encodeParam(h);
            }
        }
        return 0;
    }
    D3DXHANDLE STDMETHODCALLTYPE GetParameterElement(D3DXHANDLE parent, UINT index) override
    {
        return encodeParam(m_runtime.getParameterElement(decodeParam(parent), index));
    }
    D3DXHANDLE STDMETHODCALLTYPE GetTechnique(UINT index) override
    {
        if (index >= m_runtime.description().techniques.size()) return 0;
        return encodeTech(static_cast<int>(index));
    }
    D3DXHANDLE STDMETHODCALLTYPE GetTechniqueByName(const char* name) override
    {
        if (!name) return 0;
        int ti = m_runtime.getTechniqueByName(name);
        if (ti < 0)
        {
            const std::string lname = toLowerAscii(name);
            const auto& techs = m_runtime.description().techniques;
            for (size_t i = 0; i < techs.size(); ++i)
            {
                if (toLowerAscii(techs[i].name) == lname)
                {
                    ti = static_cast<int>(i);
                    break;
                }
            }
        }
        return (ti >= 0) ? encodeTech(ti) : 0;
    }
    D3DXHANDLE STDMETHODCALLTYPE GetPass(D3DXHANDLE, UINT index) override
    {
        return reinterpret_cast<D3DXHANDLE>(static_cast<uintptr_t>(0x200000u + index));
    }
    D3DXHANDLE STDMETHODCALLTYPE GetPassByName(D3DXHANDLE, const char*) override { return 0; }
    D3DXHANDLE STDMETHODCALLTYPE GetFunction(UINT) override { return 0; }
    D3DXHANDLE STDMETHODCALLTYPE GetFunctionByName(const char*) override { return 0; }
    D3DXHANDLE STDMETHODCALLTYPE GetAnnotation(D3DXHANDLE parent, UINT index) override
    {
        const auto* list = annotationsOf(parent);
        if (!list || index >= list->size()) return 0;
        return encodeAnnotation(&(*list)[index]);
    }
    D3DXHANDLE STDMETHODCALLTYPE GetAnnotationByName(D3DXHANDLE parent, const char* name) override
    {
        if (!name) return 0;
        const auto* list = annotationsOf(parent);
        if (!list) return 0;
        const std::string lname = toLowerAscii(name);
        for (const auto& a : *list)
        {
            if (toLowerAscii(a.type.name) == lname)
                return encodeAnnotation(&a);
        }
        return 0;
    }

    HRESULT STDMETHODCALLTYPE SetValue(D3DXHANDLE h, const void* d, UINT bytes) override
    {
        if (!d) return E_INVALIDARG;
        if (bytes <= 16) m_paramStatesDirty = true;
        const bf2fx::Handle bh = decodeParam(h);
        if (!m_runtime.setValue(bh, d, bytes))
        {
            static int s_svMiss = 0;
            if (s_svMiss < 25 && bh.parameter < m_runtime.description().parameters.size())
            {
                const auto& p = m_runtime.description().parameters[bh.parameter].value;
                ++s_svMiss;
                std::fprintf(stderr, "[bf2fx setValue MISS] name=%s bytes=%u elem=%u cls=%u type=%u rows=%u cols=%u elems=%u members=%zu\n",
                             p.type.name.c_str(), bytes, bh.element, p.type.cls, p.type.type,
                             p.type.rows, p.type.columns, p.type.elements, p.type.members.size());
                std::fflush(stderr);
            }
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetValue(D3DXHANDLE h, void* d, UINT bytes) override
    {
        if (!d) return E_INVALIDARG;
        return m_runtime.getValue(decodeParam(h), d, bytes) ? S_OK : E_FAIL;
    }
    HRESULT STDMETHODCALLTYPE SetBool(D3DXHANDLE h, WINBOOL b) override
    {
        m_paramStatesDirty = true;
        return m_runtime.setBool(decodeParam(h), b != 0) ? S_OK : S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetBool(D3DXHANDLE h, WINBOOL* b) override
    {
        if (!b) return E_INVALIDARG;
        if (const bf2fx::Value* ann = decodeAnnotation(h))
        {
            *b = (!ann->words.empty() && ann->words[0] != 0) ? TRUE : FALSE;
            return S_OK;
        }
        bool v = false;
        if (!m_runtime.getBool(decodeParam(h), v)) return E_FAIL;
        *b = v ? TRUE : FALSE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetBoolArray(D3DXHANDLE h, const WINBOOL* b, UINT c) override
    {
        if (!b) return E_INVALIDARG;
        return m_runtime.setBoolArray(decodeParam(h), reinterpret_cast<const int32_t*>(b), c) ? S_OK : S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetBoolArray(D3DXHANDLE h, WINBOOL* b, UINT c) override
    {
        if (!b) return E_INVALIDARG;
        return m_runtime.getBoolArray(decodeParam(h), reinterpret_cast<int32_t*>(b), c) ? S_OK : E_FAIL;
    }
    HRESULT STDMETHODCALLTYPE SetInt(D3DXHANDLE h, INT n) override
    {
        m_paramStatesDirty = true;
        return m_runtime.setInt(decodeParam(h), n) ? S_OK : S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetInt(D3DXHANDLE h, INT* n) override
    {
        if (!n) return E_INVALIDARG;
        if (const bf2fx::Value* ann = decodeAnnotation(h))
        {
            int32_t v = 0;
            if (!ann->words.empty()) std::memcpy(&v, &ann->words[0], 4);
            *n = v;
            return S_OK;
        }
        return m_runtime.getInt(decodeParam(h), *n) ? S_OK : E_FAIL;
    }
    HRESULT STDMETHODCALLTYPE SetIntArray(D3DXHANDLE h, const INT* n, UINT c) override
    {
        if (!n) return E_INVALIDARG;
        return m_runtime.setIntArray(decodeParam(h), n, c) ? S_OK : S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetIntArray(D3DXHANDLE h, INT* n, UINT c) override
    {
        if (!n) return E_INVALIDARG;
        if (const bf2fx::Value* ann = decodeAnnotation(h))
        {
            const uint32_t cols = std::max<uint32_t>(1u, ann->type.columns);
            for (UINT i = 0; i < c; ++i)
            {
                const size_t wi = static_cast<size_t>(i) * 4;
                int32_t v = 0;
                if (cols == 1 && wi < ann->words.size())
                    std::memcpy(&v, &ann->words[wi], 4);
                else if (i < ann->words.size())
                    std::memcpy(&v, &ann->words[i], 4);
                n[i] = v;
            }
            return S_OK;
        }
        return m_runtime.getIntArray(decodeParam(h), n, c) ? S_OK : E_FAIL;
    }
    HRESULT STDMETHODCALLTYPE SetFloat(D3DXHANDLE h, FLOAT f) override
    {
        m_paramStatesDirty = true;
        return m_runtime.setFloat(decodeParam(h), f) ? S_OK : S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetFloat(D3DXHANDLE h, FLOAT* f) override
    {
        if (!f) return E_INVALIDARG;
        return m_runtime.getFloat(decodeParam(h), *f) ? S_OK : E_FAIL;
    }
    HRESULT STDMETHODCALLTYPE SetFloatArray(D3DXHANDLE h, const FLOAT* f, UINT c) override
    {
        if (!f) return E_INVALIDARG;
        return m_runtime.setFloatArray(decodeParam(h), f, c) ? S_OK : S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetFloatArray(D3DXHANDLE h, FLOAT* f, UINT c) override
    {
        if (!f) return E_INVALIDARG;
        return m_runtime.getFloatArray(decodeParam(h), f, c) ? S_OK : E_FAIL;
    }
    HRESULT STDMETHODCALLTYPE SetVector(D3DXHANDLE h, const D3DXVECTOR4* v) override
    {
        if (!v) return E_INVALIDARG;
        std::array<float, 4> arr = { v->x, v->y, v->z, v->w };
        return m_runtime.setVector(decodeParam(h), arr) ? S_OK : S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetVector(D3DXHANDLE h, D3DXVECTOR4* v) override
    {
        if (!v) return E_INVALIDARG;
        std::array<float, 4> arr = { 0, 0, 0, 0 };
        if (!m_runtime.getVector(decodeParam(h), arr)) return E_FAIL;
        v->x = arr[0]; v->y = arr[1]; v->z = arr[2]; v->w = arr[3];
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetVectorArray(D3DXHANDLE h, const D3DXVECTOR4* v, UINT c) override
    {
        if (!v) return E_INVALIDARG;
        return m_runtime.setVectorArray(decodeParam(h), reinterpret_cast<const float*>(v), c) ? S_OK : S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetVectorArray(D3DXHANDLE h, D3DXVECTOR4* v, UINT c) override
    {
        if (!v) return E_INVALIDARG;
        return m_runtime.getVectorArray(decodeParam(h), reinterpret_cast<float*>(v), c) ? S_OK : E_FAIL;
    }
    HRESULT STDMETHODCALLTYPE SetMatrix(D3DXHANDLE h, const D3DXMATRIX* m) override
    {
        if (!m) return E_INVALIDARG;
        return m_runtime.setMatrix(decodeParam(h), &m->m[0][0], false) ? S_OK : S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetMatrix(D3DXHANDLE h, D3DXMATRIX* m) override
    {
        if (!m) return E_INVALIDARG;
        return m_runtime.getMatrix(decodeParam(h), &m->m[0][0], false) ? S_OK : E_FAIL;
    }
    HRESULT STDMETHODCALLTYPE SetMatrixArray(D3DXHANDLE h, const D3DXMATRIX* m, UINT c) override
    {
        if (!m) return E_INVALIDARG;
        return m_runtime.setMatrixArray(decodeParam(h), &m[0].m[0][0], c, false) ? S_OK : S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetMatrixArray(D3DXHANDLE h, D3DXMATRIX* m, UINT c) override
    {
        if (!m) return E_INVALIDARG;
        return m_runtime.getMatrixArray(decodeParam(h), &m[0].m[0][0], c, false) ? S_OK : E_FAIL;
    }
    HRESULT STDMETHODCALLTYPE SetMatrixPointerArray(D3DXHANDLE h, const D3DXMATRIX** m, UINT c) override
    {
        if (!m || !c) return S_OK;
        std::vector<float> flat(static_cast<size_t>(c) * 16, 0.0f);
        for (UINT i = 0; i < c; ++i)
            if (m[i]) std::memcpy(flat.data() + i * 16, &m[i]->m[0][0], 64);
        return m_runtime.setMatrixArray(decodeParam(h), flat.data(), c, false) ? S_OK : S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetMatrixPointerArray(D3DXHANDLE, D3DXMATRIX**, UINT) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE SetMatrixTranspose(D3DXHANDLE h, const D3DXMATRIX* m) override
    {
        if (!m) return E_INVALIDARG;
        return m_runtime.setMatrix(decodeParam(h), &m->m[0][0], true) ? S_OK : S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetMatrixTranspose(D3DXHANDLE h, D3DXMATRIX* m) override
    {
        if (!m) return E_INVALIDARG;
        return m_runtime.getMatrix(decodeParam(h), &m->m[0][0], true) ? S_OK : E_FAIL;
    }
    HRESULT STDMETHODCALLTYPE SetMatrixTransposeArray(D3DXHANDLE h, const D3DXMATRIX* m, UINT c) override
    {
        if (!m) return E_INVALIDARG;
        return m_runtime.setMatrixArray(decodeParam(h), &m[0].m[0][0], c, true) ? S_OK : S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetMatrixTransposeArray(D3DXHANDLE h, D3DXMATRIX* m, UINT c) override
    {
        if (!m) return E_INVALIDARG;
        return m_runtime.getMatrixArray(decodeParam(h), &m[0].m[0][0], c, true) ? S_OK : E_FAIL;
    }
    HRESULT STDMETHODCALLTYPE SetMatrixTransposePointerArray(D3DXHANDLE h, const D3DXMATRIX** m, UINT c) override
    {
        if (!m || !c) return S_OK;
        std::vector<float> flat(static_cast<size_t>(c) * 16, 0.0f);
        for (UINT i = 0; i < c; ++i)
            if (m[i]) std::memcpy(flat.data() + i * 16, &m[i]->m[0][0], 64);
        return m_runtime.setMatrixArray(decodeParam(h), flat.data(), c, true) ? S_OK : S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetMatrixTransposePointerArray(D3DXHANDLE, D3DXMATRIX**, UINT) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE SetString(D3DXHANDLE, const char*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE GetString(D3DXHANDLE h, const char** s) override
    {
        if (!s) return E_INVALIDARG;
        *s = "";
        if (const bf2fx::Value* ann = decodeAnnotation(h))
        {
            const auto& d = m_runtime.description();
            if (!ann->words.empty() && ann->words[0] < d.objects.size())
                *s = d.objects[ann->words[0]].c_str();
            else if (!ann->text.empty())
                *s = ann->text.c_str();
            return S_OK;
        }
        const bf2fx::Handle bh = decodeParam(h);
        const auto& d = m_runtime.description();
        if (bh.parameter >= d.parameters.size()) return E_INVALIDARG;
        const auto& v = d.parameters[bh.parameter].value;
        const uint32_t elem = (bh.element == UINT32_MAX) ? 0u : bh.element;
        if (elem < v.words.size() && v.words[elem] < d.objects.size())
        {
            *s = d.objects[v.words[elem]].c_str();
            return S_OK;
        }
        if (elem == 0 && !v.text.empty())
        {
            *s = v.text.c_str();
            return S_OK;
        }
        return E_FAIL;
    }
    HRESULT STDMETHODCALLTYPE SetTexture(D3DXHANDLE h, IDirect3DBaseTexture9* tex) override
    {
        std::shared_ptr<void> holder;
        if (tex) holder = std::make_shared<RawTexHolder>(tex);
        m_runtime.setTexture(decodeParam(h), holder);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetTexture(D3DXHANDLE h, IDirect3DBaseTexture9** tex) override
    {
        if (!tex) return E_INVALIDARG;
        *tex = 0;
        std::shared_ptr<void> holder;
        if (m_runtime.getTexture(decodeParam(h), holder) && holder)
        {
            auto* r = static_cast<RawTexHolder*>(holder.get());
            *tex = r->tex;
            if (*tex) (*tex)->AddRef();
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPixelShader(D3DXHANDLE, IDirect3DPixelShader9** ps) override
    {
        if (ps) *ps = 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetVertexShader(D3DXHANDLE, IDirect3DVertexShader9** vs) override
    {
        if (vs) *vs = 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetArrayRange(D3DXHANDLE, UINT, UINT) override { return S_OK; }

    HRESULT STDMETHODCALLTYPE GetPool(ID3DXEffectPool** pool) override
    {
        if (pool) *pool = 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetTechnique(D3DXHANDLE h) override
    {
        const int ti = decodeTech(h);
        if (ti < 0 || static_cast<size_t>(ti) >= m_runtime.description().techniques.size())
            return E_INVALIDARG;
        m_currentTech = ti;
        return S_OK;
    }
    D3DXHANDLE STDMETHODCALLTYPE GetCurrentTechnique() override
    {
        return (m_currentTech >= 0) ? encodeTech(m_currentTech) : 0;
    }
    HRESULT STDMETHODCALLTYPE ValidateTechnique(D3DXHANDLE h) override
    {
        const int ti = decodeTech(h);
        return (ti >= 0 && static_cast<size_t>(ti) < m_runtime.description().techniques.size()) ? S_OK : E_FAIL;
    }
    HRESULT STDMETHODCALLTYPE FindNextValidTechnique(D3DXHANDLE h, D3DXHANDLE* out) override
    {
        if (!out) return E_INVALIDARG;
        *out = 0;
        const int prev = h ? decodeTech(h) : -1;
        D3DCallbacks cb(*this);
        const int next = m_runtime.findNextValidTechnique(prev, cb);
        if (next < 0) return E_FAIL;
        *out = encodeTech(next);
        return S_OK;
    }
    WINBOOL STDMETHODCALLTYPE IsParameterUsed(D3DXHANDLE, D3DXHANDLE) override { return TRUE; }
    HRESULT STDMETHODCALLTYPE Begin(UINT* passes, DWORD) override
    {
        const auto& techs = m_runtime.description().techniques;
        if (m_currentTech < 0 || static_cast<size_t>(m_currentTech) >= techs.size()) return E_FAIL;
        if (passes) *passes = static_cast<UINT>(techs[m_currentTech].passes.size());
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE BeginPass(UINT passIdx) override
    {
        if (m_currentTech < 0 || (!m_stateManager && !m_device)) return E_FAIL;
        m_activePass = static_cast<int>(passIdx);
        m_paramStatesDirty = false;
        m_savedRS.clear();
        m_savedSS.clear();
        D3DCallbacks cb(*this, /*save=*/true, /*skipStates=*/false);
        return m_runtime.applyPass(static_cast<uint32_t>(m_currentTech), passIdx, cb) ? S_OK : E_FAIL;
    }
    HRESULT STDMETHODCALLTYPE CommitChanges() override
    {
        if (m_currentTech < 0 || m_activePass < 0 || (!m_stateManager && !m_device)) return S_OK;
        // Do not re-issue static pass render states on CommitChanges unless a scalar
        // parameter changed; otherwise SwiffRender's HUD stencil/alpha/colorwrite
        // overrides (and RenderQueues overrides) are clobbered between BeginPass and Draw.
        D3DCallbacks cb(*this, /*save=*/false, /*skipStates=*/!m_paramStatesDirty);
        m_paramStatesDirty = false;
        m_runtime.applyPass(static_cast<uint32_t>(m_currentTech), static_cast<uint32_t>(m_activePass), cb);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE EndPass() override
    {
        for (auto it = m_savedRS.rbegin(); it != m_savedRS.rend(); ++it)
        {
            if (m_stateManager) m_stateManager->SetRenderState(it->first, it->second);
            else if (m_device) m_device->SetRenderState(it->first, it->second);
        }
        m_savedRS.clear();
        for (auto it = m_savedSS.rbegin(); it != m_savedSS.rend(); ++it)
        {
            if (m_stateManager) m_stateManager->SetSamplerState(it->stage, it->type, it->value);
            else if (m_device) m_device->SetSamplerState(it->stage, it->type, it->value);
        }
        m_savedSS.clear();
        m_activePass = -1;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE End() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE GetDevice(IDirect3DDevice9** dev) override
    {
        if (!dev) return E_INVALIDARG;
        *dev = m_device;
        if (m_device) m_device->AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnLostDevice() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnResetDevice() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE SetStateManager(ID3DXEffectStateManager* mgr) override
    {
        if (mgr) mgr->AddRef();
        if (m_stateManager) m_stateManager->Release();
        m_stateManager = mgr;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetStateManager(ID3DXEffectStateManager** mgr) override
    {
        if (!mgr) return E_INVALIDARG;
        *mgr = m_stateManager;
        if (m_stateManager) m_stateManager->AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE BeginParameterBlock() override { return S_OK; }
    D3DXHANDLE STDMETHODCALLTYPE EndParameterBlock() override { return 0; }
    HRESULT STDMETHODCALLTYPE ApplyParameterBlock(D3DXHANDLE) override { return S_OK; }
#if D3DX_SDK_VERSION >= 26
    HRESULT STDMETHODCALLTYPE DeleteParameterBlock(D3DXHANDLE) override { return S_OK; }
#endif
    HRESULT STDMETHODCALLTYPE CloneEffect(IDirect3DDevice9*, ID3DXEffect** out) override
    {
        if (out) *out = 0;
        return E_NOTIMPL;
    }
#if D3DX_SDK_VERSION >= 27
    HRESULT STDMETHODCALLTYPE SetRawValue(D3DXHANDLE h, const void* d, UINT off, UINT bytes) override
    {
        return (off == 0) ? SetValue(h, d, bytes) : S_OK;
    }
#endif

private:
    struct SavedSS { DWORD stage; D3DSAMPLERSTATETYPE type; DWORD value; };

    class D3DCallbacks final : public bf2fx::Callbacks
    {
    public:
        explicit D3DCallbacks(Bf2fxD3DXEffect& fx, bool save = false, bool skipStates = false)
            : m_fx(fx), m_save(save), m_skipStates(skipStates) {}

        void state(uint32_t id, uint32_t index, const bf2fx::Value& v) override
        {
            if (m_skipStates) return;
            const uint32_t w = v.words.empty() ? 0u : v.words[0];
            if (id <= 102)
            {
                const D3DRENDERSTATETYPE rs = fx2ToD3dRenderState(id);
                if (!rs) return;
                if (m_save) m_fx.saveRS(rs);
                if (m_fx.m_stateManager) m_fx.m_stateManager->SetRenderState(rs, w);
                else if (m_fx.m_device) m_fx.m_device->SetRenderState(rs, w);
            }
            else if (id >= 103 && id <= 120)
            {
                const D3DTEXTURESTAGESTATETYPE tss = fx2ToD3dStageState(id);
                if (!tss) return;
                if (m_fx.m_stateManager) m_fx.m_stateManager->SetTextureStageState(index, tss, w);
                else if (m_fx.m_device) m_fx.m_device->SetTextureStageState(index, tss, w);
            }
            else if (id >= 148 && id <= 163)
            {
                const bool isVS = (id <= 155);
                if (id == 149 || id == 157)
                {
                    // Bool constant
                    const BOOL b = (w != 0) ? TRUE : FALSE;
                    if (m_fx.m_stateManager)
                    {
                        if (isVS) m_fx.m_stateManager->SetVertexShaderConstantB(index, &b, 1);
                        else      m_fx.m_stateManager->SetPixelShaderConstantB(index, &b, 1);
                    }
                    else if (m_fx.m_device)
                    {
                        if (isVS) m_fx.m_device->SetVertexShaderConstantB(index, &b, 1);
                        else      m_fx.m_device->SetPixelShaderConstantB(index, &b, 1);
                    }
                }
                else if (id == 150 || id == 158)
                {
                    // Int4 constant
                    int32_t iv[4] = { 0, 0, 0, 0 };
                    for (size_t c = 0; c < 4 && c < v.words.size(); ++c)
                        std::memcpy(&iv[c], &v.words[c], 4);
                    if (m_fx.m_stateManager)
                    {
                        if (isVS) m_fx.m_stateManager->SetVertexShaderConstantI(index, iv, 1);
                        else      m_fx.m_stateManager->SetPixelShaderConstantI(index, iv, 1);
                    }
                    else if (m_fx.m_device)
                    {
                        if (isVS) m_fx.m_device->SetVertexShaderConstantI(index, iv, 1);
                        else      m_fx.m_device->SetPixelShaderConstantI(index, iv, 1);
                    }
                }
                else
                {
                    // Float4 constant (VertexShaderConstantF/1..4, PixelShaderConstantF/1..4)
                    const UINT maxReg = isVS ? 256u : 224u;
                    if (index < maxReg && !v.words.empty())
                    {
                        const UINT regs = static_cast<UINT>((v.words.size() + 3) / 4);
                        const UINT count = std::min<UINT>(regs, maxReg - index);
                        std::vector<float> fv(static_cast<size_t>(count) * 4, 0.0f);
                        for (size_t i = 0; i < v.words.size() && i < fv.size(); ++i)
                            std::memcpy(&fv[i], &v.words[i], 4);
                        if (m_fx.m_stateManager)
                        {
                            if (isVS) m_fx.m_stateManager->SetVertexShaderConstantF(index, fv.data(), count);
                            else      m_fx.m_stateManager->SetPixelShaderConstantF(index, fv.data(), count);
                        }
                        else if (m_fx.m_device)
                        {
                            if (isVS) m_fx.m_device->SetVertexShaderConstantF(index, fv.data(), count);
                            else      m_fx.m_device->SetPixelShaderConstantF(index, fv.data(), count);
                        }
                    }
                }
            }
            else if (id >= 165 && id <= 177)
            {
                const D3DSAMPLERSTATETYPE ss = fx2ToD3dSamplerState(id);
                if (!ss) return;
                if (m_save && ss == D3DSAMP_MIPMAPLODBIAS) m_fx.saveSS(index, ss);
                if (m_fx.m_stateManager) m_fx.m_stateManager->SetSamplerState(index, ss, w);
                else if (m_fx.m_device) m_fx.m_device->SetSamplerState(index, ss, w);
            }
        }

        void shader(uint32_t stage, const bf2fx::Shader* sh) override
        {
            if (stage == bf2fx::VertexShader)
            {
                IDirect3DVertexShader9* vs = 0;
                if (sh)
                {
                    auto it = m_fx.m_vsByObject.find(sh->object);
                    if (it != m_fx.m_vsByObject.end()) vs = it->second;
                }
                if (m_fx.m_stateManager) m_fx.m_stateManager->SetVertexShader(vs);
                else if (m_fx.m_device) m_fx.m_device->SetVertexShader(vs);
            }
            else if (stage == bf2fx::PixelShader)
            {
                IDirect3DPixelShader9* ps = 0;
                if (sh)
                {
                    auto it = m_fx.m_psByObject.find(sh->object);
                    if (it != m_fx.m_psByObject.end()) ps = it->second;
                }
                if (m_fx.m_stateManager) m_fx.m_stateManager->SetPixelShader(ps);
                else if (m_fx.m_device) m_fx.m_device->SetPixelShader(ps);
            }
        }

        void constants(const bf2fx::Shader& sh, const bf2fx::Registers& regs) override
        {
            const bool isVS = (sh.stage == bf2fx::VertexShader);
            // Note: bf2fx::Registers::knownF and knownI are indexed per scalar component (reg*4 + c),
            // matching regs.f and regs.i. knownB is indexed per bool register (reg).
            auto regKnown = [](const std::vector<uint8_t>& k, size_t r) -> bool {
                const size_t base = r * 4;
                return base + 3 < k.size() && (k[base] || k[base + 1] || k[base + 2] || k[base + 3]);
            };
            const size_t maxF = std::min(std::min(regs.knownF.size() / 4, regs.f.size() / 4),
                                         static_cast<size_t>(isVS ? 256u : 224u));
            // Float4 runs
            for (size_t r = 0; r < maxF; )
            {
                if (!regKnown(regs.knownF, r)) { ++r; continue; }
                const size_t start = r;
                while (r < maxF && regKnown(regs.knownF, r)) ++r;
                const UINT cnt = static_cast<UINT>(r - start);
                if (m_fx.m_stateManager)
                {
                    if (isVS) m_fx.m_stateManager->SetVertexShaderConstantF(static_cast<UINT>(start), &regs.f[start * 4], cnt);
                    else      m_fx.m_stateManager->SetPixelShaderConstantF(static_cast<UINT>(start), &regs.f[start * 4], cnt);
                }
                else if (m_fx.m_device)
                {
                    if (isVS) m_fx.m_device->SetVertexShaderConstantF(static_cast<UINT>(start), &regs.f[start * 4], cnt);
                    else      m_fx.m_device->SetPixelShaderConstantF(static_cast<UINT>(start), &regs.f[start * 4], cnt);
                }
            }
            // Int4 runs
            const size_t maxI = std::min(std::min(regs.knownI.size() / 4, regs.i.size() / 4), static_cast<size_t>(16u));
            for (size_t r = 0; r < maxI; )
            {
                if (!regKnown(regs.knownI, r)) { ++r; continue; }
                const size_t start = r;
                while (r < maxI && regKnown(regs.knownI, r)) ++r;
                const UINT cnt = static_cast<UINT>(r - start);
                if (m_fx.m_stateManager)
                {
                    if (isVS) m_fx.m_stateManager->SetVertexShaderConstantI(static_cast<UINT>(start), &regs.i[start * 4], cnt);
                    else      m_fx.m_stateManager->SetPixelShaderConstantI(static_cast<UINT>(start), &regs.i[start * 4], cnt);
                }
                else if (m_fx.m_device)
                {
                    if (isVS) m_fx.m_device->SetVertexShaderConstantI(static_cast<UINT>(start), &regs.i[start * 4], cnt);
                    else      m_fx.m_device->SetPixelShaderConstantI(static_cast<UINT>(start), &regs.i[start * 4], cnt);
                }
            }
            // Bool runs
            const size_t maxB = std::min(std::min(regs.knownB.size(), regs.b.size()), static_cast<size_t>(16u));
            for (size_t r = 0; r < maxB; ++r)
            {
                if (!regs.knownB[r]) continue;
                const BOOL b = regs.b[r] ? TRUE : FALSE;
                if (m_fx.m_stateManager)
                {
                    if (isVS) m_fx.m_stateManager->SetVertexShaderConstantB(static_cast<UINT>(r), &b, 1);
                    else      m_fx.m_stateManager->SetPixelShaderConstantB(static_cast<UINT>(r), &b, 1);
                }
                else if (m_fx.m_device)
                {
                    if (isVS) m_fx.m_device->SetVertexShaderConstantB(static_cast<UINT>(r), &b, 1);
                    else      m_fx.m_device->SetPixelShaderConstantB(static_cast<UINT>(r), &b, 1);
                }
            }
        }

        void sampler(uint32_t, uint32_t slot, const bf2fx::Value& samp,
                     const std::shared_ptr<void>& texHolder) override
        {
            for (size_t i = 0; i < samp.stateIds.size() && i < samp.states.size(); ++i)
            {
                const uint32_t sid = samp.stateIds[i];
                if (sid >= 5 && sid <= 17)
                {
                    const D3DSAMPLERSTATETYPE ss = fx2ToD3dSamplerState(sid + 160);
                    if (!ss) continue;
                    const DWORD val = samp.states[i].words.empty() ? 0u : samp.states[i].words[0];
                    if (m_save && ss == D3DSAMP_MIPMAPLODBIAS) m_fx.saveSS(slot, ss);
                    if (m_fx.m_stateManager) m_fx.m_stateManager->SetSamplerState(slot, ss, val);
                    else if (m_fx.m_device) m_fx.m_device->SetSamplerState(slot, ss, val);
                }
            }
            if (texHolder)
            {
                auto* r = static_cast<RawTexHolder*>(texHolder.get());
                if (m_fx.m_stateManager) m_fx.m_stateManager->SetTexture(slot, r->tex);
                else if (m_fx.m_device) m_fx.m_device->SetTexture(slot, r->tex);
            }
        }

        bool validate(const bf2fx::Pass&, const bf2fx::Description&) override { return true; }

    private:
        Bf2fxD3DXEffect& m_fx;
        bool m_save;
        bool m_skipStates;
    };

    void saveRS(D3DRENDERSTATETYPE st)
    {
        if (!isLeakyRenderState(st) || !m_device) return;
        for (const auto& s : m_savedRS)
            if (s.first == st) return;
        DWORD prev = 0;
        if (SUCCEEDED(m_device->GetRenderState(st, &prev)))
            m_savedRS.push_back({ st, prev });
    }

    void saveSS(DWORD stage, D3DSAMPLERSTATETYPE type)
    {
        if (!m_device) return;
        for (const auto& s : m_savedSS)
            if (s.stage == stage && s.type == type) return;
        DWORD prev = 0;
        if (SUCCEEDED(m_device->GetSamplerState(stage, type, &prev)))
            m_savedSS.push_back({ stage, type, prev });
    }

    const char* cachedName(const std::string& s) const
    {
        auto it = m_names.find(s);
        if (it == m_names.end())
            it = m_names.emplace(s, s).first;
        return it->second.c_str();
    }

    D3DXHANDLE encodeParam(const bf2fx::Handle& h) const
    {
        if (!h) return 0;
        auto it = m_handleLookup.find({ h.parameter, h.element, h.member, h.memberElement });
        if (it != m_handleLookup.end())
            return reinterpret_cast<D3DXHANDLE>(static_cast<uintptr_t>(0x300000u + it->second));
        const uint32_t idx = static_cast<uint32_t>(m_handles.size());
        m_handles.push_back(h);
        m_handleLookup[{ h.parameter, h.element, h.member, h.memberElement }] = idx;
        return reinterpret_cast<D3DXHANDLE>(static_cast<uintptr_t>(0x300000u + idx));
    }

    bf2fx::Handle decodeParam(D3DXHANDLE raw) const
    {
        if (!raw) return {};
        const uintptr_t v = reinterpret_cast<uintptr_t>(raw);
        if (v >= 0x300000u && v < 0x300000u + m_handles.size())
            return m_handles[v - 0x300000u];
        bf2fx::Handle h = m_runtime.getParameterByName(raw);
        if (!h)
        {
            const std::string lname = toLowerAscii(raw);
            const auto& params = m_runtime.description().parameters;
            for (uint32_t i = 0; i < params.size(); ++i)
            {
                if (toLowerAscii(params[i].value.type.name) == lname)
                {
                    h.parameter = i;
                    return h;
                }
            }
            static int s_dpMiss = 0;
            if (s_dpMiss < 20)
            {
                ++s_dpMiss;
                std::fprintf(stderr, "[bf2fx decodeParam MISS] '%s'\n", raw);
                std::fflush(stderr);
            }
        }
        return h;
    }

    static D3DXHANDLE encodeTech(int ti)
    {
        return reinterpret_cast<D3DXHANDLE>(static_cast<uintptr_t>(0x100000u + ti));
    }

    static int decodeTech(D3DXHANDLE h)
    {
        const uintptr_t v = reinterpret_cast<uintptr_t>(h);
        if (v >= 0x100000u && v < 0x200000u)
            return static_cast<int>(v - 0x100000u);
        return -1;
    }

    long m_refCount = 1;
    IDirect3DDevice9* m_device = 0;
    ID3DXEffectStateManager* m_stateManager = 0;
    bf2fx::Runtime m_runtime;
    std::unordered_map<uint32_t, IDirect3DVertexShader9*> m_vsByObject;
    std::unordered_map<uint32_t, IDirect3DPixelShader9*> m_psByObject;
    int m_currentTech = -1;
    int m_activePass = -1;
    bool m_paramStatesDirty = false;
    std::vector<std::pair<D3DRENDERSTATETYPE, DWORD>> m_savedRS;
    std::vector<SavedSS> m_savedSS;
    const std::vector<bf2fx::Value>* annotationsOf(D3DXHANDLE parent) const
    {
        if (!parent) return 0;
        const auto& d = m_runtime.description();
        const int ti = decodeTech(parent);
        if (ti >= 0 && static_cast<size_t>(ti) < d.techniques.size())
            return &d.techniques[ti].annotations;
        const bf2fx::Handle ph = decodeParam(parent);
        if (ph.parameter < d.parameters.size())
            return &d.parameters[ph.parameter].annotations;
        return 0;
    }

    D3DXHANDLE encodeAnnotation(const bf2fx::Value* ann) const
    {
        if (!ann) return 0;
        for (size_t i = 0; i < m_annotations.size(); ++i)
            if (m_annotations[i] == ann)
                return reinterpret_cast<D3DXHANDLE>(static_cast<uintptr_t>(0x400000u + i));
        const size_t idx = m_annotations.size();
        m_annotations.push_back(ann);
        return reinterpret_cast<D3DXHANDLE>(static_cast<uintptr_t>(0x400000u + idx));
    }

    const bf2fx::Value* decodeAnnotation(D3DXHANDLE h) const
    {
        if (!h) return 0;
        const uintptr_t v = reinterpret_cast<uintptr_t>(h);
        if (v >= 0x400000u && v < 0x400000u + m_annotations.size())
            return m_annotations[v - 0x400000u];
        return 0;
    }

    mutable std::vector<const bf2fx::Value*> m_annotations;
    mutable std::vector<bf2fx::Handle> m_handles;
    mutable std::map<std::array<uint32_t, 4>, uint32_t> m_handleLookup;
    mutable std::unordered_map<std::string, std::string> m_names;
};

int vkd3dOpenInclude(const char* filename, bool local, const char* parentData,
                     void* context, struct vkd3d_shader_code* out)
{
    if (!context || !filename || !out) return VKD3D_ERROR;
    ID3DXInclude* inc = static_cast<ID3DXInclude*>(context);
    const void* data = 0;
    UINT bytes = 0;
    if (FAILED(inc->Open(local ? D3DXINC_LOCAL : D3DXINC_SYSTEM, filename, parentData, &data, &bytes)) || !data)
        return VKD3D_ERROR;
    std::string text(static_cast<const char*>(data), bytes);
    inc->Close(data);
    // Disable RaCommon.fx's legacy ps_1_x 2x CEXP expansion (CPU sends un-halved 1X colors).
    replaceAllStr(text, "#define CEXP(constant) (2.f * constant)", "#define CEXP(constant) constant");
    char* copy = static_cast<char*>(std::malloc(text.size() + 2));
    if (!copy) return VKD3D_ERROR;
    std::memcpy(copy, text.data(), text.size());
    copy[text.size()] = '\n';
    copy[text.size() + 1] = '\0';
    out->code = copy;
    out->size = text.size() + 1;
    return VKD3D_OK;
}

void vkd3dCloseInclude(const struct vkd3d_shader_code* code, void*)
{
    if (code && code->code) std::free(const_cast<void*>(code->code));
}

} // anonymous namespace

extern "C" HRESULT WINAPI D3DXCreateEffect(
    IDirect3DDevice9* device,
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
    if (!device || !srcData || srcDataLen == 0) return E_INVALIDARG;

    std::string patchedSrc(static_cast<const char*>(srcData), srcDataLen);
    patchRawBf2Source(patchedSrc);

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
    preproc.macros = macros.empty() ? 0 : macros.data();
    preproc.macro_count = static_cast<unsigned int>(macros.size());
    preproc.pfn_open_include = include ? &vkd3dOpenInclude : 0;
    preproc.pfn_close_include = include ? &vkd3dCloseInclude : 0;
    preproc.include_context = include;

    vkd3d_shader_compile_option opt;
    opt.name = VKD3D_SHADER_COMPILE_OPTION_API_VERSION;
    opt.value = VKD3D_SHADER_API_VERSION_1_14;

    vkd3d_shader_compile_info info;
    std::memset(&info, 0, sizeof(info));
    info.type = VKD3D_SHADER_STRUCTURE_TYPE_COMPILE_INFO;
    info.next = &preproc;
    info.source.code = patchedSrc.data();
    info.source.size = patchedSrc.size();
    info.source_type = VKD3D_SHADER_SOURCE_HLSL;
    info.target_type = VKD3D_SHADER_TARGET_FX;
    info.options = &opt;
    info.option_count = 1;
    info.log_level = VKD3D_SHADER_LOG_ERROR;

    vkd3d_shader_code ppCode;
    std::memset(&ppCode, 0, sizeof(ppCode));
    char* messages = 0;
    const int ppRet = vkd3d_shader_preprocess(&info, &ppCode, &messages);
    if (messages) vkd3d_shader_free_messages(messages);

    std::string ppText;
    if (ppRet == VKD3D_OK && ppCode.code && ppCode.size > 0)
    {
        ppText.assign(static_cast<const char*>(ppCode.code), ppCode.size);
        vkd3d_shader_free_shader_code(&ppCode);
    }
    else
    {
        ppText = std::move(patchedSrc);
    }

    Vkd3dShaderBackend backend;
    bf2fx::Description desc;
    bf2fx::BuildReport report;
    report.tolerateShaderFailures = true;
    std::string error;
    if (!bf2fx::build(ppText, backend, desc, error, &report))
    {
        std::fprintf(stderr, "[bf2fx fail] %s\n", error.c_str());
        return E_FAIL;
    }

    static int s_idx = 0;
    const char* psVer = "?";
    for (const auto& vm : macros)
        if (vm.name && std::strcmp(vm.name, "PSVERSION") == 0 && vm.value) psVer = vm.value;
    std::fprintf(stderr, "[bf2fx #%02d] psVer=%s techs=%zu params=%zu shaders=%u/%u fail=%zu\n",
                 ++s_idx, psVer, desc.techniques.size(), desc.parameters.size(),
                 report.compiled, report.shaders, report.shaderFailures.size());
    for (const auto& sf : report.shaderFailures)
        std::fprintf(stderr, "  [bf2fx sh-fail] %s\n", sf.c_str());
    std::fflush(stderr);

    if (desc.techniques.empty())
        return E_FAIL;

    if (effect)
        *effect = new Bf2fxD3DXEffect(device, std::move(desc));
    return S_OK;
}

#endif // !_WIN32
