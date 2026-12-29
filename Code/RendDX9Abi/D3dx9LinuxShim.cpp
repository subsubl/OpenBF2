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

HRESULT WINAPI D3DXCreateTextureFromFileInMemory(IDirect3DDevice9*, const void*, UINT,
                                                 IDirect3DTexture9** texture)
{
    SHIM_LOG_ONCE("D3DXCreateTextureFromFileInMemory");
    if (texture) *texture = 0;
    return E_NOTIMPL;
}

HRESULT WINAPI D3DXGetImageInfoFromFileInMemory(const void*, UINT, D3DXIMAGE_INFO*)
{
    SHIM_LOG_ONCE("D3DXGetImageInfoFromFileInMemory");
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
