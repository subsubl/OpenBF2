// [PLATFORM] Linux-only D3DXCreateEffect implementation backed by vkd3d-shader 2.2 (d3dbc)
// and DXVK-Native IDirect3DDevice9 vertex/pixel shaders.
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

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <sys/stat.h>
#include <unistd.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace {

inline bool isIdentStart(char c)
{
    return std::isalpha(static_cast<unsigned char>(c)) || c == '_';
}

inline bool isIdentChar(char c)
{
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
}

inline std::string toLowerAscii(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

inline std::string trim(const std::string& s)
{
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::string upgradeProfile(const std::string& p)
{
    std::string lp = toLowerAscii(p);
    if (lp == "vs_1_0" || lp == "vs_1_1") return "vs_2_0";
    if (lp == "ps_1_0" || lp == "ps_1_1" || lp == "ps_1_2" || lp == "ps_1_3" || lp == "ps_1_4")
        return "ps_2_0";
    return lp;
}

size_t findMatchingBrace(const std::string& s, size_t openPos)
{
    int depth = 0;
    for (size_t i = openPos; i < s.size(); ++i)
    {
        if (s[i] == '{') ++depth;
        else if (s[i] == '}')
        {
            --depth;
            if (depth == 0)
                return i;
        }
    }
    return std::string::npos;
}

size_t findMatchingAngle(const std::string& s, size_t openPos)
{
    int depth = 0;
    for (size_t i = openPos; i < s.size(); ++i)
    {
        if (s[i] == '<') ++depth;
        else if (s[i] == '>')
        {
            --depth;
            if (depth == 0)
                return i;
        }
    }
    return std::string::npos;
}

std::string stripComments(const std::string& src)
{
    std::string out;
    out.reserve(src.size());
    size_t i = 0;
    const size_t n = src.size();
    while (i < n)
    {
        if (i + 1 < n && src[i] == '/' && src[i + 1] == '/')
        {
            while (i < n && src[i] != '\n') ++i;
        }
        else if (i + 1 < n && src[i] == '/' && src[i + 1] == '*')
        {
            i += 2;
            while (i + 1 < n && !(src[i] == '*' && src[i + 1] == '/'))
            {
                if (src[i] == '\n') out.push_back('\n');
                ++i;
            }
            if (i + 1 < n) i += 2;
        }
        else
        {
            out.push_back(src[i++]);
        }
    }
    return out;
}

std::string stripLineDirectives(const std::string& src)
{
    std::string out;
    out.reserve(src.size());
    size_t i = 0;
    const size_t n = src.size();
    while (i < n)
    {
        size_t lineEnd = src.find('\n', i);
        if (lineEnd == std::string::npos) lineEnd = n;
        std::string line = src.substr(i, lineEnd - i);
        std::string t = trim(line);
        if (!t.empty() && t[0] == '#')
        {
            // Keep #pragma or skip #line from preprocessor
            if (t.compare(0, 5, "#line") == 0)
            {
                out.push_back('\n');
                i = (lineEnd < n) ? lineEnd + 1 : n;
                continue;
            }
        }
        out.append(line);
        if (lineEnd < n) out.push_back('\n');
        i = (lineEnd < n) ? lineEnd + 1 : n;
    }
    return out;
}

bool parseCompileExpr(const std::string& rhs, std::string& outProfile, std::string& outEntry, std::string& outArgs)
{
    outArgs.clear();
    size_t p = 0;
    while (p < rhs.size() && std::isspace(static_cast<unsigned char>(rhs[p]))) ++p;
    if (rhs.compare(p, 7, "compile") != 0 || (p + 7 < rhs.size() && isIdentChar(rhs[p + 7])))
        return false;
    p += 7;
    while (p < rhs.size() && std::isspace(static_cast<unsigned char>(rhs[p]))) ++p;
    size_t pStart = p;
    while (p < rhs.size() && isIdentChar(rhs[p])) ++p;
    if (p == pStart) return false;
    outProfile = upgradeProfile(rhs.substr(pStart, p - pStart));

    while (p < rhs.size() && std::isspace(static_cast<unsigned char>(rhs[p]))) ++p;
    size_t eStart = p;
    while (p < rhs.size() && isIdentChar(rhs[p])) ++p;
    if (p == eStart) return false;
    outEntry = rhs.substr(eStart, p - eStart);

    while (p < rhs.size() && std::isspace(static_cast<unsigned char>(rhs[p]))) ++p;
    if (p < rhs.size() && rhs[p] == '(')
    {
        size_t open = p++;
        int depth = 1;
        while (p < rhs.size() && depth > 0)
        {
            if (rhs[p] == '(') ++depth;
            else if (rhs[p] == ')') --depth;
            ++p;
        }
        if (depth == 0)
            outArgs = trim(rhs.substr(open + 1, p - open - 2));
    }
    return true;
}

DWORD parseBoolOrInt(const std::string& val, bool& ok)
{
    std::string lv = toLowerAscii(trim(val));
    ok = true;
    if (lv == "true") return 1;
    if (lv == "false") return 0;
    char* end = 0;
    long v = std::strtol(lv.c_str(), &end, 0);
    if (end != lv.c_str()) return static_cast<DWORD>(v);
    ok = false;
    return 0;
}

bool parseBlend(const std::string& val, DWORD& out)
{
    std::string lv = toLowerAscii(trim(val));
    if (lv == "zero") { out = D3DBLEND_ZERO; return true; }
    if (lv == "one") { out = D3DBLEND_ONE; return true; }
    if (lv == "srccolor") { out = D3DBLEND_SRCCOLOR; return true; }
    if (lv == "invsrccolor") { out = D3DBLEND_INVSRCCOLOR; return true; }
    if (lv == "srcalpha") { out = D3DBLEND_SRCALPHA; return true; }
    if (lv == "invsrcalpha") { out = D3DBLEND_INVSRCALPHA; return true; }
    if (lv == "destalpha") { out = D3DBLEND_DESTALPHA; return true; }
    if (lv == "invdestalpha") { out = D3DBLEND_INVDESTALPHA; return true; }
    if (lv == "destcolor") { out = D3DBLEND_DESTCOLOR; return true; }
    if (lv == "invdestcolor") { out = D3DBLEND_INVDESTCOLOR; return true; }
    return false;
}

bool parseCull(const std::string& val, DWORD& out)
{
    std::string lv = toLowerAscii(trim(val));
    if (lv == "none") { out = D3DCULL_NONE; return true; }
    if (lv == "cw") { out = D3DCULL_CW; return true; }
    if (lv == "ccw") { out = D3DCULL_CCW; return true; }
    return false;
}

bool parseAddress(const std::string& val, DWORD& out)
{
    std::string lv = toLowerAscii(trim(val));
    if (lv == "wrap") { out = D3DTADDRESS_WRAP; return true; }
    if (lv == "mirror") { out = D3DTADDRESS_MIRROR; return true; }
    if (lv == "clamp") { out = D3DTADDRESS_CLAMP; return true; }
    if (lv == "border") { out = D3DTADDRESS_BORDER; return true; }
    return false;
}

bool parseFilter(const std::string& val, DWORD& out)
{
    std::string lv = toLowerAscii(trim(val));
    if (lv == "none") { out = D3DTEXF_NONE; return true; }
    if (lv == "point") { out = D3DTEXF_POINT; return true; }
    if (lv == "linear") { out = D3DTEXF_LINEAR; return true; }
    if (lv == "anisotropic") { out = D3DTEXF_ANISOTROPIC; return true; }
    return false;
}

struct StateEntry
{
    D3DRENDERSTATETYPE state;
    DWORD value;
};

struct SamplerStateEntry
{
    DWORD stage;
    D3DSAMPLERSTATETYPE type;
    DWORD value;
};

struct TextureBind
{
    DWORD stage;
    std::string paramName;
};

struct ConstantBinding
{
    std::string nameLower;
    uint16_t registerSet = 0;   // 0=BOOL, 1=INT4, 2=FLOAT4, 3=SAMPLER
    uint16_t registerIndex = 0;
    uint16_t registerCount = 0;
    uint16_t typeClass = 0;     // D3DXPARAMETER_CLASS (2=MATRIX_ROWS, 3=MATRIX_COLUMNS)
    uint16_t elements = 0;
    uint16_t regsPerMatrix = 0; // rows for MATRIX_ROWS, cols for MATRIX_COLUMNS
};

inline uint32_t readU32LE(const unsigned char* p)
{
    return static_cast<uint32_t>(p[0])
         | (static_cast<uint32_t>(p[1]) << 8)
         | (static_cast<uint32_t>(p[2]) << 16)
         | (static_cast<uint32_t>(p[3]) << 24);
}

inline uint16_t readU16LE(const unsigned char* p)
{
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

void parseD3dbcCtab(const std::vector<unsigned char>& bc, std::vector<ConstantBinding>& out)
{
    out.clear();
    if (bc.size() < 8)
        return;

    const size_t wordCountTotal = bc.size() / 4;
    const unsigned char* raw = bc.data();
    size_t i = 1; // skip version token
    while (i < wordCountTotal)
    {
        const uint32_t tok = readU32LE(raw + i * 4);
        if (tok == 0x0000FFFFu) // end token
            break;

        const uint32_t opcode = tok & 0xFFFFu;
        if (opcode == 0xFFFEu) // comment token
        {
            const uint32_t cWords = (tok >> 16) & 0x7FFFu;
            if (i + 1 + cWords > wordCountTotal)
                break;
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
                        if (entryOff + 20 > ctabSize)
                            break;
                        const uint32_t nameOff = readU32LE(ctab + entryOff);
                        if (nameOff >= ctabSize)
                            continue;
                        const char* namePtr = reinterpret_cast<const char*>(ctab + nameOff);
                        const size_t maxLen = ctabSize - nameOff;
                        const size_t nameLen = strnlen(namePtr, maxLen);
                        if (nameLen == 0)
                            continue;

                        ConstantBinding b;
                        b.nameLower = toLowerAscii(std::string(namePtr, nameLen));
                        b.registerSet = readU16LE(ctab + entryOff + 4);
                        b.registerIndex = readU16LE(ctab + entryOff + 6);
                        b.registerCount = readU16LE(ctab + entryOff + 8);
                        const uint32_t typeOff = readU32LE(ctab + entryOff + 12);
                        if (typeOff + 10 <= ctabSize)
                        {
                            const uint16_t typeClass = readU16LE(ctab + typeOff + 0);
                            const uint16_t rows      = readU16LE(ctab + typeOff + 4);
                            const uint16_t cols      = readU16LE(ctab + typeOff + 6);
                            const uint16_t elements  = readU16LE(ctab + typeOff + 8);
                            b.typeClass = typeClass;
                            b.elements  = elements;
                            if (typeClass == 2)      b.regsPerMatrix = rows; // D3DXPC_MATRIX_ROWS
                            else if (typeClass == 3) b.regsPerMatrix = cols; // D3DXPC_MATRIX_COLUMNS
                        }
                        out.push_back(std::move(b));
                    }
                }
                return;
            }
            i += 1 + cWords;
            continue;
        }

        // Non-comment token: skip using instruction length (SM2/3 bits 24..27).
        const uint32_t instWords = (tok >> 24) & 0xFu;
        i += 1 + instWords;
    }
}

struct ParsedPass
{
    std::string name;
    std::string vsProfile;
    std::string vsEntry;
    std::string vsArgs;
    std::string psProfile;
    std::string psEntry;
    std::string psArgs;
    IDirect3DVertexShader9* vs = 0;
    IDirect3DPixelShader9* ps = 0;
    std::vector<ConstantBinding> vsConstants;
    std::vector<ConstantBinding> psConstants;
    std::vector<StateEntry> renderStates;
    struct ParamStateEntry { D3DRENDERSTATETYPE state; std::string paramNameLower; };
    std::vector<ParamStateEntry> paramRenderStates;
    std::vector<SamplerStateEntry> samplerStates;
    std::vector<TextureBind> textures;
};

struct ParsedAnnotation
{
    std::string name;
    std::vector<int> intValues;
};

struct ParsedTechnique
{
    std::string name;
    std::vector<ParsedAnnotation> annotations;
    std::vector<ParsedPass> passes;
    bool valid = false;
};

struct ParamSlot
{
    std::string name;
    std::string semantic;
    D3DXPARAMETER_CLASS paramClass = D3DXPC_SCALAR;
    D3DXPARAMETER_TYPE paramType = D3DXPT_FLOAT;
    UINT rows = 1;
    UINT columns = 1;
    UINT elements = 0;
    UINT bytes = 0;
    std::vector<unsigned char> data;
    std::vector<std::string> stringElements;
    IDirect3DBaseTexture9* texture = 0;
    bool isTexture = false;
    std::string samplerTextureLower;
    std::vector<std::pair<D3DSAMPLERSTATETYPE, DWORD>> samplerStates;
};

bool classifyHlslType(const std::string& rawType, D3DXPARAMETER_CLASS& outClass,
                      D3DXPARAMETER_TYPE& outType, UINT& outRows, UINT& outCols,
                      UINT& outBytes, bool& outIsTexture)
{
    const std::string t = toLowerAscii(rawType);
    outIsTexture = false;
    outRows = 1;
    outCols = 1;

    if (t == "float" || t == "half" || t == "scalar" || t == "double" || t == "vec1" || t == "float1" || t == "half1")
    {
        outClass = D3DXPC_SCALAR; outType = D3DXPT_FLOAT; outBytes = 4; return true;
    }
    if (t == "int" || t == "int1" || t == "uint" || t == "uint1" || t == "dword")
    {
        outClass = D3DXPC_SCALAR; outType = D3DXPT_INT; outBytes = 4; return true;
    }
    if (t == "bool")
    {
        outClass = D3DXPC_SCALAR; outType = D3DXPT_BOOL; outBytes = 4; return true;
    }
    if (t == "float2" || t == "half2" || t == "vec2")
    {
        outClass = D3DXPC_VECTOR; outType = D3DXPT_FLOAT; outCols = 2; outBytes = 8; return true;
    }
    if (t == "float3" || t == "half3" || t == "vec3")
    {
        outClass = D3DXPC_VECTOR; outType = D3DXPT_FLOAT; outCols = 3; outBytes = 12; return true;
    }
    if (t == "float4" || t == "half4" || t == "vec4")
    {
        outClass = D3DXPC_VECTOR; outType = D3DXPT_FLOAT; outCols = 4; outBytes = 16; return true;
    }
    if (t == "float3x3" || t == "half3x3" || t == "mat3" || t == "mat3x3")
    {
        outClass = D3DXPC_MATRIX_COLUMNS; outType = D3DXPT_FLOAT; outRows = 3; outCols = 3; outBytes = 36; return true;
    }
    if (t == "float4x3" || t == "half4x3" || t == "mat4x3")
    {
        outClass = D3DXPC_MATRIX_COLUMNS; outType = D3DXPT_FLOAT; outRows = 4; outCols = 3; outBytes = 48; return true;
    }
    if (t == "float3x4" || t == "half3x4" || t == "mat3x4")
    {
        outClass = D3DXPC_MATRIX_COLUMNS; outType = D3DXPT_FLOAT; outRows = 3; outCols = 4; outBytes = 48; return true;
    }
    if (t == "float4x4" || t == "half4x4" || t == "mat4" || t == "mat4x4" || t == "matrix")
    {
        outClass = D3DXPC_MATRIX_COLUMNS; outType = D3DXPT_FLOAT; outRows = 4; outCols = 4; outBytes = 64; return true;
    }
    if (t == "texture" || t == "texture2d" || t == "texturecube" || t == "texture3d" || t == "texture1d")
    {
        outClass = D3DXPC_OBJECT; outType = D3DXPT_TEXTURE; outIsTexture = true; outBytes = 0; return true;
    }
    if (t == "sampler" || t == "sampler2d" || t == "samplercube" || t == "sampler3d" || t == "sampler1d")
    {
        outClass = D3DXPC_OBJECT; outType = D3DXPT_SAMPLER; outIsTexture = true; outBytes = 0; return true;
    }
    if (t == "string")
    {
        outClass = D3DXPC_OBJECT; outType = D3DXPT_STRING; outBytes = 0; return true;
    }
    return false;
}

void parseGlobalParameters(const std::string& hlsl, std::vector<ParamSlot>& outParams)
{
    outParams.clear();
    const size_t n = hlsl.size();
    size_t i = 0;
    int braceDepth = 0;

    while (i < n)
    {
        const char c = hlsl[i];
        if (c == '/' && i + 1 < n && hlsl[i + 1] == '/')
        {
            i += 2;
            while (i < n && hlsl[i] != '\n') ++i;
            continue;
        }
        if (c == '/' && i + 1 < n && hlsl[i + 1] == '*')
        {
            i += 2;
            while (i + 1 < n && !(hlsl[i] == '*' && hlsl[i + 1] == '/')) ++i;
            i = (i + 1 < n) ? (i + 2) : n;
            continue;
        }
        if (c == '{') { ++braceDepth; ++i; continue; }
        if (c == '}') { if (braceDepth > 0) --braceDepth; ++i; continue; }
        if (braceDepth != 0 || std::isspace(static_cast<unsigned char>(c)) || c == ';')
        {
            ++i;
            continue;
        }
        if (c == '#')
        {
            while (i < n && hlsl[i] != '\n') ++i;
            continue;
        }
        if (!isIdentStart(c))
        {
            ++i;
            continue;
        }

        // Collect a top-level statement up to ';' (skipping <annotations> and {initializers}).
        size_t stmtStart = i;
        bool sawFunctionParen = false;
        int angleDepth = 0;
        size_t scan = i;
        while (scan < n)
        {
            const char sc = hlsl[scan];
            if (sc == '<' && braceDepth == 0) { ++angleDepth; ++scan; continue; }
            if (sc == '>' && angleDepth > 0) { --angleDepth; ++scan; continue; }
            if (angleDepth > 0) { ++scan; continue; }
            if (sc == '{')
            {
                // Function body, struct body, or sampler_state/initializer block.
                size_t closeB = findMatchingBrace(hlsl, scan);
                if (closeB == std::string::npos) { scan = n; break; }
                // If '=' appeared before '{', this is a variable initializer — keep scanning to ';'.
                std::string prefix = hlsl.substr(stmtStart, scan - stmtStart);
                const size_t eqPos = prefix.find('=');
                const size_t parenPos = prefix.find('(');
                const bool isFunction = parenPos != std::string::npos &&
                                        (eqPos == std::string::npos || parenPos < eqPos);
                if (eqPos != std::string::npos && !isFunction)
                {
                    scan = closeB + 1;
                    continue;
                }
                // Otherwise it's a struct/function/cbuffer definition; skip completely.
                sawFunctionParen = true;
                scan = closeB + 1;
                if (scan < n && hlsl[scan] == ';') ++scan;
                break;
            }
            if (sc == ';')
            {
                ++scan;
                break;
            }
            ++scan;
        }

        if (!sawFunctionParen && scan > stmtStart)
        {
            std::string stmt = hlsl.substr(stmtStart, scan - stmtStart);
            if (!stmt.empty() && stmt.back() == ';') stmt.pop_back();
            // Strip <annotations>, = initializer, and : register(...)
            std::string clean;
            clean.reserve(stmt.size());
            int aDepth = 0;
            for (size_t k = 0; k < stmt.size(); ++k)
            {
                if (stmt[k] == '<') { ++aDepth; continue; }
                if (stmt[k] == '>' && aDepth > 0) { --aDepth; continue; }
                if (aDepth > 0) continue;
                if (stmt[k] == '=') break;
                clean.push_back(stmt[k]);
            }

            // Tokenize leading qualifiers + type + name
            size_t p = 0;
            auto nextTok = [&]() -> std::string {
                while (p < clean.size() && std::isspace(static_cast<unsigned char>(clean[p]))) ++p;
                size_t s = p;
                while (p < clean.size() && isIdentChar(clean[p])) ++p;
                return clean.substr(s, p - s);
            };

            std::string tok = nextTok();
            while (tok == "uniform" || tok == "shared" || tok == "static" ||
                   tok == "const" || tok == "extern" || tok == "volatile" ||
                   tok == "row_major" || tok == "column_major")
            {
                tok = nextTok();
            }

            ParamSlot slot;
            if (!tok.empty() &&
                classifyHlslType(tok, slot.paramClass, slot.paramType,
                                 slot.rows, slot.columns, slot.bytes, slot.isTexture))
            {
                std::string nameTok = nextTok();
                if (!nameTok.empty())
                {
                    slot.name = nameTok;
                    while (p < clean.size() && std::isspace(static_cast<unsigned char>(clean[p]))) ++p;
                    if (p < clean.size() && clean[p] == '[')
                    {
                        size_t closeBr = clean.find(']', p + 1);
                        if (closeBr != std::string::npos)
                        {
                            std::string countStr = trim(clean.substr(p + 1, closeBr - p - 1));
                            long elems = std::strtol(countStr.c_str(), 0, 0);
                            if (elems > 0)
                            {
                                slot.elements = static_cast<UINT>(elems);
                                slot.bytes *= slot.elements;
                            }
                            p = closeBr + 1;
                        }
                    }
                    // Look for `: Semantic` (ignoring `: register(...)` and `: packoffset(...)`)
                    while (p < clean.size())
                    {
                        size_t colon = clean.find(':', p);
                        if (colon == std::string::npos) break;
                        p = colon + 1;
                        std::string semTok = nextTok();
                        std::string lsem = toLowerAscii(semTok);
                        if (lsem == "register" || lsem == "packoffset")
                        {
                            size_t rp = clean.find(')', p);
                            p = (rp == std::string::npos) ? clean.size() : rp + 1;
                            continue;
                        }
                        if (!semTok.empty() && slot.semantic.empty())
                            slot.semantic = semTok;
                    }
                    if (slot.paramType == D3DXPT_STRING)
                    {
                        size_t eq = stmt.find('=');
                        if (eq != std::string::npos)
                        {
                            size_t qpos = eq + 1;
                            while (qpos < stmt.size())
                            {
                                size_t q1 = stmt.find('"', qpos);
                                if (q1 == std::string::npos) break;
                                size_t q2 = stmt.find('"', q1 + 1);
                                if (q2 == std::string::npos) break;
                                slot.stringElements.push_back(stmt.substr(q1 + 1, q2 - q1 - 1));
                                qpos = q2 + 1;
                            }
                            if (!slot.stringElements.empty())
                                slot.elements = static_cast<UINT>(slot.stringElements.size());
                        }
                    }
                    if (slot.paramType == D3DXPT_SAMPLER)
                    {
                        size_t ob = stmt.find('{');
                        size_t cb = (ob != std::string::npos) ? findMatchingBrace(stmt, ob) : std::string::npos;
                        if (ob != std::string::npos && cb != std::string::npos)
                        {
                            std::string sbody = stmt.substr(ob + 1, cb - ob - 1);
                            size_t spos = 0;
                            while (spos < sbody.size())
                            {
                                size_t ssemi = sbody.find(';', spos);
                                if (ssemi == std::string::npos) break;
                                std::string sline = trim(sbody.substr(spos, ssemi - spos));
                                spos = ssemi + 1;
                                size_t seq = sline.find('=');
                                if (seq == std::string::npos) continue;
                                std::string skey = toLowerAscii(trim(sline.substr(0, seq)));
                                std::string rhs = trim(sline.substr(seq + 1));
                                DWORD sv = 0;
                                if (skey == "texture")
                                {
                                    if (rhs.size() >= 2 &&
                                        ((rhs.front() == '<' && rhs.back() == '>') ||
                                         (rhs.front() == '(' && rhs.back() == ')')))
                                        rhs = trim(rhs.substr(1, rhs.size() - 2));
                                    if (!rhs.empty())
                                        slot.samplerTextureLower = toLowerAscii(rhs);
                                }
                                else if (skey == "addressu" && parseAddress(rhs, sv))
                                    slot.samplerStates.push_back({ D3DSAMP_ADDRESSU, sv });
                                else if (skey == "addressv" && parseAddress(rhs, sv))
                                    slot.samplerStates.push_back({ D3DSAMP_ADDRESSV, sv });
                                else if (skey == "addressw" && parseAddress(rhs, sv))
                                    slot.samplerStates.push_back({ D3DSAMP_ADDRESSW, sv });
                                else if (skey == "minfilter" && parseFilter(rhs, sv))
                                    slot.samplerStates.push_back({ D3DSAMP_MINFILTER, sv });
                                else if (skey == "magfilter" && parseFilter(rhs, sv))
                                    slot.samplerStates.push_back({ D3DSAMP_MAGFILTER, sv });
                                else if (skey == "mipfilter" && parseFilter(rhs, sv))
                                    slot.samplerStates.push_back({ D3DSAMP_MIPFILTER, sv });
                                else if (skey == "maxanisotropy")
                                {
                                    const DWORD aniso = static_cast<DWORD>(std::strtoul(rhs.c_str(), 0, 10));
                                    if (aniso > 0)
                                        slot.samplerStates.push_back({ D3DSAMP_MAXANISOTROPY, aniso });
                                }
                                else if (skey == "mipmaplodbias")
                                {
                                    const float bias = static_cast<float>(std::strtod(rhs.c_str(), 0));
                                    std::memcpy(&sv, &bias, sizeof(DWORD));
                                    slot.samplerStates.push_back({ D3DSAMP_MIPMAPLODBIAS, sv });
                                }
                                else if (skey == "bordercolor")
                                {
                                    bool ok = false;
                                    DWORD bc = parseBoolOrInt(rhs, ok);
                                    if (ok) slot.samplerStates.push_back({ D3DSAMP_BORDERCOLOR, bc });
                                }
                            }
                        }
                    }
                    outParams.push_back(std::move(slot));
                }
            }
        }
        i = scan;
    }
}

void parseAnnotationInts(const std::string& body, std::vector<ParsedAnnotation>& out)
{
    size_t pos = 0;
    while (pos < body.size())
    {
        size_t semi = body.find(';', pos);
        if (semi == std::string::npos) break;
        std::string stmt = trim(body.substr(pos, semi - pos));
        pos = semi + 1;
        size_t eq = stmt.find('=');
        if (eq == std::string::npos) continue;
        std::string lhs = trim(stmt.substr(0, eq));
        std::string rhs = trim(stmt.substr(eq + 1));

        // Check for `int Declaration[]`
        size_t br = lhs.find('[');
        if (br != std::string::npos)
            lhs = trim(lhs.substr(0, br));
        size_t sp = lhs.rfind(' ');
        if (sp == std::string::npos) continue;
        std::string annName = trim(lhs.substr(sp + 1));

        size_t lb = rhs.find('{');
        size_t rb = rhs.rfind('}');
        if (lb == std::string::npos || rb == std::string::npos || rb <= lb) continue;

        ParsedAnnotation ann;
        ann.name = annName;
        std::string list = rhs.substr(lb + 1, rb - lb - 1);
        size_t lp = 0;
        while (lp < list.size())
        {
            size_t comma = list.find(',', lp);
            std::string tok = trim(list.substr(lp, comma == std::string::npos ? std::string::npos : comma - lp));
            if (!tok.empty())
            {
                char* end = 0;
                long v = std::strtol(tok.c_str(), &end, 0);
                if (end != tok.c_str())
                    ann.intValues.push_back(static_cast<int>(v));
            }
            if (comma == std::string::npos) break;
            lp = comma + 1;
        }
        if (!ann.intValues.empty())
        {
            if (toLowerAscii(ann.name) == "declaration")
            {
                while ((ann.intValues.size() % 4) != 0)
                    ann.intValues.push_back(0);
                if (ann.intValues.size() < 4 || ann.intValues[ann.intValues.size() - 4] != 255)
                {
                    ann.intValues.push_back(255);
                    ann.intValues.push_back(0);
                    ann.intValues.push_back(0);
                    ann.intValues.push_back(0);
                }
            }
            out.push_back(ann);
        }
    }
}

bool parseCmpFunc(const std::string& raw, DWORD& out)
{
    const std::string v = toLowerAscii(raw);
    if (v == "never")        { out = D3DCMP_NEVER; return true; }
    if (v == "less")         { out = D3DCMP_LESS; return true; }
    if (v == "equal")        { out = D3DCMP_EQUAL; return true; }
    if (v == "lessequal")    { out = D3DCMP_LESSEQUAL; return true; }
    if (v == "greater")      { out = D3DCMP_GREATER; return true; }
    if (v == "notequal")     { out = D3DCMP_NOTEQUAL; return true; }
    if (v == "greaterequal") { out = D3DCMP_GREATEREQUAL; return true; }
    if (v == "always")       { out = D3DCMP_ALWAYS; return true; }
    bool ok = false;
    DWORD n = parseBoolOrInt(raw, ok);
    if (ok && n >= 1 && n <= 8) { out = n; return true; }
    return false;
}

bool parseColorWriteEnable(const std::string& raw, DWORD& out)
{
    bool ok = false;
    DWORD n = parseBoolOrInt(raw, ok);
    if (ok) { out = n; return true; }
    DWORD mask = 0;
    bool matched = false;
    size_t pos = 0;
    while (pos <= raw.size())
    {
        size_t bar = raw.find('|', pos);
        std::string tok = toLowerAscii(trim(raw.substr(pos, bar == std::string::npos ? raw.size() - pos : bar - pos)));
        if (tok == "red")        { mask |= D3DCOLORWRITEENABLE_RED; matched = true; }
        else if (tok == "green") { mask |= D3DCOLORWRITEENABLE_GREEN; matched = true; }
        else if (tok == "blue")  { mask |= D3DCOLORWRITEENABLE_BLUE; matched = true; }
        else if (tok == "alpha") { mask |= D3DCOLORWRITEENABLE_ALPHA; matched = true; }
        else if (tok == "0")     { matched = true; }
        else if (!tok.empty())   return false;
        if (bar == std::string::npos) break;
        pos = bar + 1;
    }
    if (!matched) return false;
    out = mask;
    return true;
}

bool parseStencilOp(const std::string& raw, DWORD& out)
{
    const std::string v = toLowerAscii(raw);
    if (v == "keep")    { out = D3DSTENCILOP_KEEP; return true; }
    if (v == "zero")    { out = D3DSTENCILOP_ZERO; return true; }
    if (v == "replace") { out = D3DSTENCILOP_REPLACE; return true; }
    if (v == "incrsat") { out = D3DSTENCILOP_INCRSAT; return true; }
    if (v == "decrsat") { out = D3DSTENCILOP_DECRSAT; return true; }
    if (v == "invert")  { out = D3DSTENCILOP_INVERT; return true; }
    if (v == "incr")    { out = D3DSTENCILOP_INCR; return true; }
    if (v == "decr")    { out = D3DSTENCILOP_DECR; return true; }
    bool ok = false; DWORD n = parseBoolOrInt(raw, ok);
    if (ok && n >= 1 && n <= 8) { out = n; return true; }
    return false;
}

bool parseBlendOp(const std::string& raw, DWORD& out)
{
    const std::string v = toLowerAscii(raw);
    if (v == "add")         { out = D3DBLENDOP_ADD; return true; }
    if (v == "subtract")    { out = D3DBLENDOP_SUBTRACT; return true; }
    if (v == "revsubtract") { out = D3DBLENDOP_REVSUBTRACT; return true; }
    if (v == "min")         { out = D3DBLENDOP_MIN; return true; }
    if (v == "max")         { out = D3DBLENDOP_MAX; return true; }
    bool ok = false; DWORD n = parseBoolOrInt(raw, ok);
    if (ok && n >= 1 && n <= 5) { out = n; return true; }
    return false;
}

bool parseFogMode(const std::string& raw, DWORD& out)
{
    const std::string v = toLowerAscii(raw);
    if (v == "none")   { out = D3DFOG_NONE; return true; }
    if (v == "exp")    { out = D3DFOG_EXP; return true; }
    if (v == "exp2")   { out = D3DFOG_EXP2; return true; }
    if (v == "linear") { out = D3DFOG_LINEAR; return true; }
    bool ok = false; DWORD n = parseBoolOrInt(raw, ok);
    if (ok && n <= 3) { out = n; return true; }
    return false;
}

void parsePassBody(const std::string& body, ParsedPass& pass)
{
    size_t pos = 0;
    while (pos < body.size())
    {
        size_t semi = body.find(';', pos);
        if (semi == std::string::npos) break;
        std::string stmt = trim(body.substr(pos, semi - pos));
        pos = semi + 1;
        if (stmt.empty()) continue;

        size_t eq = stmt.find('=');
        if (eq == std::string::npos) continue;
        std::string lhs = trim(stmt.substr(0, eq));
        std::string rhs = trim(stmt.substr(eq + 1));
        std::string llhs = toLowerAscii(lhs);

        auto tryParamState = [&](D3DRENDERSTATETYPE st) -> bool {
            if (rhs.size() >= 3 &&
                ((rhs.front() == '(' && rhs.back() == ')') ||
                 (rhs.front() == '<' && rhs.back() == '>')))
            {
                std::string p = toLowerAscii(trim(rhs.substr(1, rhs.size() - 2)));
                if (!p.empty())
                {
                    pass.paramRenderStates.push_back({ st, p });
                    return true;
                }
            }
            return false;
        };
        if (llhs == "vertexshader")
        {
            parseCompileExpr(rhs, pass.vsProfile, pass.vsEntry, pass.vsArgs);
        }
        else if (llhs == "pixelshader")
        {
            if (rhs.find("asm") != std::string::npos && rhs.find("texld") != std::string::npos && rhs.find("mov_sat") != std::string::npos)
            {
                pass.psProfile = "ps_2_0";
                pass.psEntry = "_bf2_asm_zfill_ps";
                pass.psArgs.clear();
            }
            else if (rhs.find("asm") != std::string::npos && pass.vsEntry == "Hi_VS_FullDetailMounten")
            {
                pass.psProfile = "ps_2_0";
                pass.psEntry = "Hi_PS_FullDetailMounten";
                pass.psArgs.clear();
            }
            else if (rhs.find("asm") != std::string::npos && rhs.find("mul_x4") != std::string::npos &&
                     pass.vsEntry == "basicVertexShader")
            {
                pass.psProfile = "ps_2_0";
                pass.psEntry = "basicPixelShader";
                pass.psArgs.clear();
            }
            else
            {
                parseCompileExpr(rhs, pass.psProfile, pass.psEntry, pass.psArgs);
            }
        }
        else if (llhs == "alphablendenable")
        {
            if (!tryParamState(D3DRS_ALPHABLENDENABLE))
            {
                bool ok = false; DWORD v = parseBoolOrInt(rhs, ok);
                if (ok) pass.renderStates.push_back({ D3DRS_ALPHABLENDENABLE, v });
            }
        }
        else if (llhs == "alphatestenable")
        {
            if (!tryParamState(D3DRS_ALPHATESTENABLE))
            {
                bool ok = false; DWORD v = parseBoolOrInt(rhs, ok);
                if (ok) pass.renderStates.push_back({ D3DRS_ALPHATESTENABLE, v });
            }
        }
        else if (llhs == "alphafunc")
        {
            if (!tryParamState(D3DRS_ALPHAFUNC))
            {
                DWORD v = 0;
                if (parseCmpFunc(rhs, v)) pass.renderStates.push_back({ D3DRS_ALPHAFUNC, v });
            }
        }
        else if (llhs == "alpharef")
        {
            if (!tryParamState(D3DRS_ALPHAREF))
            {
                bool ok = false; DWORD v = parseBoolOrInt(rhs, ok);
                if (ok) pass.renderStates.push_back({ D3DRS_ALPHAREF, v });
            }
        }
        else if (llhs == "zenable")
        {
            if (!tryParamState(D3DRS_ZENABLE))
            {
                bool ok = false; DWORD v = parseBoolOrInt(rhs, ok);
                if (ok) pass.renderStates.push_back({ D3DRS_ZENABLE, v });
            }
        }
        else if (llhs == "zfunc")
        {
            if (!tryParamState(D3DRS_ZFUNC))
            {
                DWORD v = 0;
                if (parseCmpFunc(rhs, v)) pass.renderStates.push_back({ D3DRS_ZFUNC, v });
            }
        }
        else if (llhs == "zwriteenable")
        {
            if (!tryParamState(D3DRS_ZWRITEENABLE))
            {
                bool ok = false; DWORD v = parseBoolOrInt(rhs, ok);
                if (ok) pass.renderStates.push_back({ D3DRS_ZWRITEENABLE, v });
            }
        }
        else if (llhs == "srcblend")
        {
            if (!tryParamState(D3DRS_SRCBLEND))
            {
                DWORD v = 0;
                if (parseBlend(rhs, v)) pass.renderStates.push_back({ D3DRS_SRCBLEND, v });
            }
        }
        else if (llhs == "destblend")
        {
            if (!tryParamState(D3DRS_DESTBLEND))
            {
                DWORD v = 0;
                if (parseBlend(rhs, v)) pass.renderStates.push_back({ D3DRS_DESTBLEND, v });
            }
        }
        else if (llhs == "cullmode")
        {
            if (!tryParamState(D3DRS_CULLMODE))
            {
                DWORD v = 0;
                if (parseCull(rhs, v)) pass.renderStates.push_back({ D3DRS_CULLMODE, v });
            }
        }
        else if (llhs == "colorwriteenable")
        {
            if (!tryParamState(D3DRS_COLORWRITEENABLE))
            {
                DWORD v = 0;
                if (parseColorWriteEnable(rhs, v)) pass.renderStates.push_back({ D3DRS_COLORWRITEENABLE, v });
            }
        }
        else if (llhs == "colorwriteenable1")
        {
            DWORD v = 0;
            if (parseColorWriteEnable(rhs, v)) pass.renderStates.push_back({ D3DRS_COLORWRITEENABLE1, v });
        }
        else if (llhs == "colorwriteenable2")
        {
            DWORD v = 0;
            if (parseColorWriteEnable(rhs, v)) pass.renderStates.push_back({ D3DRS_COLORWRITEENABLE2, v });
        }
        else if (llhs == "colorwriteenable3")
        {
            DWORD v = 0;
            if (parseColorWriteEnable(rhs, v)) pass.renderStates.push_back({ D3DRS_COLORWRITEENABLE3, v });
        }
        else if (llhs == "blendop")
        {
            DWORD v = 0;
            if (parseBlendOp(rhs, v)) pass.renderStates.push_back({ D3DRS_BLENDOP, v });
        }
        else if (llhs == "scissortestenable")
        {
            if (!tryParamState(D3DRS_SCISSORTESTENABLE))
            {
                bool ok = false; DWORD v = parseBoolOrInt(rhs, ok);
                if (ok) pass.renderStates.push_back({ D3DRS_SCISSORTESTENABLE, v });
            }
        }
        else if (llhs == "fogenable")
        {
            if (!tryParamState(D3DRS_FOGENABLE))
            {
                bool ok = false; DWORD v = parseBoolOrInt(rhs, ok);
                if (ok) pass.renderStates.push_back({ D3DRS_FOGENABLE, v });
            }
        }
        else if (llhs == "fogtablemode")
        {
            DWORD v = 0;
            if (parseFogMode(rhs, v)) pass.renderStates.push_back({ D3DRS_FOGTABLEMODE, v });
        }
        else if (llhs == "fogvertexmode")
        {
            DWORD v = 0;
            if (parseFogMode(rhs, v)) pass.renderStates.push_back({ D3DRS_FOGVERTEXMODE, v });
        }
        else if (llhs == "fogcolor")
        {
            bool ok = false; DWORD v = parseBoolOrInt(rhs, ok);
            if (ok) pass.renderStates.push_back({ D3DRS_FOGCOLOR, v });
        }
        else if (llhs == "stencilenable")
        {
            if (!tryParamState(D3DRS_STENCILENABLE))
            {
                bool ok = false; DWORD v = parseBoolOrInt(rhs, ok);
                if (ok) pass.renderStates.push_back({ D3DRS_STENCILENABLE, v });
            }
        }
        else if (llhs == "stencilfail")
        {
            DWORD v = 0;
            if (parseStencilOp(rhs, v)) pass.renderStates.push_back({ D3DRS_STENCILFAIL, v });
        }
        else if (llhs == "stencilzfail")
        {
            DWORD v = 0;
            if (parseStencilOp(rhs, v)) pass.renderStates.push_back({ D3DRS_STENCILZFAIL, v });
        }
        else if (llhs == "stencilpass")
        {
            DWORD v = 0;
            if (parseStencilOp(rhs, v)) pass.renderStates.push_back({ D3DRS_STENCILPASS, v });
        }
        else if (llhs == "stencilfunc")
        {
            DWORD v = 0;
            if (parseCmpFunc(rhs, v)) pass.renderStates.push_back({ D3DRS_STENCILFUNC, v });
        }
        else if (llhs == "stencilref")
        {
            bool ok = false; DWORD v = parseBoolOrInt(rhs, ok);
            if (ok) pass.renderStates.push_back({ D3DRS_STENCILREF, v });
        }
        else if (llhs == "stencilmask")
        {
            bool ok = false; DWORD v = parseBoolOrInt(rhs, ok);
            if (ok) pass.renderStates.push_back({ D3DRS_STENCILMASK, v });
        }
        else if (llhs == "stencilwritemask")
        {
            bool ok = false; DWORD v = parseBoolOrInt(rhs, ok);
            if (ok) pass.renderStates.push_back({ D3DRS_STENCILWRITEMASK, v });
        }
        else if (llhs == "depthbias")
        {
            const float f = static_cast<float>(std::strtod(rhs.c_str(), 0));
            DWORD v = 0; std::memcpy(&v, &f, sizeof(DWORD));
            pass.renderStates.push_back({ D3DRS_DEPTHBIAS, v });
        }
        else if (llhs == "slopescaledepthbias")
        {
            const float f = static_cast<float>(std::strtod(rhs.c_str(), 0));
            DWORD v = 0; std::memcpy(&v, &f, sizeof(DWORD));
            pass.renderStates.push_back({ D3DRS_SLOPESCALEDEPTHBIAS, v });
        }
        else if (llhs == "fillmode")
        {
            std::string lv = toLowerAscii(rhs);
            DWORD v = 0;
            if (lv == "point") v = 1;
            else if (lv == "wireframe") v = 2;
            else if (lv == "solid") v = 3;
            if (v) pass.renderStates.push_back({ D3DRS_FILLMODE, v });
        }
        else if (llhs.compare(0, 8, "texture[") == 0)
        {
            DWORD stage = static_cast<DWORD>(std::strtoul(llhs.c_str() + 8, 0, 10));
            std::string p = rhs;
            if (p.size() >= 2 && p.front() == '(' && p.back() == ')')
                p = trim(p.substr(1, p.size() - 2));
            if (!p.empty() && toLowerAscii(p) != "null")
                pass.textures.push_back({ stage, p });
        }
        else if (llhs.compare(0, 9, "addressu[") == 0)
        {
            DWORD stage = static_cast<DWORD>(std::strtoul(llhs.c_str() + 9, 0, 10));
            DWORD v = 0;
            if (parseAddress(rhs, v)) pass.samplerStates.push_back({ stage, D3DSAMP_ADDRESSU, v });
        }
        else if (llhs.compare(0, 9, "addressv[") == 0)
        {
            DWORD stage = static_cast<DWORD>(std::strtoul(llhs.c_str() + 9, 0, 10));
            DWORD v = 0;
            if (parseAddress(rhs, v)) pass.samplerStates.push_back({ stage, D3DSAMP_ADDRESSV, v });
        }
        else if (llhs.compare(0, 10, "minfilter[") == 0)
        {
            DWORD stage = static_cast<DWORD>(std::strtoul(llhs.c_str() + 10, 0, 10));
            DWORD v = 0;
            if (parseFilter(rhs, v)) pass.samplerStates.push_back({ stage, D3DSAMP_MINFILTER, v });
        }
        else if (llhs.compare(0, 10, "magfilter[") == 0)
        {
            DWORD stage = static_cast<DWORD>(std::strtoul(llhs.c_str() + 10, 0, 10));
            DWORD v = 0;
            if (parseFilter(rhs, v)) pass.samplerStates.push_back({ stage, D3DSAMP_MAGFILTER, v });
        }
        else if (llhs.compare(0, 14, "maxanisotropy[") == 0)
        {
            DWORD stage = static_cast<DWORD>(std::strtoul(llhs.c_str() + 14, 0, 10));
            DWORD v = static_cast<DWORD>(std::strtoul(rhs.c_str(), 0, 10));
            if (v > 0) pass.samplerStates.push_back({ stage, D3DSAMP_MAXANISOTROPY, v });
        }
        else if (llhs.compare(0, 14, "mipmaplodbias[") == 0)
        {
            DWORD stage = static_cast<DWORD>(std::strtoul(llhs.c_str() + 14, 0, 10));
            const float f = static_cast<float>(std::strtod(rhs.c_str(), 0));
            DWORD v = 0; std::memcpy(&v, &f, sizeof(DWORD));
            pass.samplerStates.push_back({ stage, D3DSAMP_MIPMAPLODBIAS, v });
        }
        else if (llhs.compare(0, 10, "mipfilter[") == 0)
        {
            DWORD stage = static_cast<DWORD>(std::strtoul(llhs.c_str() + 10, 0, 10));
            DWORD v = 0;
            if (parseFilter(rhs, v)) pass.samplerStates.push_back({ stage, D3DSAMP_MIPFILTER, v });
        }
    }
}

void parseTechniques(const std::string& src, std::string& outHlsl, std::vector<ParsedTechnique>& outTechs)
{
    outHlsl.clear();
    outHlsl.reserve(src.size());
    size_t i = 0;
    const size_t n = src.size();
    while (i < n)
    {
        const bool prevOk = (i == 0) || !isIdentChar(src[i - 1]);
        if (prevOk && src.compare(i, 9, "technique") == 0 &&
            (i + 9 < n && !isIdentChar(src[i + 9])))
        {
            size_t p = i + 9;
            while (p < n && std::isspace(static_cast<unsigned char>(src[p]))) ++p;
            size_t nameStart = p;
            while (p < n && isIdentChar(src[p])) ++p;
            std::string techName = src.substr(nameStart, p - nameStart);

            while (p < n && std::isspace(static_cast<unsigned char>(src[p]))) ++p;
            ParsedTechnique tech;
            tech.name = techName;

            if (p < n && src[p] == '<')
            {
                size_t closeA = findMatchingAngle(src, p);
                if (closeA != std::string::npos)
                {
                    parseAnnotationInts(src.substr(p + 1, closeA - p - 1), tech.annotations);
                    p = closeA + 1;
                }
            }
            while (p < n && std::isspace(static_cast<unsigned char>(src[p]))) ++p;
            if (p < n && src[p] == '{')
            {
                size_t closeB = findMatchingBrace(src, p);
                if (closeB != std::string::npos)
                {
                    std::string body = src.substr(p + 1, closeB - p - 1);
                    size_t bp = 0;
                    while (bp < body.size())
                    {
                        const bool pPrevOk = (bp == 0) || !isIdentChar(body[bp - 1]);
                        if (pPrevOk && body.compare(bp, 4, "pass") == 0 &&
                            (bp + 4 < body.size() && !isIdentChar(body[bp + 4])))
                        {
                            size_t q = bp + 4;
                            while (q < body.size() && std::isspace(static_cast<unsigned char>(body[q]))) ++q;
                            size_t pnStart = q;
                            while (q < body.size() && isIdentChar(body[q])) ++q;
                            std::string passName = body.substr(pnStart, q - pnStart);
                            while (q < body.size() && std::isspace(static_cast<unsigned char>(body[q]))) ++q;
                            if (q < body.size() && body[q] == '{')
                            {
                                size_t pClose = findMatchingBrace(body, q);
                                if (pClose != std::string::npos)
                                {
                                    ParsedPass pp;
                                    pp.name = passName;
                                    parsePassBody(body.substr(q + 1, pClose - q - 1), pp);
                                    tech.passes.push_back(pp);
                                    bp = pClose + 1;
                                    continue;
                                }
                            }
                        }
                        ++bp;
                    }
                    outTechs.push_back(tech);
                    i = closeB + 1;
                    continue;
                }
            }
        }
        outHlsl.push_back(src[i++]);
    }
}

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
    char* copy = static_cast<char*>(std::malloc(static_cast<size_t>(bytes) + 2));
    if (!copy)
    {
        inc->Close(data);
        return VKD3D_ERROR;
    }
    std::memcpy(copy, data, bytes);
    copy[bytes] = '\0';
    copy[bytes + 1] = '\0';
    inc->Close(data);
    out->code = copy;
    out->size = bytes;
    return VKD3D_OK;
}

void vkd3dCloseInclude(const struct vkd3d_shader_code* code, void* /*context*/)
{
    if (!code || !code->code)
        return;
    std::free(const_cast<void*>(code->code));
}

std::vector<std::string> splitTopLevelComma(const std::string& s)
{
    std::vector<std::string> out;
    int depth = 0;
    size_t start = 0;
    for (size_t i = 0; i < s.size(); ++i)
    {
        if (s[i] == '(' || s[i] == '<' || s[i] == '[') ++depth;
        else if (s[i] == ')' || s[i] == '>' || s[i] == ']') { if (depth > 0) --depth; }
        else if (s[i] == ',' && depth == 0)
        {
            std::string item = trim(s.substr(start, i - start));
            if (!item.empty()) out.push_back(item);
            start = i + 1;
        }
    }
    std::string tail = trim(s.substr(start));
    if (!tail.empty()) out.push_back(tail);
    return out;
}

// Extract the parameter identifier name from a declaration like "in APP2VS indata : SEM" -> "indata".
std::string extractParamName(const std::string& paramDecl)
{
    std::string clean = paramDecl;
    size_t colon = clean.find(':');
    if (colon != std::string::npos)
        clean = clean.substr(0, colon);
    clean = trim(clean);
    size_t eq = clean.find('=');
    if (eq != std::string::npos)
        clean = trim(clean.substr(0, eq));
    size_t end = clean.size();
    while (end > 0 && isIdentChar(clean[end - 1])) --end;
    return clean.substr(end);
}

// Specialize `compile profile entry(args)` by emitting a zero-uniform-arg wrapper function
// so vkd3d-shader sees compile-time constants (e.g. NumBones) for loop unrolling.
std::string specializeHlslEntry(const std::string& hlsl, const std::string& entry,
                                const std::string& args, int uniqueId, std::string& outEntry)
{
    outEntry = entry;
    if (args.empty())
        return hlsl;

    std::vector<std::string> argList = splitTopLevelComma(args);
    if (argList.empty())
        return hlsl;

    size_t pos = 0;
    while ((pos = hlsl.find(entry, pos)) != std::string::npos)
    {
        const bool prevOk = (pos > 0) && !isIdentChar(hlsl[pos - 1]);
        const bool nextOk = (pos + entry.size() < hlsl.size()) && !isIdentChar(hlsl[pos + entry.size()]);
        if (!prevOk || !nextOk) { pos += entry.size(); continue; }

        size_t p = pos + entry.size();
        while (p < hlsl.size() && std::isspace(static_cast<unsigned char>(hlsl[p]))) ++p;
        if (p >= hlsl.size() || hlsl[p] != '(') { pos += entry.size(); continue; }

        size_t openP = p++;
        int depth = 1;
        while (p < hlsl.size() && depth > 0)
        {
            if (hlsl[p] == '(') ++depth;
            else if (hlsl[p] == ')') --depth;
            ++p;
        }
        if (depth != 0) { pos += entry.size(); continue; }
        size_t closeP = p - 1;

        size_t scan = p;
        while (scan < hlsl.size() && hlsl[scan] != '{' && hlsl[scan] != ';') ++scan;
        if (scan >= hlsl.size() || hlsl[scan] != '{') { pos += entry.size(); continue; }

        // Found definition! Extract return type right before `entry`.
        size_t rEnd = pos;
        while (rEnd > 0 && std::isspace(static_cast<unsigned char>(hlsl[rEnd - 1]))) --rEnd;
        size_t rStart = rEnd;
        while (rStart > 0 && (isIdentChar(hlsl[rStart - 1]) || hlsl[rStart - 1] == ':')) --rStart;
        std::string retType = trim(hlsl.substr(rStart, rEnd - rStart));
        if (retType.empty()) { pos += entry.size(); continue; }

        std::string paramStr = trim(hlsl.substr(openP + 1, closeP - openP - 1));
        std::vector<std::string> params = splitTopLevelComma(paramStr);
        if (params.size() < argList.size()) { pos += entry.size(); continue; }

        const size_t keepCount = params.size() - argList.size();
        std::string wrapSig;
        std::string callArgs;
        for (size_t i = 0; i < keepCount; ++i)
        {
            if (!wrapSig.empty()) wrapSig += ", ";
            wrapSig += params[i];
            if (!callArgs.empty()) callArgs += ", ";
            callArgs += extractParamName(params[i]);
        }
        for (size_t i = 0; i < argList.size(); ++i)
        {
            if (!callArgs.empty()) callArgs += ", ";
            callArgs += argList[i];
        }

        std::string sem = trim(hlsl.substr(closeP + 1, scan - (closeP + 1)));
        char buf[64];
        std::snprintf(buf, sizeof(buf), "__bf2_wrap_%d", uniqueId);
        outEntry = buf;

        std::string wrapper = "\n" + retType + " " + outEntry + "(" + wrapSig + ")";
        if (!sem.empty()) wrapper += " " + sem;
        wrapper += " { ";
        if (retType != "void") wrapper += "return ";
        wrapper += entry + "(" + callArgs + "); }\n";
        return hlsl + wrapper;
    }
    return hlsl;
}

static uint64_t fnv1a64Update(uint64_t h, const void* data, size_t n)
{
    const unsigned char* p = static_cast<const unsigned char*>(data);
    for (size_t i = 0; i < n; ++i)
    {
        h ^= static_cast<uint64_t>(p[i]);
        h *= 1099511628211ULL;
    }
    return h;
}

static std::string d3dbcCacheDir()
{
    static std::string s_dir;
    static bool s_inited = false;
    if (s_inited)
        return s_dir;
    s_inited = true;
    if (std::getenv("BF2_NO_SHADER_CACHE"))
        return s_dir;
    std::string base;
    if (const char* xdg = std::getenv("XDG_CACHE_HOME"))
        base = xdg;
    else if (const char* home = std::getenv("HOME"))
        base = std::string(home) + "/.cache";
    else
        base = "/tmp";
    ::mkdir(base.c_str(), 0755);
    std::string dir = base + "/openbf2_d3dbc";
    ::mkdir(dir.c_str(), 0755);
    s_dir = dir;
    return s_dir;
}

static std::string d3dbcCachePath(const std::string& hlsl, const std::string& profile,
                                  const std::string& entry)
{
    const std::string dir = d3dbcCacheDir();
    if (dir.empty())
        return std::string();
    uint64_t h = 14695981039346656037ULL;
    const char zero = '\0';
    h = fnv1a64Update(h, profile.data(), profile.size());
    h = fnv1a64Update(h, &zero, 1);
    h = fnv1a64Update(h, entry.data(), entry.size());
    h = fnv1a64Update(h, &zero, 1);
    h = fnv1a64Update(h, hlsl.data(), hlsl.size());
    char name[128];
    std::snprintf(name, sizeof(name), "%s/%016llx_%zu.d3dbc",
                  dir.c_str(), static_cast<unsigned long long>(h), hlsl.size());
    return std::string(name);
}

bool compileStageToD3dbc(const std::string& hlsl, const std::string& profile,
                         const std::string& entry, std::vector<unsigned char>& outBytes)
{
    const std::string cachePath = d3dbcCachePath(hlsl, profile, entry);
    if (!cachePath.empty())
    {
        if (FILE* cf = std::fopen(cachePath.c_str(), "rb"))
        {
            std::fseek(cf, 0, SEEK_END);
            const long sz = std::ftell(cf);
            std::fseek(cf, 0, SEEK_SET);
            if (sz > 0)
            {
                outBytes.resize(static_cast<size_t>(sz));
                const size_t got = std::fread(outBytes.data(), 1, static_cast<size_t>(sz), cf);
                std::fclose(cf);
                if (got == static_cast<size_t>(sz))
                    return true;
                outBytes.clear();
            }
            else
            {
                std::fclose(cf);
            }
        }
    }

    vkd3d_shader_hlsl_source_info hlslInfo;
    std::memset(&hlslInfo, 0, sizeof(hlslInfo));
    hlslInfo.type = VKD3D_SHADER_STRUCTURE_TYPE_HLSL_SOURCE_INFO;
    hlslInfo.entry_point = entry.c_str();
    hlslInfo.profile = profile.c_str();

    vkd3d_shader_compile_option opts[2];
    opts[0].name = VKD3D_SHADER_COMPILE_OPTION_API_VERSION;
    opts[0].value = VKD3D_SHADER_API_VERSION_1_14;
    opts[1].name = VKD3D_SHADER_COMPILE_OPTION_BACKWARD_COMPATIBILITY;
    opts[1].value = VKD3D_SHADER_COMPILE_OPTION_BACKCOMPAT_ALLOW_HALF_GLOBALS;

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

    vkd3d_shader_code outCode;
    std::memset(&outCode, 0, sizeof(outCode));
    char* messages = 0;
    if (std::getenv("BF2_SHADER_TRACE"))
    {
        std::fprintf(stderr, "  [d3dbc start %s %s len=%zu]\n",
                     profile.c_str(), entry.c_str(), hlsl.size());
        std::fflush(stderr);
        if (FILE* f = std::fopen("/tmp/last_shader.hlsl", "wb"))
        {
            std::fwrite(hlsl.data(), 1, hlsl.size(), f);
            std::fclose(f);
        }
    }
    int ret = vkd3d_shader_compile(&info, &outCode, &messages);
    if (ret != VKD3D_OK && profile == "vs_2_0" && messages &&
        std::strstr(messages, "E9015") != 0)
    {
        // vkd3d-shader's HLSL register allocator can spill past vs_2_0's 12 temp regs
        // (r0..r11) on complex RaShaderSTM permutations; retry with vs_3_0 (32 temp regs).
        vkd3d_shader_free_messages(messages);
        messages = 0;
        hlslInfo.profile = "vs_3_0";
        ret = vkd3d_shader_compile(&info, &outCode, &messages);
    }
    if (ret != VKD3D_OK && messages && messages[0])
    {
        static int s_errLogged = 0;
        if (s_errLogged < 8)
        {
            ++s_errLogged;
            std::fprintf(stderr, "  [d3dbc fail %s %s ret=%d] %.280s\n",
                         profile.c_str(), entry.c_str(), ret, messages);
            std::fflush(stderr);
        }
    }
    if (messages)
        vkd3d_shader_free_messages(messages);

    if (ret == VKD3D_OK && outCode.code && outCode.size > 0)
    {
        const unsigned char* b = static_cast<const unsigned char*>(outCode.code);
        outBytes.assign(b, b + outCode.size);
        vkd3d_shader_free_shader_code(&outCode);
        if (!cachePath.empty())
        {
            const std::string tmpPath = cachePath + "." + std::to_string(static_cast<long>(::getpid())) + ".tmp";
            if (FILE* cf = std::fopen(tmpPath.c_str(), "wb"))
            {
                const size_t wrote = std::fwrite(outBytes.data(), 1, outBytes.size(), cf);
                std::fclose(cf);
                if (wrote == outBytes.size())
                    std::rename(tmpPath.c_str(), cachePath.c_str());
                else
                    std::remove(tmpPath.c_str());
            }
        }
        return true;
    }
    return false;
}

class NativeD3DXEffect final : public ID3DXEffect
{
public:
    NativeD3DXEffect(IDirect3DDevice9* device, std::vector<ParsedTechnique> techs,
                     std::vector<ParamSlot> params)
        : m_device(device), m_techs(std::move(techs))
    {
        if (m_device) m_device->AddRef();
        for (auto& slot : params)
        {
            std::string key = toLowerAscii(slot.name);
            if (m_params.find(key) == m_params.end())
            {
                auto it = m_params.emplace(key, std::move(slot)).first;
                m_paramNames.push_back(it->first);
            }
        }
        for (size_t i = 0; i < m_techs.size(); ++i)
        {
            if (m_techs[i].valid && !m_currentTech)
                m_currentTech = makeTechHandle(i);
        }
    }

    ~NativeD3DXEffect()
    {
        for (auto& t : m_techs)
        {
            for (auto& p : t.passes)
            {
                if (p.vs) { p.vs->Release(); p.vs = 0; }
                if (p.ps) { p.ps->Release(); p.ps = 0; }
            }
        }
        for (auto& kv : m_params)
        {
            if (kv.second.texture) { kv.second.texture->Release(); kv.second.texture = 0; }
        }
        if (m_stateManager) { m_stateManager->Release(); m_stateManager = 0; }
        if (m_device) { m_device->Release(); m_device = 0; }
    }

    // IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void** out) override
    {
        if (!out) return E_POINTER;
        AddRef();
        *out = static_cast<ID3DXEffect*>(this);
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(++m_refCount); }
    ULONG STDMETHODCALLTYPE Release() override
    {
        ULONG r = static_cast<ULONG>(--m_refCount);
        if (r == 0) delete this;
        return r;
    }

    // ID3DXBaseEffect
    HRESULT STDMETHODCALLTYPE GetDesc(D3DXEFFECT_DESC* desc) override
    {
        if (!desc) return E_INVALIDARG;
        std::memset(desc, 0, sizeof(*desc));
        desc->Parameters = static_cast<UINT>(m_params.size());
        desc->Techniques = static_cast<UINT>(m_techs.size());
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetParameterDesc(D3DXHANDLE h, D3DXPARAMETER_DESC* desc) override
    {
        if (!desc) return E_INVALIDARG;
        std::memset(desc, 0, sizeof(*desc));
        if (const ParsedAnnotation* a = findAnnotation(h))
        {
            desc->Name = a->name.c_str();
            desc->Class = D3DXPC_SCALAR;
            desc->Type = D3DXPT_INT;
            desc->Rows = 1;
            desc->Columns = 1;
            desc->Elements = static_cast<UINT>(a->intValues.size());
            desc->Bytes = static_cast<UINT>(a->intValues.size() * sizeof(int));
            return S_OK;
        }
        if (ParamSlot* p = findParam(h))
        {
            desc->Name = p->name.c_str();
            desc->Semantic = p->semantic.empty() ? 0 : p->semantic.c_str();
            desc->Class = p->paramClass;
            desc->Type = p->paramType;
            desc->Rows = p->rows;
            desc->Columns = p->columns;
            desc->Elements = p->elements;
            desc->Bytes = p->bytes;
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetTechniqueDesc(D3DXHANDLE h, D3DXTECHNIQUE_DESC* desc) override
    {
        if (!desc) return E_INVALIDARG;
        const ParsedTechnique* t = resolveTech(h);
        if (!t) return E_INVALIDARG;
        std::memset(desc, 0, sizeof(*desc));
        desc->Name = t->name.c_str();
        desc->Passes = static_cast<UINT>(t->passes.size());
        desc->Annotations = static_cast<UINT>(t->annotations.size());
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPassDesc(D3DXHANDLE, D3DXPASS_DESC* desc) override
    {
        if (!desc) return E_INVALIDARG;
        std::memset(desc, 0, sizeof(*desc));
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetFunctionDesc(D3DXHANDLE, D3DXFUNCTION_DESC* desc) override
    {
        if (!desc) return E_INVALIDARG;
        std::memset(desc, 0, sizeof(*desc));
        return S_OK;
    }
    D3DXHANDLE STDMETHODCALLTYPE GetParameter(D3DXHANDLE, UINT index) override
    {
        if (index >= m_paramNames.size()) return 0;
        return m_paramNames[index].c_str();
    }
    D3DXHANDLE STDMETHODCALLTYPE GetParameterByName(D3DXHANDLE, const char* name) override
    {
        if (!name || !name[0]) return 0;
        return getOrCreateParam(name);
    }
    D3DXHANDLE STDMETHODCALLTYPE GetParameterBySemantic(D3DXHANDLE, const char* semantic) override
    {
        if (!semantic || !semantic[0]) return 0;
        const std::string lsem = toLowerAscii(semantic);
        for (const auto& kv : m_params)
        {
            if (!kv.second.semantic.empty() && toLowerAscii(kv.second.semantic) == lsem)
            {
                if (lsem == "matviewproj" && std::getenv("BF2_DEV_DIAG"))
                    std::fprintf(stderr, "[DIAG-FX] GetParameterBySemantic(matVIEWPROJ) -> found '%s' class=%d type=%d bytes=%u\n",
                                 kv.first.c_str(), (int)kv.second.paramClass, (int)kv.second.paramType, kv.second.bytes);
                return kv.first.c_str();
            }
        }
        if (lsem == "matviewproj" && std::getenv("BF2_DEV_DIAG"))
            std::fprintf(stderr, "[DIAG-FX] GetParameterBySemantic(matVIEWPROJ) -> NOT FOUND! params=%zu\n", m_params.size());
        return getOrCreateParam(semantic);
    }
    D3DXHANDLE STDMETHODCALLTYPE GetParameterElement(D3DXHANDLE h, UINT index) override
    {
        ParamSlot* p = findParam(h);
        if (p && p->paramType == D3DXPT_STRING && index < p->stringElements.size())
            return reinterpret_cast<D3DXHANDLE>(&p->stringElements[index]);
        return 0;
    }
    D3DXHANDLE STDMETHODCALLTYPE GetTechnique(UINT index) override
    {
        return (index < m_techs.size()) ? makeTechHandle(index) : 0;
    }
    D3DXHANDLE STDMETHODCALLTYPE GetTechniqueByName(const char* name) override
    {
        if (!name) return 0;
        std::string ln = toLowerAscii(name);
        for (size_t i = 0; i < m_techs.size(); ++i)
        {
            if (toLowerAscii(m_techs[i].name) == ln)
                return makeTechHandle(i);
        }
        return 0;
    }
    D3DXHANDLE STDMETHODCALLTYPE GetPass(D3DXHANDLE tech, UINT index) override
    {
        const ParsedTechnique* t = resolveTech(tech);
        if (!t || index >= t->passes.size()) return 0;
        return reinterpret_cast<D3DXHANDLE>(static_cast<uintptr_t>(0x20000 + index));
    }
    D3DXHANDLE STDMETHODCALLTYPE GetPassByName(D3DXHANDLE, const char*) override { return 0; }
    D3DXHANDLE STDMETHODCALLTYPE GetFunction(UINT) override { return 0; }
    D3DXHANDLE STDMETHODCALLTYPE GetFunctionByName(const char*) override { return 0; }
    D3DXHANDLE STDMETHODCALLTYPE GetAnnotation(D3DXHANDLE, UINT) override { return 0; }
    D3DXHANDLE STDMETHODCALLTYPE GetAnnotationByName(D3DXHANDLE obj, const char* name) override
    {
        if (!name) return 0;
        const ParsedTechnique* t = resolveTech(obj);
        if (!t) return 0;
        std::string ln = toLowerAscii(name);
        for (const auto& a : t->annotations)
        {
            if (toLowerAscii(a.name) == ln)
                return reinterpret_cast<D3DXHANDLE>(&a);
        }
        return 0;
    }
    HRESULT STDMETHODCALLTYPE SetValue(D3DXHANDLE h, const void* data, UINT bytes) override
    {
        ParamSlot* p = findParam(h);
        if (!p || !data || !bytes) return S_OK;
        if (p->paramClass == D3DXPC_SCALAR && bytes <= 8)
            m_paramStatesDirty = true;
        p->data.assign(static_cast<const unsigned char*>(data),
                       static_cast<const unsigned char*>(data) + bytes);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetValue(D3DXHANDLE h, void* data, UINT bytes) override
    {
        if (!h || !data || !bytes) return E_INVALIDARG;
        // Check if it's a technique annotation handle.
        for (const auto& t : m_techs)
        {
            for (const auto& a : t.annotations)
            {
                if (h == reinterpret_cast<D3DXHANDLE>(&a))
                {
                    const size_t avail = a.intValues.size() * sizeof(int);
                    std::memcpy(data, a.intValues.data(), std::min<size_t>(avail, bytes));
                    return S_OK;
                }
            }
        }
        ParamSlot* p = findParam(h);
        if (p && !p->data.empty())
            std::memcpy(data, p->data.data(), std::min<size_t>(p->data.size(), bytes));
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetBool(D3DXHANDLE h, WINBOOL b) override { return SetValue(h, &b, sizeof(b)); }
    HRESULT STDMETHODCALLTYPE GetBool(D3DXHANDLE h, WINBOOL* b) override { return b ? GetValue(h, b, sizeof(*b)) : E_INVALIDARG; }
    HRESULT STDMETHODCALLTYPE SetBoolArray(D3DXHANDLE h, const WINBOOL* b, UINT c) override { return SetValue(h, b, c * sizeof(WINBOOL)); }
    HRESULT STDMETHODCALLTYPE GetBoolArray(D3DXHANDLE h, WINBOOL* b, UINT c) override { return b ? GetValue(h, b, c * sizeof(WINBOOL)) : E_INVALIDARG; }
    HRESULT STDMETHODCALLTYPE SetInt(D3DXHANDLE h, INT n) override { return SetValue(h, &n, sizeof(n)); }
    HRESULT STDMETHODCALLTYPE GetInt(D3DXHANDLE h, INT* n) override { return n ? GetValue(h, n, sizeof(*n)) : E_INVALIDARG; }
    HRESULT STDMETHODCALLTYPE SetIntArray(D3DXHANDLE h, const INT* n, UINT c) override { return SetValue(h, n, c * sizeof(INT)); }
    HRESULT STDMETHODCALLTYPE GetIntArray(D3DXHANDLE h, INT* n, UINT c) override { return n ? GetValue(h, n, c * sizeof(INT)) : E_INVALIDARG; }
    HRESULT STDMETHODCALLTYPE SetFloat(D3DXHANDLE h, FLOAT f) override { return SetValue(h, &f, sizeof(f)); }
    HRESULT STDMETHODCALLTYPE GetFloat(D3DXHANDLE h, FLOAT* f) override { return f ? GetValue(h, f, sizeof(*f)) : E_INVALIDARG; }
    HRESULT STDMETHODCALLTYPE SetFloatArray(D3DXHANDLE h, const FLOAT* f, UINT c) override { return SetValue(h, f, c * sizeof(FLOAT)); }
    HRESULT STDMETHODCALLTYPE GetFloatArray(D3DXHANDLE h, FLOAT* f, UINT c) override { return f ? GetValue(h, f, c * sizeof(FLOAT)) : E_INVALIDARG; }
    HRESULT STDMETHODCALLTYPE SetVector(D3DXHANDLE h, const D3DXVECTOR4* v) override { return SetValue(h, v, sizeof(D3DXVECTOR4)); }
    HRESULT STDMETHODCALLTYPE GetVector(D3DXHANDLE h, D3DXVECTOR4* v) override { return v ? GetValue(h, v, sizeof(D3DXVECTOR4)) : E_INVALIDARG; }
    HRESULT STDMETHODCALLTYPE SetVectorArray(D3DXHANDLE h, const D3DXVECTOR4* v, UINT c) override { return SetValue(h, v, c * sizeof(D3DXVECTOR4)); }
    HRESULT STDMETHODCALLTYPE GetVectorArray(D3DXHANDLE h, D3DXVECTOR4* v, UINT c) override { return v ? GetValue(h, v, c * sizeof(D3DXVECTOR4)) : E_INVALIDARG; }
    HRESULT STDMETHODCALLTYPE SetMatrix(D3DXHANDLE h, const D3DXMATRIX* m) override
    {
        if (!m) return S_OK;
        if (h && std::getenv("BF2_DEV_DIAG") && (std::string(h) == "mviewproj" || std::string(h) == "matviewproj"))
        {
            static int s_smLog = 0;
            if (++s_smLog <= 3)
                std::fprintf(stderr, "[DIAG-FX] SetMatrix(%s) m0=(%.3f,%.3f,%.3f,%.3f)\n", h, m->m[0][0], m->m[0][1], m->m[0][2], m->m[0][3]);
        }
        D3DXMATRIX t;
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c)
                t.m[r][c] = m->m[c][r];
        return SetValue(h, &t, sizeof(D3DXMATRIX));
    }
    HRESULT STDMETHODCALLTYPE GetMatrix(D3DXHANDLE h, D3DXMATRIX* m) override { return m ? GetValue(h, m, sizeof(D3DXMATRIX)) : E_INVALIDARG; }
    HRESULT STDMETHODCALLTYPE SetMatrixArray(D3DXHANDLE h, const D3DXMATRIX* m, UINT c) override
    {
        if (!m || !c) return S_OK;
        std::vector<D3DXMATRIX> tmp(c);
        for (UINT i = 0; i < c; ++i)
            for (int r = 0; r < 4; ++r)
                for (int col = 0; col < 4; ++col)
                    tmp[i].m[r][col] = m[i].m[col][r];
        return SetValue(h, tmp.data(), c * sizeof(D3DXMATRIX));
    }
    HRESULT STDMETHODCALLTYPE GetMatrixArray(D3DXHANDLE h, D3DXMATRIX* m, UINT c) override { return m ? GetValue(h, m, c * sizeof(D3DXMATRIX)) : E_INVALIDARG; }
    HRESULT STDMETHODCALLTYPE SetMatrixPointerArray(D3DXHANDLE h, const D3DXMATRIX** m, UINT c) override
    {
        if (!m || !c) return S_OK;
        std::vector<D3DXMATRIX> tmp(c);
        for (UINT i = 0; i < c; ++i)
        {
            if (!m[i])
            {
                std::memset(&tmp[i], 0, sizeof(D3DXMATRIX));
                continue;
            }
            for (int r = 0; r < 4; ++r)
                for (int col = 0; col < 4; ++col)
                    tmp[i].m[r][col] = m[i]->m[col][r];
        }
        return SetValue(h, tmp.data(), c * sizeof(D3DXMATRIX));
    }
    HRESULT STDMETHODCALLTYPE GetMatrixPointerArray(D3DXHANDLE, D3DXMATRIX**, UINT) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE SetMatrixTranspose(D3DXHANDLE h, const D3DXMATRIX* m) override { return SetValue(h, m, sizeof(D3DXMATRIX)); }
    HRESULT STDMETHODCALLTYPE GetMatrixTranspose(D3DXHANDLE h, D3DXMATRIX* m) override { return GetMatrix(h, m); }
    HRESULT STDMETHODCALLTYPE SetMatrixTransposeArray(D3DXHANDLE h, const D3DXMATRIX* m, UINT c) override { return SetValue(h, m, c * sizeof(D3DXMATRIX)); }
    HRESULT STDMETHODCALLTYPE GetMatrixTransposeArray(D3DXHANDLE h, D3DXMATRIX* m, UINT c) override { return GetMatrixArray(h, m, c); }
    HRESULT STDMETHODCALLTYPE SetMatrixTransposePointerArray(D3DXHANDLE h, const D3DXMATRIX** m, UINT c) override
    {
        if (!m || !c) return S_OK;
        std::vector<D3DXMATRIX> tmp(c);
        for (UINT i = 0; i < c; ++i)
        {
            if (m[i]) tmp[i] = *m[i];
            else std::memset(&tmp[i], 0, sizeof(D3DXMATRIX));
        }
        return SetValue(h, tmp.data(), c * sizeof(D3DXMATRIX));
    }
    HRESULT STDMETHODCALLTYPE GetMatrixTransposePointerArray(D3DXHANDLE, D3DXMATRIX**, UINT) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE SetString(D3DXHANDLE, const char*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE GetString(D3DXHANDLE h, const char** s) override
    {
        if (!s) return E_INVALIDARG;
        *s = "";
        if (!h) return S_OK;
        for (const auto& kv : m_params)
        {
            const ParamSlot& p = kv.second;
            if (p.paramType != D3DXPT_STRING) continue;
            for (const auto& str : p.stringElements)
            {
                if (h == reinterpret_cast<D3DXHANDLE>(&str))
                {
                    *s = str.c_str();
                    return S_OK;
                }
            }
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetTexture(D3DXHANDLE h, IDirect3DBaseTexture9* tex) override
    {
        ParamSlot* p = findParam(h);
        if (!p) return S_OK;
        if (tex) tex->AddRef();
        if (p->texture) p->texture->Release();
        p->texture = tex;
        p->isTexture = true;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetTexture(D3DXHANDLE h, IDirect3DBaseTexture9** tex) override
    {
        if (!tex) return E_INVALIDARG;
        ParamSlot* p = findParam(h);
        *tex = (p && p->texture) ? p->texture : 0;
        if (*tex) (*tex)->AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPixelShader(D3DXHANDLE, IDirect3DPixelShader9** s) override { if (s) *s = 0; return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetVertexShader(D3DXHANDLE, IDirect3DVertexShader9** s) override { if (s) *s = 0; return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetArrayRange(D3DXHANDLE, UINT, UINT) override { return S_OK; }

    // ID3DXEffect
    HRESULT STDMETHODCALLTYPE GetPool(ID3DXEffectPool** pool) override { if (pool) *pool = 0; return S_OK; }
    HRESULT STDMETHODCALLTYPE SetTechnique(D3DXHANDLE h) override
    {
        if (!resolveTech(h)) return E_INVALIDARG;
        m_currentTech = h;
        return S_OK;
    }
    D3DXHANDLE STDMETHODCALLTYPE GetCurrentTechnique() override { return m_currentTech; }
    HRESULT STDMETHODCALLTYPE ValidateTechnique(D3DXHANDLE h) override
    {
        const ParsedTechnique* t = resolveTech(h);
        return (t && t->valid) ? S_OK : D3DERR_INVALIDCALL;
    }
    HRESULT STDMETHODCALLTYPE FindNextValidTechnique(D3DXHANDLE h, D3DXHANDLE* next) override
    {
        if (!next) return E_INVALIDARG;
        size_t start = 0;
        if (h)
        {
            uintptr_t raw = reinterpret_cast<uintptr_t>(h);
            if (raw >= 0x10000 && raw < 0x10000 + m_techs.size())
                start = (raw - 0x10000) + 1;
        }
        for (size_t i = start; i < m_techs.size(); ++i)
        {
            if (m_techs[i].valid)
            {
                *next = makeTechHandle(i);
                return S_OK;
            }
        }
        *next = 0;
        return E_FAIL;
    }
    WINBOOL STDMETHODCALLTYPE IsParameterUsed(D3DXHANDLE, D3DXHANDLE) override { return TRUE; }
    HRESULT STDMETHODCALLTYPE Begin(UINT* passes, DWORD) override
    {
        const ParsedTechnique* t = resolveTech(m_currentTech);
        if (!t) return E_FAIL;
        if (passes) *passes = static_cast<UINT>(t->passes.size());
        return S_OK;
    }
    static bool isLeakyRenderState(D3DRENDERSTATETYPE st)
    {
        return st == D3DRS_COLORWRITEENABLE || st == D3DRS_COLORWRITEENABLE1 ||
               st == D3DRS_COLORWRITEENABLE2 || st == D3DRS_COLORWRITEENABLE3 ||
               st == D3DRS_FOGENABLE || st == D3DRS_STENCILENABLE ||
               st == D3DRS_SCISSORTESTENABLE || st == D3DRS_BLENDOP ||
               st == D3DRS_DEPTHBIAS || st == D3DRS_SLOPESCALEDEPTHBIAS ||
               st == D3DRS_FILLMODE || st == D3DRS_ZFUNC || st == D3DRS_ALPHAFUNC;
    }

    void saveRenderState(D3DRENDERSTATETYPE st)
    {
        if (!isLeakyRenderState(st) || !m_device) return;
        for (const auto& s : m_savedRenderStates)
            if (s.state == st) return;
        DWORD prev = 0;
        if (SUCCEEDED(m_device->GetRenderState(st, &prev)))
            m_savedRenderStates.push_back({ st, prev });
    }

    void saveSamplerState(DWORD stage, D3DSAMPLERSTATETYPE type)
    {
        if (type != D3DSAMP_MIPMAPLODBIAS || !m_device) return;
        for (const auto& s : m_savedSamplerStates)
            if (s.stage == stage && s.type == type) return;
        DWORD prev = 0;
        if (SUCCEEDED(m_device->GetSamplerState(stage, type, &prev)))
            m_savedSamplerStates.push_back({ stage, type, prev });
    }

    void restoreSavedStates()
    {
        for (auto it = m_savedRenderStates.rbegin(); it != m_savedRenderStates.rend(); ++it)
        {
            if (m_stateManager) m_stateManager->SetRenderState(it->state, it->value);
            else if (m_device) m_device->SetRenderState(it->state, it->value);
        }
        m_savedRenderStates.clear();
        for (auto it = m_savedSamplerStates.rbegin(); it != m_savedSamplerStates.rend(); ++it)
        {
            if (m_stateManager) m_stateManager->SetSamplerState(it->stage, it->type, it->value);
            else if (m_device) m_device->SetSamplerState(it->stage, it->type, it->value);
        }
        m_savedSamplerStates.clear();
    }

    HRESULT STDMETHODCALLTYPE BeginPass(UINT passIdx) override
    {
        const ParsedTechnique* t = resolveTech(m_currentTech);
        if (!t || passIdx >= t->passes.size() || (!m_stateManager && !m_device)) return E_FAIL;
        m_activePass = static_cast<int>(passIdx);
        m_savedRenderStates.clear();
        m_savedSamplerStates.clear();
        const ParsedPass& p = t->passes[passIdx];

        static int s_bpLog = 0;
        static int s_devDiag = -1;
        if (s_devDiag < 0)
        {
            const char* v = std::getenv("BF2_DEV_DIAG");
            s_devDiag = (v && v[0] && v[0] != '0') ? 1 : 0;
        }
        if (s_devDiag && t->name.find("Terrain") == std::string::npos && t->name.find("Sky") == std::string::npos && t->name != "Shape" && t->name != "Line" && t->name != "Regular")
        {
            static int s_raBpLog = 0;
            if (++s_raBpLog <= 5)
            {
                std::fprintf(stderr, "[vkd3d-fx] RA BeginPass #%d tech=%s pass=%u vs=%p ps=%p rs=%zu prs=%zu ss=%zu tex=%zu vsC=%zu psC=%zu\n",
                             s_raBpLog, t->name.c_str(), passIdx,
                             static_cast<void*>(p.vs), static_cast<void*>(p.ps),
                             p.renderStates.size(), p.paramRenderStates.size(), p.samplerStates.size(), p.textures.size(),
                             p.vsConstants.size(), p.psConstants.size());
                for (const auto& b : p.vsConstants)
                {
                    auto it = m_params.find(b.nameLower);
                    const size_t sz = (it != m_params.end()) ? it->second.data.size() : 0;
                    const float* f = (sz >= 16) ? reinterpret_cast<const float*>(it->second.data.data()) : 0;
                    std::fprintf(stderr, "  [RA vsC] name=%s set=%u reg=%u cnt=%u sz=%zu f=(%.3f,%.3f,%.3f,%.3f)\n",
                                 b.nameLower.c_str(), b.registerSet, b.registerIndex, b.registerCount, sz,
                                 f ? f[0] : 0.0f, f ? f[1] : 0.0f, f ? f[2] : 0.0f, f ? f[3] : 0.0f);
                }
            }
        }
        if (s_devDiag && (s_bpLog < 8 || t->name.find("Terrain") != std::string::npos || t->name.find("Sky") != std::string::npos) && s_bpLog < 40)
        {
            ++s_bpLog;
            std::fprintf(stderr, "[vkd3d-fx] BeginPass #%d tech=%s pass=%u sm=%p vs=%p ps=%p rs=%zu prs=%zu ss=%zu tex=%zu vsC=%zu psC=%zu\n",
                         s_bpLog, t->name.c_str(), passIdx, static_cast<void*>(m_stateManager),
                         static_cast<void*>(p.vs), static_cast<void*>(p.ps),
                         p.renderStates.size(), p.paramRenderStates.size(), p.samplerStates.size(), p.textures.size(),
                         p.vsConstants.size(), p.psConstants.size());
            if (s_bpLog <= 20 && (t->name == "SkyDomeNV3x" || (t->name == "Hi_Terrain" && passIdx == 4)))
            {
                for (const auto& b : p.vsConstants)
                {
                    auto it = m_params.find(b.nameLower);
                    const size_t sz = (it != m_params.end()) ? it->second.data.size() : 0;
                    const float* f = (sz >= 16) ? reinterpret_cast<const float*>(it->second.data.data()) : 0;
                    std::fprintf(stderr, "  [vsC] name=%s set=%u reg=%u cnt=%u sz=%zu f=(%.3f,%.3f,%.3f,%.3f)\n",
                                 b.nameLower.c_str(), b.registerSet, b.registerIndex, b.registerCount, sz,
                                 f ? f[0] : 0.0f, f ? f[1] : 0.0f, f ? f[2] : 0.0f, f ? f[3] : 0.0f);
                }
                for (const auto& b : p.psConstants)
                {
                    IDirect3DBaseTexture9* tex = (b.registerSet == 3) ? resolveTexture(b.nameLower) : 0;
                    std::fprintf(stderr, "  [psC] name=%s set=%u reg=%u cnt=%u tex=%p\n",
                                 b.nameLower.c_str(), b.registerSet, b.registerIndex, b.registerCount, static_cast<void*>(tex));
                }
            }
            std::fflush(stderr);
        }

        if (m_stateManager)
        {
            m_stateManager->SetVertexShader(p.vs);
            m_stateManager->SetPixelShader(p.ps);
            for (const auto& rs : p.renderStates)
            {
                saveRenderState(rs.state);
                m_stateManager->SetRenderState(rs.state, rs.value);
            }
            // Apply sampler_state defaults BEFORE pass-level samplerStates so pass overrides win.
            for (const auto& b : p.psConstants)
            {
                if (b.registerSet != 3) continue;
                auto sit = m_params.find(b.nameLower);
                if (sit != m_params.end())
                    for (const auto& ss : sit->second.samplerStates)
                    {
                        saveSamplerState(b.registerIndex, ss.first);
                        m_stateManager->SetSamplerState(b.registerIndex, ss.first, ss.second);
                    }
            }
            for (const auto& ss : p.samplerStates)
            {
                saveSamplerState(ss.stage, ss.type);
                m_stateManager->SetSamplerState(ss.stage, ss.type, ss.value);
            }
            for (const auto& tb : p.textures)
            {
                if (IDirect3DBaseTexture9* tex = resolveTexture(toLowerAscii(tb.paramName)))
                    m_stateManager->SetTexture(tb.stage, tex);
            }
        }
        else
        {
            m_device->SetVertexShader(p.vs);
            m_device->SetPixelShader(p.ps);
            for (const auto& rs : p.renderStates)
            {
                saveRenderState(rs.state);
                m_device->SetRenderState(rs.state, rs.value);
            }
            for (const auto& b : p.psConstants)
            {
                if (b.registerSet != 3) continue;
                auto sit = m_params.find(b.nameLower);
                if (sit != m_params.end())
                    for (const auto& ss : sit->second.samplerStates)
                    {
                        saveSamplerState(b.registerIndex, ss.first);
                        m_device->SetSamplerState(b.registerIndex, ss.first, ss.second);
                    }
            }
            for (const auto& ss : p.samplerStates)
            {
                saveSamplerState(ss.stage, ss.type);
                m_device->SetSamplerState(ss.stage, ss.type, ss.value);
            }
            for (const auto& tb : p.textures)
            {
                if (IDirect3DBaseTexture9* tex = resolveTexture(toLowerAscii(tb.paramName)))
                    m_device->SetTexture(tb.stage, tex);
            }
        }
        applyParamStates(p);
        m_paramStatesDirty = false;
        applyConstants(p);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE CommitChanges() override
    {
        if (m_activePass >= 0 && m_device)
        {
            const ParsedTechnique* t = resolveTech(m_currentTech);
            if (t && static_cast<size_t>(m_activePass) < t->passes.size())
            {
                // Match D3DX9: only re-issue pass param render states if a scalar param changed
                // since BeginPass/CommitChanges, so queue-level overrides (e.g. RSMTTransparency)
                // aren't clobbered before DrawIndexedPrimitive.
                if (m_paramStatesDirty)
                {
                    applyParamStates(t->passes[static_cast<size_t>(m_activePass)]);
                    m_paramStatesDirty = false;
                }
                applyConstants(t->passes[static_cast<size_t>(m_activePass)]);
                static int s_raCcLog = 0;
                if (std::getenv("BF2_DEV_DIAG") && s_raCcLog < 3 &&
                    t->name.find("Terrain") == std::string::npos && t->name.find("Sky") == std::string::npos &&
                    t->name != "Shape" && t->name != "Line" && t->name != "Regular")
                {
                    ++s_raCcLog;
                    const ParsedPass& p = t->passes[static_cast<size_t>(m_activePass)];
                    std::fprintf(stderr, "[vkd3d-fx] RA CommitChanges #%d tech=%s vs=%p ps=%p vsC=%zu psC=%zu\n",
                                 s_raCcLog, t->name.c_str(), static_cast<void*>(p.vs), static_cast<void*>(p.ps),
                                 p.vsConstants.size(), p.psConstants.size());
                    for (const auto& b : p.vsConstants)
                    {
                        auto it = m_params.find(b.nameLower);
                        const size_t sz = (it != m_params.end()) ? it->second.data.size() : 0;
                        const float* f = (sz >= 16) ? reinterpret_cast<const float*>(it->second.data.data()) : 0;
                        std::fprintf(stderr, "  [CC vsC] name=%s set=%u reg=%u cnt=%u sz=%zu f=(%.3f,%.3f,%.3f,%.3f)\n",
                                     b.nameLower.c_str(), b.registerSet, b.registerIndex, b.registerCount, sz,
                                     f ? f[0] : 0.0f, f ? f[1] : 0.0f, f ? f[2] : 0.0f, f ? f[3] : 0.0f);
                    }
                    for (const auto& b : p.psConstants)
                    {
                        if (b.registerSet == 3)
                        {
                            IDirect3DBaseTexture9* tex = resolveTexture(b.nameLower);
                            std::fprintf(stderr, "  [CC psTex] name=%s reg=%u tex=%p\n",
                                         b.nameLower.c_str(), b.registerIndex, static_cast<void*>(tex));
                        }
                    }
                }
            }
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE EndPass() override
    {
        restoreSavedStates();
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
    static D3DXHANDLE makeTechHandle(size_t i)
    {
        return reinterpret_cast<D3DXHANDLE>(static_cast<uintptr_t>(0x10000 + i));
    }

    const ParsedTechnique* resolveTech(D3DXHANDLE h) const
    {
        uintptr_t raw = reinterpret_cast<uintptr_t>(h);
        if (raw >= 0x10000 && raw < 0x10000 + m_techs.size())
            return &m_techs[raw - 0x10000];
        return 0;
    }

    D3DXHANDLE getOrCreateParam(const char* name)
    {
        std::string key = toLowerAscii(name);
        auto it = m_params.find(key);
        if (it == m_params.end())
        {
            ParamSlot slot;
            slot.name = name;
            it = m_params.emplace(key, std::move(slot)).first;
            m_paramNames.push_back(it->first);
        }
        return it->first.c_str();
    }

    const ParsedAnnotation* findAnnotation(D3DXHANDLE h) const
    {
        if (!h) return 0;
        for (const auto& t : m_techs)
        {
            for (const auto& a : t.annotations)
            {
                if (h == reinterpret_cast<D3DXHANDLE>(&a))
                    return &a;
            }
        }
        return 0;
    }

    ParamSlot* findParam(D3DXHANDLE h)
    {
        if (!h) return 0;
        auto it = m_params.find(toLowerAscii(h));
        return (it != m_params.end()) ? &it->second : 0;
    }

    IDirect3DBaseTexture9* resolveTexture(const std::string& nameLower) const
    {
        auto it = m_params.find(nameLower);
        if (it == m_params.end())
            return 0;
        if (it->second.texture)
            return it->second.texture;
        if (!it->second.samplerTextureLower.empty())
        {
            auto tit = m_params.find(it->second.samplerTextureLower);
            if (tit != m_params.end())
                return tit->second.texture;
        }
        return 0;
    }

    void applyConstantList(const std::vector<ConstantBinding>& list, bool isVertex)
    {
        for (const auto& b : list)
        {
            if (b.registerSet == 3) // D3DXRS_SAMPLER
            {
                if (IDirect3DBaseTexture9* tex = resolveTexture(b.nameLower))
                {
                    if (m_stateManager) m_stateManager->SetTexture(b.registerIndex, tex);
                    else m_device->SetTexture(b.registerIndex, tex);
                }
                continue;
            }
            auto it = m_params.find(b.nameLower);
            if (it == m_params.end())
                continue;
            const ParamSlot& slot = it->second;
            if (b.registerSet == 0 && !slot.data.empty()) // D3DXRS_BOOL
            {
                const UINT cnt = std::min<UINT>(b.registerCount ? b.registerCount : 1u,
                                                static_cast<UINT>(std::max<size_t>(1, slot.data.size() / 4)));
                std::vector<BOOL> bvals(cnt, FALSE);
                for (UINT i = 0; i < cnt; ++i)
                {
                    DWORD w = 0;
                    const size_t off = static_cast<size_t>(i) * 4;
                    if (off < slot.data.size())
                        std::memcpy(&w, slot.data.data() + off, std::min<size_t>(4, slot.data.size() - off));
                    bvals[i] = w ? TRUE : FALSE;
                }
                if (m_stateManager)
                {
                    if (isVertex) m_stateManager->SetVertexShaderConstantB(b.registerIndex, bvals.data(), cnt);
                    else          m_stateManager->SetPixelShaderConstantB(b.registerIndex, bvals.data(), cnt);
                }
                else
                {
                    if (isVertex) m_device->SetVertexShaderConstantB(b.registerIndex, bvals.data(), cnt);
                    else          m_device->SetPixelShaderConstantB(b.registerIndex, bvals.data(), cnt);
                }
                continue;
            }
            if (b.registerSet == 1 && !slot.data.empty()) // D3DXRS_INT4
            {
                const UINT cnt = std::min<UINT>(b.registerCount ? b.registerCount : 1u,
                                                static_cast<UINT>(std::max<size_t>(1, (slot.data.size() + 15) / 16)));
                std::vector<INT> ivals(cnt * 4, 0);
                std::memcpy(ivals.data(), slot.data.data(), std::min<size_t>(slot.data.size(), ivals.size() * sizeof(INT)));
                if (m_stateManager)
                {
                    if (isVertex) m_stateManager->SetVertexShaderConstantI(b.registerIndex, ivals.data(), cnt);
                    else          m_stateManager->SetPixelShaderConstantI(b.registerIndex, ivals.data(), cnt);
                }
                else
                {
                    if (isVertex) m_device->SetVertexShaderConstantI(b.registerIndex, ivals.data(), cnt);
                    else          m_device->SetPixelShaderConstantI(b.registerIndex, ivals.data(), cnt);
                }
                continue;
            }
            if (b.registerSet == 2 && !slot.data.empty()) // D3DXRS_FLOAT4
            {
                if (slot.data.size() < 16)
                {
                    float padded[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
                    std::memcpy(padded, slot.data.data(), slot.data.size());
                    if (m_stateManager)
                    {
                        if (isVertex) m_stateManager->SetVertexShaderConstantF(b.registerIndex, padded, 1);
                        else          m_stateManager->SetPixelShaderConstantF(b.registerIndex, padded, 1);
                    }
                    else
                    {
                        if (isVertex) m_device->SetVertexShaderConstantF(b.registerIndex, padded, 1);
                        else          m_device->SetPixelShaderConstantF(b.registerIndex, padded, 1);
                    }
                }
                else if (b.nameLower == "lights" && slot.data.size() >= 68 && (slot.data.size() % 68) == 0)
                {
                    // Unpack tightly packed RaLightRecord (68 B: pos[3], dir[3], color[3], scaled24,
                    // spec[4], invRangeSq, ...) into 16-byte HLSL register rows for struct Light.
                    const UINT numLights = static_cast<UINT>(slot.data.size() / 68);
                    std::vector<float> unpacked(numLights * 20, 0.0f);
                    for (UINT li = 0; li < numLights; ++li)
                    {
                        const float* src = reinterpret_cast<const float*>(slot.data.data() + li * 68);
                        float* dst = unpacked.data() + li * 20;
                        dst[0] = src[0]; dst[1] = src[1]; dst[2] = src[2];
                        dst[4] = src[3]; dst[5] = src[4]; dst[6] = src[5];
                        dst[8] = src[6]; dst[9] = src[7]; dst[10] = src[8]; dst[11] = src[9];
                        dst[12] = src[10]; dst[13] = src[11]; dst[14] = src[12]; dst[15] = src[13];
                        dst[16] = src[14];
                    }
                    const UINT maxRegs = numLights * 5;
                    const UINT count = std::min<UINT>(b.registerCount ? b.registerCount : maxRegs, maxRegs);
                    if (m_stateManager)
                    {
                        if (isVertex) m_stateManager->SetVertexShaderConstantF(b.registerIndex, unpacked.data(), count);
                        else          m_stateManager->SetPixelShaderConstantF(b.registerIndex, unpacked.data(), count);
                    }
                    else
                    {
                        if (isVertex) m_device->SetVertexShaderConstantF(b.registerIndex, unpacked.data(), count);
                        else          m_device->SetPixelShaderConstantF(b.registerIndex, unpacked.data(), count);
                    }
                }
                else if ((b.typeClass == 2 || b.typeClass == 3) &&
                         b.regsPerMatrix > 0 && b.regsPerMatrix < 4 &&
                         b.elements > 1 && slot.data.size() >= 64 && (slot.data.size() % 64) == 0)
                {
                    // Pack 4x4 (64 B) matrix arrays into compact float4x3 / float3x4 register
                    // stride (e.g. 3 float4 registers per matrix for GeomBones, mOneBoneSkinning,
                    // MatBones, mBoneArray, instanceTransformations).
                    const UINT numMats = static_cast<UINT>(slot.data.size() / 64);
                    const UINT stride = b.regsPerMatrix;
                    std::vector<float> packed(numMats * stride * 4, 0.0f);
                    for (UINT mi = 0; mi < numMats; ++mi)
                    {
                        const float* src = reinterpret_cast<const float*>(slot.data.data() + mi * 64);
                        float* dst = packed.data() + mi * stride * 4;
                        std::memcpy(dst, src, stride * 16);
                    }
                    const UINT maxRegs = numMats * stride;
                    const UINT count = std::min<UINT>(b.registerCount ? b.registerCount : maxRegs, maxRegs);
                    if (count > 0)
                    {
                        if (m_stateManager)
                        {
                            if (isVertex) m_stateManager->SetVertexShaderConstantF(b.registerIndex, packed.data(), count);
                            else          m_stateManager->SetPixelShaderConstantF(b.registerIndex, packed.data(), count);
                        }
                        else
                        {
                            if (isVertex) m_device->SetVertexShaderConstantF(b.registerIndex, packed.data(), count);
                            else          m_device->SetPixelShaderConstantF(b.registerIndex, packed.data(), count);
                        }
                    }
                }
                else
                {
                    const UINT availRegs = static_cast<UINT>(slot.data.size() / 16);
                    const UINT count = std::min<UINT>(b.registerCount ? b.registerCount : availRegs, availRegs);
                    if (count > 0)
                    {
                        const float* fdata = reinterpret_cast<const float*>(slot.data.data());
                        if (m_stateManager)
                        {
                            if (isVertex) m_stateManager->SetVertexShaderConstantF(b.registerIndex, fdata, count);
                            else          m_stateManager->SetPixelShaderConstantF(b.registerIndex, fdata, count);
                        }
                        else
                        {
                            if (isVertex) m_device->SetVertexShaderConstantF(b.registerIndex, fdata, count);
                            else          m_device->SetPixelShaderConstantF(b.registerIndex, fdata, count);
                        }
                    }
                }
            }
        }
    }

    void applyParamStates(const ParsedPass& p)
    {
        for (const auto& prs : p.paramRenderStates)
        {
            auto it = m_params.find(prs.paramNameLower);
            if (it == m_params.end() || it->second.data.size() < 4)
                continue;
            DWORD val = 0;
            std::memcpy(&val, it->second.data.data(), sizeof(DWORD));
            if (prs.state == D3DRS_ALPHABLENDENABLE || prs.state == D3DRS_ALPHATESTENABLE ||
                prs.state == D3DRS_ZWRITEENABLE || prs.state == D3DRS_ZENABLE)
                val = val ? 1u : 0u;
            saveRenderState(prs.state);
            if (m_stateManager) m_stateManager->SetRenderState(prs.state, val);
            else if (m_device) m_device->SetRenderState(prs.state, val);
        }
    }

    void applyConstants(const ParsedPass& p)
    {
        if (!m_device) return;
        applyConstantList(p.vsConstants, true);
        applyConstantList(p.psConstants, false);
    }

    long m_refCount = 1;
    IDirect3DDevice9* m_device = 0;
    ID3DXEffectStateManager* m_stateManager = 0;
    D3DXHANDLE m_currentTech = 0;
    int m_activePass = -1;
    bool m_paramStatesDirty = false;
    std::vector<StateEntry> m_savedRenderStates;
    std::vector<SamplerStateEntry> m_savedSamplerStates;
    std::vector<ParsedTechnique> m_techs;
    std::map<std::string, ParamSlot> m_params;
    std::vector<std::string> m_paramNames;
};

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
    if (!device || !srcData || srcDataLen == 0)
        return E_INVALIDARG;

    static const bool s_enabled = []() {
        const char* v = std::getenv("BF2_VKD3D_FX");
        return !(v && v[0] == '0' && v[1] == '\0');
    }();
    if (!s_enabled)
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
    preproc.macros = macros.empty() ? 0 : macros.data();
    preproc.macro_count = static_cast<unsigned int>(macros.size());
    preproc.pfn_open_include = include ? &vkd3dOpenInclude : 0;
    preproc.pfn_close_include = include ? &vkd3dCloseInclude : 0;
    preproc.include_context = include;

    vkd3d_shader_compile_option opt;
    opt.name = VKD3D_SHADER_COMPILE_OPTION_API_VERSION;
    opt.value = VKD3D_SHADER_API_VERSION_1_14;

    // Patch raw HLSL BEFORE vkd3d_shader_preprocess expands CEXP(...) and #if _LIGHTMAP_.
    // In RaShaderSTM.fx, getDiffusePixelLighting omits #if _LIGHTMAP_ around SinglePointColor
    // (unlike getDiffuseVertexLighting), so non-lightmapped LOD0/1 meshes add (0.8,0.8,0.8) on top.
    std::string patchedSrc(static_cast<const char*>(srcData), srcDataLen);
    {
        static const char kFrom[] = "diffuse += lightmap.r * CEXP(SinglePointColor);";
        static const char kTo[]   = "#if _LIGHTMAP_\ndiffuse += lightmap.r * CEXP(SinglePointColor);\n#endif";
        const size_t pos = patchedSrc.find(kFrom);
        if (pos != std::string::npos)
            patchedSrc.replace(pos, sizeof(kFrom) - 1, kTo);
    }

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
    if (messages)
        vkd3d_shader_free_messages(messages);

    std::string sourceText;
    if (ppRet == VKD3D_OK && ppCode.code && ppCode.size > 0)
    {
        sourceText.assign(static_cast<const char*>(ppCode.code), ppCode.size);
        vkd3d_shader_free_shader_code(&ppCode);
    }
    else
    {
        sourceText.assign(static_cast<const char*>(srcData), srcDataLen);
    }

    sourceText = stripLineDirectives(stripComments(sourceText));

    std::string hlsl;
    std::vector<ParsedTechnique> techs;
    parseTechniques(sourceText, hlsl, techs);

    // Upgrade any legacy shader target tokens remaining in top-level declarations (e.g.
    // vertexshader arrays in StaticMesh.fx) so vkd3d-shader 2.2 accepts them.
    auto replaceAll = [&](const char* from, const char* to) {
        const size_t fl = std::strlen(from);
        const size_t tl = std::strlen(to);
        size_t pos = 0;
        while ((pos = hlsl.find(from, pos)) != std::string::npos)
        {
            hlsl.replace(pos, fl, to);
            pos += tl;
        }
    };
    replaceAll("vs_1_1", "vs_2_0");
    replaceAll("vs_1_0", "vs_2_0");
    replaceAll("ps_1_1", "ps_2_0");
    replaceAll("ps_1_2", "ps_2_0");
    replaceAll("ps_1_3", "ps_2_0");
    replaceAll("ps_1_4", "ps_2_0");
    replaceAll("sampler2D inHeightSampler", "sampler inHeightSampler");
    // Guard pow(fogVals.x, 3) against negative base (Vulkan/SPIR-V NaN -> FogColor blowout on near-camera meshes).
    replaceAll("pow(fogVals.x, 3)", "pow(saturate(fogVals.x), 3)");
    replaceAll("pow(fogVals.x,3)", "pow(saturate(fogVals.x), 3)");
    replaceAll("pow(fogVals.x, 3.0)", "pow(saturate(fogVals.x), 3.0)");
    replaceAll("pow(fogVals.x,3.0)", "pow(saturate(fogVals.x), 3.0)");
    // Strip legacy profile prefix inside register(vs_2_0, c12) -> register(c12),
    // tolerating whitespace emitted by vkd3d_shader_preprocess (e.g. `register ( vs_2_0 , c12 )`).
    {
        size_t pos = 0;
        while ((pos = hlsl.find("register", pos)) != std::string::npos)
        {
            const bool prevOk = (pos == 0) || !isIdentChar(hlsl[pos - 1]);
            if (!prevOk || (pos + 8 < hlsl.size() && isIdentChar(hlsl[pos + 8])))
            {
                pos += 8;
                continue;
            }
            size_t p = pos + 8;
            while (p < hlsl.size() && std::isspace(static_cast<unsigned char>(hlsl[p]))) ++p;
            if (p >= hlsl.size() || hlsl[p] != '(') { pos = p; continue; }
            size_t openParen = p++;
            while (p < hlsl.size() && std::isspace(static_cast<unsigned char>(hlsl[p]))) ++p;
            size_t tokStart = p;
            while (p < hlsl.size() && isIdentChar(hlsl[p])) ++p;
            std::string tok = toLowerAscii(hlsl.substr(tokStart, p - tokStart));
            if (tok.size() >= 6 && (tok.compare(0, 3, "vs_") == 0 || tok.compare(0, 3, "ps_") == 0))
            {
                while (p < hlsl.size() && std::isspace(static_cast<unsigned char>(hlsl[p]))) ++p;
                if (p < hlsl.size() && hlsl[p] == ',')
                {
                    hlsl.erase(openParen + 1, (p + 1) - (openParen + 1));
                    pos = openParen + 1;
                    continue;
                }
            }
            pos = p;
        }
    }

    struct CachedStage
    {
        bool ok = false;
        std::vector<unsigned char> bc;
        std::vector<ConstantBinding> constants;
    };
    std::map<std::string, CachedStage> stageCache;
    int wrapCounter = 0;
    int vsOk = 0, vsFail = 0, psOk = 0, psFail = 0;
    int validTechs = 0;
    size_t ctabTotal = 0;
    for (auto& t : techs)
    {
        bool anyPassOk = false;
        for (auto& p : t.passes)
        {
            if (!p.vsEntry.empty())
            {
                const std::string key = p.vsProfile + "|" + p.vsEntry + "|" + p.vsArgs;
                auto it = stageCache.find(key);
                if (it == stageCache.end())
                {
                    CachedStage cs;
                    std::string specEntry;
                    const std::string specHlsl = specializeHlslEntry(hlsl, p.vsEntry, p.vsArgs, ++wrapCounter, specEntry);
                    cs.ok = compileStageToD3dbc(specHlsl, p.vsProfile, specEntry, cs.bc);
                    if (cs.ok)
                        parseD3dbcCtab(cs.bc, cs.constants);
                    it = stageCache.emplace(key, std::move(cs)).first;
                }
                if (it->second.ok &&
                    SUCCEEDED(device->CreateVertexShader(reinterpret_cast<const DWORD*>(it->second.bc.data()), &p.vs)))
                {
                    p.vsConstants = it->second.constants;
                    ctabTotal += p.vsConstants.size();
                    ++vsOk;
                    anyPassOk = true;
                }
                else
                {
                    ++vsFail;
                }
            }
            if (!p.psEntry.empty())
            {
                const std::string key = p.psProfile + "|" + p.psEntry + "|" + p.psArgs;
                auto it = stageCache.find(key);
                if (it == stageCache.end())
                {
                    CachedStage cs;
                    std::string specEntry;
                    const std::string baseHlsl = (p.psEntry == "_bf2_asm_zfill_ps")
                        ? (hlsl + "\nfloat4 _bf2_asm_zfill_ps(float2 t0 : TEXCOORD0) : COLOR { float4 r1 = tex2D(sampler0Clamp, t0); return float4(r1.z * vGIColor.xyz, saturate(r1.y)); }\n")
                        : hlsl;
                    const std::string specHlsl = specializeHlslEntry(baseHlsl, p.psEntry, p.psArgs, ++wrapCounter, specEntry);
                    cs.ok = compileStageToD3dbc(specHlsl, p.psProfile, specEntry, cs.bc);
                    if (cs.ok)
                        parseD3dbcCtab(cs.bc, cs.constants);
                    it = stageCache.emplace(key, std::move(cs)).first;
                }
                if (it->second.ok &&
                    SUCCEEDED(device->CreatePixelShader(reinterpret_cast<const DWORD*>(it->second.bc.data()), &p.ps)))
                {
                    p.psConstants = it->second.constants;
                    ctabTotal += p.psConstants.size();
                    ++psOk;
                    anyPassOk = true;
                }
                else
                {
                    ++psFail;
                }
            }
        }
        t.valid = anyPassOk;
        if (t.valid) ++validTechs;
    }

    std::vector<ParamSlot> parsedParams;
    parseGlobalParameters(hlsl, parsedParams);

    static int s_fxIdx = 0;
    const int idx = ++s_fxIdx;
    if (std::getenv("BF2_DEV_DIAG") && hlsl.find("matVIEWPROJ") != std::string::npos)
    {
        std::fprintf(stderr, "[DIAG-FX #%02d] hlsl has matVIEWPROJ; parsed %zu params:", idx, parsedParams.size());
        for (const auto& ps : parsedParams) std::fprintf(stderr, " %s", ps.name.c_str());
        const size_t at = hlsl.find("matVIEWPROJ");
        if (FILE* df = std::fopen("/tmp/bf2_terrain_hlsl.txt", "wb")) { std::fwrite(hlsl.data(), 1, hlsl.size(), df); std::fclose(df); }
        std::fprintf(stderr, "\n[DIAG-FX] ctx: %.160s\n", hlsl.substr(at > 80 ? at - 80 : 0, 160).c_str());
    }
    if (std::getenv("BF2_DEV_DIAG"))
    {
        for (const auto& ps : parsedParams)
            if (toLowerAscii(ps.name) == "mviewproj")
                std::fprintf(stderr, "[DIAG-FX #%02d] parsed mViewProj sem='%s' class=%d type=%d bytes=%u\n",
                             idx, ps.semantic.c_str(), (int)ps.paramClass, (int)ps.paramType, ps.bytes);
    }
    std::fprintf(stderr, "[vkd3d-d3dbc #%02d] techs=%zu (valid=%d) vs=%d/%d ps=%d/%d ctab=%zu params=%zu\n",
                 idx, techs.size(), validTechs, vsOk, vsOk + vsFail, psOk, psOk + psFail, ctabTotal,
                 parsedParams.size());
    std::fflush(stderr);

    if (validTechs == 0)
        return E_FAIL;

    if (effect)
        *effect = new NativeD3DXEffect(device, std::move(techs), std::move(parsedParams));
    return S_OK;
}

#endif // !_WIN32
