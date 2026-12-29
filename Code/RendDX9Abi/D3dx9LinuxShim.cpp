// [PLATFORM] Non-Windows shim supplying unresolved D3DX9, Bink, TextureAtlasBuilder, and CRT
// symbols so libRendDX9.so links cleanly against DXVK-Native on 64-bit Linux.
// Matrix math, float16 conversion, shader version query, and _strlwr are real implementations;
// remaining D3DX9/Bink/TextureAtlas entry points log once on first call and return E_NOTIMPL/0/null.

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
#include "Bink.h"
#include "../BF2/RendDX9/TextureAtlas/TextureAtlasBuilder/ITextureAtlas.h"

#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

inline void logOnce(bool& flag, const char* name)
{
    if (!flag)
    {
        flag = true;
        std::fprintf(stderr, "[libRendDX9 stub] %s called\n", name);
        std::fflush(stderr);
    }
}

#define SHIM_LOG_ONCE(name)                 \
    do {                                    \
        static bool s_logged = false;       \
        logOnce(s_logged, name);            \
    } while (0)

inline unsigned short float32ToHalf(float value)
{
    uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    const uint32_t sign = (bits >> 16) & 0x8000u;
    int32_t exp = static_cast<int32_t>((bits >> 23) & 0xFFu) - 127 + 15;
    uint32_t mant = bits & 0x7FFFFFu;

    if (exp <= 0)
    {
        if (exp < -10)
            return static_cast<unsigned short>(sign);
        mant |= 0x800000u;
        const uint32_t shift = static_cast<uint32_t>(14 - exp);
        return static_cast<unsigned short>(sign | (mant >> shift));
    }
    if (exp >= 31)
    {
        if (((bits >> 23) & 0xFFu) == 0xFFu && mant != 0)
            return static_cast<unsigned short>(sign | 0x7E00u); // NaN
        return static_cast<unsigned short>(sign | 0x7C00u);     // Inf
    }
    return static_cast<unsigned short>(sign | (static_cast<uint32_t>(exp) << 10) | (mant >> 13));
}

inline uint32_t readU32LE(const unsigned char* p)
{
    return static_cast<uint32_t>(p[0])
         | (static_cast<uint32_t>(p[1]) << 8)
         | (static_cast<uint32_t>(p[2]) << 16)
         | (static_cast<uint32_t>(p[3]) << 24);
}

inline uint32_t makeFourCC(char a, char b, char c, char d)
{
    return static_cast<uint32_t>(static_cast<unsigned char>(a))
         | (static_cast<uint32_t>(static_cast<unsigned char>(b)) << 8)
         | (static_cast<uint32_t>(static_cast<unsigned char>(c)) << 16)
         | (static_cast<uint32_t>(static_cast<unsigned char>(d)) << 24);
}

bool parseDdsImageInfo(const void* data, UINT size, D3DXIMAGE_INFO* out)
{
    // TextureManager probes 0x7C (124) bytes, which covers magic through dwCaps4.
    if (!data || !out || size < 0x7C)
        return false;

    const unsigned char* p = static_cast<const unsigned char*>(data);
    if (readU32LE(p + 0) != makeFourCC('D', 'D', 'S', ' '))
        return false;

    const uint32_t dwSize = readU32LE(p + 4);
    if (dwSize != 124)
        return false;

    const uint32_t dwFlags       = readU32LE(p + 8);
    const uint32_t dwHeight      = readU32LE(p + 12);
    const uint32_t dwWidth       = readU32LE(p + 16);
    const uint32_t dwDepth       = readU32LE(p + 24);
    const uint32_t dwMipMapCount = readU32LE(p + 28);

    const uint32_t pfFlags = readU32LE(p + 80);
    const uint32_t pfFourCC = readU32LE(p + 84);
    const uint32_t pfBits   = readU32LE(p + 88);
    const uint32_t pfR      = readU32LE(p + 92);
    const uint32_t pfG      = readU32LE(p + 96);
    const uint32_t pfB      = readU32LE(p + 100);
    const uint32_t pfA      = readU32LE(p + 104);

    const uint32_t dwCaps2 = readU32LE(p + 112);

    const uint32_t DDPF_ALPHAPIXELS = 0x00000001u;
    const uint32_t DDPF_ALPHA       = 0x00000002u;
    const uint32_t DDPF_FOURCC      = 0x00000004u;
    const uint32_t DDPF_RGB         = 0x00000040u;
    const uint32_t DDPF_LUMINANCE   = 0x00020000u;
    const uint32_t DDSD_MIPMAPCOUNT = 0x00020000u;
    const uint32_t DDSD_DEPTH       = 0x00800000u;
    const uint32_t DDSCAPS2_CUBEMAP = 0x00000200u;
    const uint32_t DDSCAPS2_VOLUME  = 0x00200000u;

    D3DFORMAT fmt = D3DFMT_UNKNOWN;
    if (pfFlags & DDPF_FOURCC)
    {
        if      (pfFourCC == makeFourCC('D','X','T','1')) fmt = D3DFMT_DXT1;
        else if (pfFourCC == makeFourCC('D','X','T','2')) fmt = D3DFMT_DXT2;
        else if (pfFourCC == makeFourCC('D','X','T','3')) fmt = D3DFMT_DXT3;
        else if (pfFourCC == makeFourCC('D','X','T','4')) fmt = D3DFMT_DXT4;
        else if (pfFourCC == makeFourCC('D','X','T','5')) fmt = D3DFMT_DXT5;
        else if (pfFourCC == 36u || pfFourCC == 110u || pfFourCC == 111u ||
                 pfFourCC == 112u || pfFourCC == 113u || pfFourCC == 114u ||
                 pfFourCC == 115u || pfFourCC == 116u)
            fmt = static_cast<D3DFORMAT>(pfFourCC);
        else
            fmt = static_cast<D3DFORMAT>(pfFourCC);
    }
    else if (pfFlags & DDPF_RGB)
    {
        if (pfBits == 32)
        {
            if (pfR == 0x00FF0000u && pfG == 0x0000FF00u && pfB == 0x000000FFu)
                fmt = (pfFlags & DDPF_ALPHAPIXELS) ? D3DFMT_A8R8G8B8 : D3DFMT_X8R8G8B8;
            else if (pfR == 0x000000FFu && pfG == 0x0000FF00u && pfB == 0x00FF0000u)
                fmt = (pfFlags & DDPF_ALPHAPIXELS) ? D3DFMT_A8B8G8R8 : D3DFMT_X8B8G8R8;
            else if (pfR == 0x0000FFFFu && pfG == 0xFFFF0000u)
                fmt = D3DFMT_G16R16;
            else
                fmt = (pfFlags & DDPF_ALPHAPIXELS) ? D3DFMT_A8R8G8B8 : D3DFMT_X8R8G8B8;
        }
        else if (pfBits == 24)
        {
            fmt = D3DFMT_R8G8B8;
        }
        else if (pfBits == 16)
        {
            if (pfR == 0xF800u && pfG == 0x07E0u && pfB == 0x001Fu)
                fmt = D3DFMT_R5G6B5;
            else if (pfR == 0x7C00u && pfG == 0x03E0u && pfB == 0x001Fu)
                fmt = (pfA == 0x8000u) ? D3DFMT_A1R5G5B5 : D3DFMT_X1R5G5B5;
            else if (pfR == 0x0F00u && pfG == 0x00F0u && pfB == 0x000Fu)
                fmt = (pfA == 0xF000u) ? D3DFMT_A4R4G4B4 : D3DFMT_X4R4G4B4;
        }
    }
    else if (pfFlags & DDPF_LUMINANCE)
    {
        if (pfBits == 8)
            fmt = D3DFMT_L8;
        else if (pfBits == 16)
            fmt = (pfFlags & DDPF_ALPHAPIXELS) ? D3DFMT_A8L8 : D3DFMT_L16;
    }
    else if (pfFlags & DDPF_ALPHA)
    {
        if (pfBits == 8)
            fmt = D3DFMT_A8;
    }

    if (fmt == D3DFMT_UNKNOWN)
        return false;

    std::memset(out, 0, sizeof(*out));
    out->Width  = dwWidth;
    out->Height = dwHeight;
    out->Depth  = (dwFlags & DDSD_DEPTH) ? (dwDepth ? dwDepth : 1u) : 1u;
    out->MipLevels = (dwFlags & DDSD_MIPMAPCOUNT) ? (dwMipMapCount ? dwMipMapCount : 1u) : 1u;
    out->Format = fmt;
    if (dwCaps2 & DDSCAPS2_CUBEMAP)
        out->ResourceType = D3DRTYPE_CUBETEXTURE;
    else if (dwCaps2 & DDSCAPS2_VOLUME)
        out->ResourceType = D3DRTYPE_VOLUMETEXTURE;
    else
        out->ResourceType = D3DRTYPE_TEXTURE;
    out->ImageFileFormat = D3DXIFF_DDS;
    return true;
}

} // anonymous namespace

extern "C" {

// --- CRT helpers ---

char* _strlwr(char* s)
{
    if (!s)
        return 0;
    for (unsigned char* p = reinterpret_cast<unsigned char*>(s); *p; ++p)
        *p = static_cast<unsigned char>(std::tolower(*p));
    return s;
}

void _purecall()
{
    std::fprintf(stderr, "[libRendDX9] pure virtual function call (_purecall)\n");
    std::fflush(stderr);
    std::abort();
}

// --- Real D3DX9 math & utility implementations ---

D3DXMATRIX* WINAPI D3DXMatrixMultiply(D3DXMATRIX* pout, const D3DXMATRIX* pm1, const D3DXMATRIX* pm2)
{
    D3DXMATRIX out;
    for (int i = 0; i < 4; ++i)
    {
        for (int j = 0; j < 4; ++j)
        {
            out.m[i][j] = pm1->m[i][0] * pm2->m[0][j]
                        + pm1->m[i][1] * pm2->m[1][j]
                        + pm1->m[i][2] * pm2->m[2][j]
                        + pm1->m[i][3] * pm2->m[3][j];
        }
    }
    *pout = out;
    return pout;
}

D3DXMATRIX* WINAPI D3DXMatrixTranspose(D3DXMATRIX* pout, const D3DXMATRIX* pm)
{
    D3DXMATRIX out;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            out.m[i][j] = pm->m[j][i];
    *pout = out;
    return pout;
}

D3DXMATRIX* WINAPI D3DXMatrixInverse(D3DXMATRIX* pout, FLOAT* pdeterminant, const D3DXMATRIX* pm)
{
    const float* m = &pm->m[0][0];
    float inv[16];

    inv[0]  =  m[5]*m[10]*m[15] - m[5]*m[11]*m[14] - m[9]*m[6]*m[15] + m[9]*m[7]*m[14] + m[13]*m[6]*m[11] - m[13]*m[7]*m[10];
    inv[4]  = -m[4]*m[10]*m[15] + m[4]*m[11]*m[14] + m[8]*m[6]*m[15] - m[8]*m[7]*m[14] - m[12]*m[6]*m[11] + m[12]*m[7]*m[10];
    inv[8]  =  m[4]*m[9]*m[15]  - m[4]*m[11]*m[13] - m[8]*m[5]*m[15] + m[8]*m[7]*m[13] + m[12]*m[5]*m[11] - m[12]*m[7]*m[9];
    inv[12] = -m[4]*m[9]*m[14]  + m[4]*m[10]*m[13] + m[8]*m[5]*m[14] - m[8]*m[6]*m[13] - m[12]*m[5]*m[10] + m[12]*m[6]*m[9];

    inv[1]  = -m[1]*m[10]*m[15] + m[1]*m[11]*m[14] + m[9]*m[2]*m[15] - m[9]*m[3]*m[14] - m[13]*m[2]*m[11] + m[13]*m[3]*m[10];
    inv[5]  =  m[0]*m[10]*m[15] - m[0]*m[11]*m[14] - m[8]*m[2]*m[15] + m[8]*m[3]*m[14] + m[12]*m[2]*m[11] - m[12]*m[3]*m[10];
    inv[9]  = -m[0]*m[9]*m[15]  + m[0]*m[11]*m[13] + m[8]*m[1]*m[15] - m[8]*m[3]*m[13] - m[12]*m[1]*m[11] + m[12]*m[3]*m[9];
    inv[13] =  m[0]*m[9]*m[14]  - m[0]*m[10]*m[13] - m[8]*m[1]*m[14] + m[8]*m[2]*m[13] + m[12]*m[1]*m[10] - m[12]*m[2]*m[9];

    inv[2]  =  m[1]*m[6]*m[15]  - m[1]*m[7]*m[14]  - m[5]*m[2]*m[15] + m[5]*m[3]*m[14] + m[13]*m[2]*m[7]  - m[13]*m[3]*m[6];
    inv[6]  = -m[0]*m[6]*m[15]  + m[0]*m[7]*m[14]  + m[4]*m[2]*m[15] - m[4]*m[3]*m[14] - m[12]*m[2]*m[7]  + m[12]*m[3]*m[6];
    inv[10] =  m[0]*m[5]*m[15]  - m[0]*m[7]*m[13]  - m[4]*m[1]*m[15] + m[4]*m[3]*m[13] + m[12]*m[1]*m[7]  - m[12]*m[3]*m[5];
    inv[14] = -m[0]*m[5]*m[14]  + m[0]*m[6]*m[13]  + m[4]*m[1]*m[14] - m[4]*m[2]*m[13] - m[12]*m[1]*m[6]  + m[12]*m[2]*m[5];

    inv[3]  = -m[1]*m[6]*m[11]  + m[1]*m[7]*m[10]  + m[5]*m[2]*m[11] - m[5]*m[3]*m[10] - m[9]*m[2]*m[7]   + m[9]*m[3]*m[6];
    inv[7]  =  m[0]*m[6]*m[11]  - m[0]*m[7]*m[10]  - m[4]*m[2]*m[11] + m[4]*m[3]*m[10] + m[8]*m[2]*m[7]   - m[8]*m[3]*m[6];
    inv[11] = -m[0]*m[5]*m[11]  + m[0]*m[7]*m[9]   + m[4]*m[1]*m[11] - m[4]*m[3]*m[9]  - m[8]*m[1]*m[7]   + m[8]*m[3]*m[5];
    inv[15] =  m[0]*m[5]*m[10]  - m[0]*m[6]*m[9]   - m[4]*m[1]*m[10] + m[4]*m[2]*m[9]  + m[8]*m[1]*m[6]   - m[8]*m[2]*m[5];

    const float det = m[0]*inv[0] + m[1]*inv[4] + m[2]*inv[8] + m[3]*inv[12];
    if (pdeterminant)
        *pdeterminant = det;
    if (std::fabs(det) < 1e-12f)
        return 0;

    const float invDet = 1.0f / det;
    float* out = &pout->m[0][0];
    for (int i = 0; i < 16; ++i)
        out[i] = inv[i] * invDet;
    return pout;
}

D3DXMATRIX* WINAPI D3DXMatrixOrthoLH(D3DXMATRIX* pout, FLOAT w, FLOAT h, FLOAT zn, FLOAT zf)
{
    std::memset(pout, 0, sizeof(*pout));
    pout->m[0][0] = 2.0f / w;
    pout->m[1][1] = 2.0f / h;
    pout->m[2][2] = 1.0f / (zf - zn);
    pout->m[3][2] = zn / (zn - zf);
    pout->m[3][3] = 1.0f;
    return pout;
}

D3DXMATRIX* WINAPI D3DXMatrixLookAtLH(D3DXMATRIX* pout, const D3DXVECTOR3* peye,
                                      const D3DXVECTOR3* pat, const D3DXVECTOR3* pup)
{
    D3DXVECTOR3 zaxis = { pat->x - peye->x, pat->y - peye->y, pat->z - peye->z };
    float zlen = std::sqrt(zaxis.x*zaxis.x + zaxis.y*zaxis.y + zaxis.z*zaxis.z);
    if (zlen > 0.0f) { zaxis.x /= zlen; zaxis.y /= zlen; zaxis.z /= zlen; }

    D3DXVECTOR3 xaxis = {
        pup->y * zaxis.z - pup->z * zaxis.y,
        pup->z * zaxis.x - pup->x * zaxis.z,
        pup->x * zaxis.y - pup->y * zaxis.x
    };
    float xlen = std::sqrt(xaxis.x*xaxis.x + xaxis.y*xaxis.y + xaxis.z*xaxis.z);
    if (xlen > 0.0f) { xaxis.x /= xlen; xaxis.y /= xlen; xaxis.z /= xlen; }

    D3DXVECTOR3 yaxis = {
        zaxis.y * xaxis.z - zaxis.z * xaxis.y,
        zaxis.z * xaxis.x - zaxis.x * xaxis.z,
        zaxis.x * xaxis.y - zaxis.y * xaxis.x
    };

    pout->m[0][0] = xaxis.x; pout->m[0][1] = yaxis.x; pout->m[0][2] = zaxis.x; pout->m[0][3] = 0.0f;
    pout->m[1][0] = xaxis.y; pout->m[1][1] = yaxis.y; pout->m[1][2] = zaxis.y; pout->m[1][3] = 0.0f;
    pout->m[2][0] = xaxis.z; pout->m[2][1] = yaxis.z; pout->m[2][2] = zaxis.z; pout->m[2][3] = 0.0f;
    pout->m[3][0] = -(xaxis.x*peye->x + xaxis.y*peye->y + xaxis.z*peye->z);
    pout->m[3][1] = -(yaxis.x*peye->x + yaxis.y*peye->y + yaxis.z*peye->z);
    pout->m[3][2] = -(zaxis.x*peye->x + zaxis.y*peye->y + zaxis.z*peye->z);
    pout->m[3][3] = 1.0f;
    return pout;
}

D3DXMATRIX* WINAPI D3DXMatrixRotationZ(D3DXMATRIX* pout, FLOAT angle)
{
    const float s = std::sin(angle);
    const float c = std::cos(angle);
    std::memset(pout, 0, sizeof(*pout));
    pout->m[0][0] =  c;
    pout->m[0][1] =  s;
    pout->m[1][0] = -s;
    pout->m[1][1] =  c;
    pout->m[2][2] = 1.0f;
    pout->m[3][3] = 1.0f;
    return pout;
}

D3DXFLOAT16* WINAPI D3DXFloat32To16Array(D3DXFLOAT16* pout, const FLOAT* pin, UINT n)
{
    if (!pout || !pin)
        return pout;
    for (UINT i = 0; i < n; ++i)
        pout[i].value = float32ToHalf(pin[i]);
    return pout;
}

DWORD WINAPI D3DXGetShaderVersion(const DWORD* byte_code)
{
    return byte_code ? *byte_code : 0;
}

// --- Logging D3DX9 stubs ---

HRESULT WINAPI D3DXCreateEffect(IDirect3DDevice9*, const void*, UINT, const D3DXMACRO*,
                                ID3DXInclude*, DWORD, ID3DXEffectPool*,
                                ID3DXEffect** effect, ID3DXBuffer** compilation_errors)
{
    SHIM_LOG_ONCE("D3DXCreateEffect");
    if (effect) *effect = 0;
    if (compilation_errors) *compilation_errors = 0;
    return E_NOTIMPL;
}

HRESULT WINAPI D3DXCreateBuffer(DWORD, ID3DXBuffer** buffer)
{
    SHIM_LOG_ONCE("D3DXCreateBuffer");
    if (buffer) *buffer = 0;
    return E_NOTIMPL;
}

HRESULT WINAPI D3DXAssembleShader(const char*, UINT, const D3DXMACRO*, ID3DXInclude*,
                                  DWORD, ID3DXBuffer** shader, ID3DXBuffer** error_messages)
{
    SHIM_LOG_ONCE("D3DXAssembleShader");
    if (shader) *shader = 0;
    if (error_messages) *error_messages = 0;
    return E_NOTIMPL;
}

HRESULT WINAPI D3DXCreateTexture(IDirect3DDevice9*, UINT, UINT, UINT, DWORD, D3DFORMAT,
                                 D3DPOOL, IDirect3DTexture9** texture)
{
    SHIM_LOG_ONCE("D3DXCreateTexture");
    if (texture) *texture = 0;
    return E_NOTIMPL;
}

HRESULT WINAPI D3DXCreateTextureFromFileInMemory(IDirect3DDevice9* device, const void* data,
                                                 UINT size, IDirect3DTexture9** texture)
{
    if (texture) *texture = 0;
    if (!device || !data || !texture || size < 128)
        return E_INVALIDARG;

    D3DXIMAGE_INFO info;
    if (!parseDdsImageInfo(data, size, &info) || info.ResourceType != D3DRTYPE_TEXTURE)
    {
        SHIM_LOG_ONCE("D3DXCreateTextureFromFileInMemory (non-DDS or non-2D)");
        return E_NOTIMPL;
    }

    IDirect3DTexture9* tex = 0;
    HRESULT hr = device->CreateTexture(info.Width, info.Height, info.MipLevels, 0,
                                       info.Format, D3DPOOL_MANAGED, &tex, 0);
    if (FAILED(hr) || !tex)
        return hr;

    const unsigned char* src = static_cast<const unsigned char*>(data) + 128;
    const unsigned char* end = static_cast<const unsigned char*>(data) + size;

    uint32_t blockBytes = 0;
    uint32_t pixelBytes = 0;
    switch (info.Format)
    {
    case D3DFMT_DXT1:
        blockBytes = 8;
        break;
    case D3DFMT_DXT2:
    case D3DFMT_DXT3:
    case D3DFMT_DXT4:
    case D3DFMT_DXT5:
        blockBytes = 16;
        break;
    case D3DFMT_A8R8G8B8:
    case D3DFMT_X8R8G8B8:
    case D3DFMT_A8B8G8R8:
    case D3DFMT_X8B8G8R8:
    case D3DFMT_G16R16:
    case D3DFMT_G16R16F:
    case D3DFMT_R32F:
        pixelBytes = 4;
        break;
    case D3DFMT_R8G8B8:
        pixelBytes = 3;
        break;
    case D3DFMT_R5G6B5:
    case D3DFMT_A1R5G5B5:
    case D3DFMT_X1R5G5B5:
    case D3DFMT_A4R4G4B4:
    case D3DFMT_X4R4G4B4:
    case D3DFMT_A8L8:
    case D3DFMT_L16:
    case D3DFMT_R16F:
        pixelBytes = 2;
        break;
    case D3DFMT_A8:
    case D3DFMT_L8:
        pixelBytes = 1;
        break;
    case D3DFMT_A16B16G16R16F:
        pixelBytes = 8;
        break;
    case D3DFMT_A32B32G32R32F:
        pixelBytes = 16;
        break;
    default:
        tex->Release();
        SHIM_LOG_ONCE("D3DXCreateTextureFromFileInMemory (unsupported DDS fmt)");
        return E_NOTIMPL;
    }

    for (UINT mip = 0; mip < info.MipLevels; ++mip)
    {
        UINT w = info.Width >> mip;  if (w == 0) w = 1;
        UINT h = info.Height >> mip; if (h == 0) h = 1;
        UINT rowBytes = 0;
        UINT rows = 0;
        if (blockBytes)
        {
            UINT bw = (w + 3u) / 4u;
            UINT bh = (h + 3u) / 4u;
            rowBytes = bw * blockBytes;
            rows = bh;
        }
        else
        {
            rowBytes = w * pixelBytes;
            rows = h;
        }

        const size_t levelBytes = static_cast<size_t>(rowBytes) * rows;
        if (src + levelBytes > end)
            break;

        D3DLOCKED_RECT lr;
        std::memset(&lr, 0, sizeof(lr));
        if (SUCCEEDED(tex->LockRect(mip, &lr, 0, 0)) && lr.pBits)
        {
            unsigned char* dst = static_cast<unsigned char*>(lr.pBits);
            for (UINT r = 0; r < rows; ++r)
            {
                std::memcpy(dst + static_cast<size_t>(r) * lr.Pitch,
                            src + static_cast<size_t>(r) * rowBytes,
                            rowBytes);
            }
            tex->UnlockRect(mip);
        }
        src += levelBytes;
    }

    *texture = tex;
    return S_OK;
}

HRESULT WINAPI D3DXGetImageInfoFromFileInMemory(const void* data, UINT size, D3DXIMAGE_INFO* info)
{
    if (parseDdsImageInfo(data, size, info))
        return S_OK;
    SHIM_LOG_ONCE("D3DXGetImageInfoFromFileInMemory (non-DDS)");
    return E_NOTIMPL;
}

HRESULT WINAPI D3DXLoadSurfaceFromMemory(IDirect3DSurface9*, const PALETTEENTRY*, const RECT*,
                                         const void*, D3DFORMAT, UINT, const PALETTEENTRY*,
                                         const RECT*, DWORD, D3DCOLOR)
{
    SHIM_LOG_ONCE("D3DXLoadSurfaceFromMemory");
    return E_NOTIMPL;
}

HRESULT WINAPI D3DXLoadSurfaceFromSurface(IDirect3DSurface9*, const PALETTEENTRY*, const RECT*,
                                          IDirect3DSurface9*, const PALETTEENTRY*, const RECT*,
                                          DWORD, D3DCOLOR)
{
    SHIM_LOG_ONCE("D3DXLoadSurfaceFromSurface");
    return E_NOTIMPL;
}

HRESULT WINAPI D3DXFilterTexture(IDirect3DBaseTexture9*, const PALETTEENTRY*, UINT, DWORD)
{
    SHIM_LOG_ONCE("D3DXFilterTexture");
    return E_NOTIMPL;
}

HRESULT WINAPI D3DXFillTexture(IDirect3DTexture9*, LPD3DXFILL2D, void*)
{
    SHIM_LOG_ONCE("D3DXFillTexture");
    return E_NOTIMPL;
}

HRESULT WINAPI D3DXSaveSurfaceToFileA(const char*, D3DXIMAGE_FILEFORMAT, IDirect3DSurface9*,
                                      const PALETTEENTRY*, const RECT*)
{
    SHIM_LOG_ONCE("D3DXSaveSurfaceToFileA");
    return E_NOTIMPL;
}

HRESULT WINAPI D3DXSaveTextureToFileA(const char*, D3DXIMAGE_FILEFORMAT, IDirect3DBaseTexture9*,
                                      const PALETTEENTRY*)
{
    SHIM_LOG_ONCE("D3DXSaveTextureToFileA");
    return E_NOTIMPL;
}

HRESULT WINAPI D3DXCreateMeshFVF(DWORD, DWORD, DWORD, DWORD, IDirect3DDevice9*, ID3DXMesh** mesh)
{
    SHIM_LOG_ONCE("D3DXCreateMeshFVF");
    if (mesh) *mesh = 0;
    return E_NOTIMPL;
}

HRESULT WINAPI D3DXCreateRenderToSurface(IDirect3DDevice9*, UINT, UINT, D3DFORMAT, WINBOOL,
                                         D3DFORMAT, ID3DXRenderToSurface** rts)
{
    SHIM_LOG_ONCE("D3DXCreateRenderToSurface");
    if (rts) *rts = 0;
    return E_NOTIMPL;
}

HRESULT WINAPI D3DXCreateBox(IDirect3DDevice9*, float, float, float, ID3DXMesh** mesh, ID3DXBuffer** adj)
{
    SHIM_LOG_ONCE("D3DXCreateBox");
    if (mesh) *mesh = 0;
    if (adj) *adj = 0;
    return E_NOTIMPL;
}

HRESULT WINAPI D3DXCreateSphere(IDirect3DDevice9*, float, UINT, UINT, ID3DXMesh** mesh, ID3DXBuffer** adj)
{
    SHIM_LOG_ONCE("D3DXCreateSphere");
    if (mesh) *mesh = 0;
    if (adj) *adj = 0;
    return E_NOTIMPL;
}

HRESULT WINAPI D3DXCreateCylinder(IDirect3DDevice9*, float, float, float, UINT, UINT,
                                  ID3DXMesh** mesh, ID3DXBuffer** adj)
{
    SHIM_LOG_ONCE("D3DXCreateCylinder");
    if (mesh) *mesh = 0;
    if (adj) *adj = 0;
    return E_NOTIMPL;
}

HRESULT WINAPI D3DXComputeBoundingBox(const D3DXVECTOR3*, DWORD, DWORD, D3DXVECTOR3*, D3DXVECTOR3*)
{
    SHIM_LOG_ONCE("D3DXComputeBoundingBox");
    return E_NOTIMPL;
}

HRESULT WINAPI D3DXComputeBoundingSphere(const D3DXVECTOR3*, DWORD, DWORD, D3DXVECTOR3*, FLOAT*)
{
    SHIM_LOG_ONCE("D3DXComputeBoundingSphere");
    return E_NOTIMPL;
}

// --- Bink stubs (renddx9abi::Bink.h declares them extern "C") ---

renddx9abi::HBINK __stdcall BinkOpen(const char*, unsigned int)
{
    SHIM_LOG_ONCE("BinkOpen");
    return 0;
}

void __stdcall BinkClose(renddx9abi::HBINK) { SHIM_LOG_ONCE("BinkClose"); }
int __stdcall BinkWait(renddx9abi::HBINK) { SHIM_LOG_ONCE("BinkWait"); return 0; }
int __stdcall BinkDoFrame(renddx9abi::HBINK) { SHIM_LOG_ONCE("BinkDoFrame"); return 0; }
void __stdcall BinkNextFrame(renddx9abi::HBINK) { SHIM_LOG_ONCE("BinkNextFrame"); }
void __stdcall BinkCopyToBuffer(renddx9abi::HBINK, void*, int, unsigned int, unsigned int, unsigned int, unsigned int)
{
    SHIM_LOG_ONCE("BinkCopyToBuffer");
}
void __stdcall BinkGetSummary(renddx9abi::HBINK, renddx9abi::BINKSUMMARY* sum)
{
    SHIM_LOG_ONCE("BinkGetSummary");
    if (sum) std::memset(sum, 0, sizeof(*sum));
}
void __stdcall BinkPause(renddx9abi::HBINK, int) { SHIM_LOG_ONCE("BinkPause"); }
int __stdcall BinkSetSoundSystem(void*, unsigned int) { SHIM_LOG_ONCE("BinkSetSoundSystem"); return 0; }
void* __stdcall BinkOpenDirectSound(unsigned int) { SHIM_LOG_ONCE("BinkOpenDirectSound"); return 0; }

} // extern "C"

// --- TextureAtlasBuilder stubs ---

namespace textureatlas {

ITextureAtlasConfiguration* __fastcall ITextureAtlasConfiguration::create()
{
    SHIM_LOG_ONCE("ITextureAtlasConfiguration::create");
    return 0;
}

ITextureAtlas* __fastcall ITextureAtlas::create(IDirect3DDevice9*)
{
    SHIM_LOG_ONCE("ITextureAtlas::create");
    return 0;
}

} // namespace textureatlas

#endif // !_WIN32
