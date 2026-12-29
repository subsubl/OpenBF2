// Renderer scene begin/end, presentation and per-frame statistics.

#ifdef BF2_IMAGE_RENDDX9

#include "../../RendDX9Abi/HfeAbi.h"
#include "../../RendDX9Abi/ModuleCommon.h"
#include "../../RendDX9Abi/BfMemory.h"
#include "../../RendDX9Abi/Frontier.h"
#include "RendDX9Base.h"

#include <cstring>

namespace dice {
namespace hfe {
namespace dx9rend {

extern void* g_rendererBase;    // dword_1023B970 - RendDX9Init.cpp
extern void* g_stateManager;    // dword_1023B984 - StateManager.cpp
IDirect3DSwapChain9* primarySwapChain(); // RendDX9Init.cpp
void flushRenderTargetsSeam();  // StateManager.cpp - sub_10026240, run before a Clear

namespace {

inline unsigned char* base() { return static_cast<unsigned char*>(g_rendererBase); }
inline RendDX9Base* rb() { return reinterpret_cast<RendDX9Base*>(g_rendererBase); }
inline IDirect3DDevice9* device()
{
    return rb()->device;
}
inline IDirect3DSwapChain9* activeSwapChain(unsigned char* b)
{
#if defined(_M_IX86) || defined(__i386__)
    IDirect3DSwapChain9** chains = *reinterpret_cast<IDirect3DSwapChain9***>(b + 228);
    return chains[*reinterpret_cast<unsigned int*>(b + 240)];
#else
    (void)b;
    return primarySwapChain();
#endif
}


// Accumulates a 41-word frame-stat row into its peak/total row.
void statsAccumulate(unsigned int* dst, const unsigned int* src)
{
    for (int i = 0; i < 41; ++i)
        dst[i] += src[i];
}

// sub_1000D390 - roll the stats a frame forward: bump the frame counter, fold the current row into
// the totals, publish it as last-frame, and clear the working rows.
void statsBeginFrame()
{
    unsigned char* stats = reinterpret_cast<RendDX9Base*>(base())->renderStatsBase();
    ++*reinterpret_cast<unsigned int*>(stats + 24);
    unsigned int* current = reinterpret_cast<unsigned int*>(stats + 95 * 4);
    statsAccumulate(reinterpret_cast<unsigned int*>(stats + 13 * 4), current);
    ::memcpy(stats + 54 * 4, current, 0xA4);
    ::memset(current, 0, 0xA4);
    ::memset(stats + 136 * 4, 0, 0x64);
    ::memset(stats + 4, 0, 16);
}

} // anonymous namespace

// Published for LightmapGeneration.cpp, whose trace rolls the statistics once per batch on the
// block IRenderer::getRenderStats answers.
void rendererStatsBeginFrame()
{
    statsBeginFrame();
}

// sub_1000D360 - swap the counters-enabled byte, returning the old value. renderFrame brackets the
// AI overlay event with it so those draws stay out of the frame's counters.
unsigned char statsSwapEnabled(unsigned char value)
{
    unsigned char* flag = reinterpret_cast<RendDX9Base*>(base())->renderStatsBase() + 644;
    const unsigned char old = *flag;
    *flag = value;
    return old;
}


// Presents the active swap chain. Mode 3 only marks it presented; mode 2 uses default flags.
// Device loss and driver errors attempt restoration but still fail this frame; only
// device loss clears in-scene state. Retry policy depends on the HRESULT and spin flag.
// [CHOSEN, not recovered] Unknown errors log the HRESULT rather than a DXErr description.

bool rendererPresent(unsigned int mode)
{
    unsigned char* b = base();
    RendDX9Base* r = rb();
    if (r->framePresented)
        return false;
    if (mode == 3)
    {
        r->framePresented = 1;
        return true;
    }
    if (mode == 2)
        mode = r->presentAsync;

    IDirect3DSwapChain9* chain = activeSwapChain(b);

    HRESULT hr = chain->Present(0, 0, 0, 0, mode);
    while (hr)
    {
        if (hr == static_cast<HRESULT>(0x88760868))            // D3DERR_DEVICELOST
        {
            r->inScene = 0;                                     // 0x10005C55, then falls through
            handleLostDevice(b);                                // result discarded
            return false;
        }
        if (hr == static_cast<HRESULT>(0x88760827))            // D3DERR_DRIVERINTERNALERROR
        {
            handleLostDevice(b);
            return false;
        }
        if (hr == static_cast<HRESULT>(0x8876021C))            // D3DERR_WASSTILLDRAWING
        {
            if (!r->presentSpinIfBusy)
                return false;
        }
        else if (hr != static_cast<HRESULT>(0x8876086C)        // D3DERR_INVALIDCALL
              && hr != static_cast<HRESULT>(0x8876017C)        // D3DERR_OUTOFVIDEOMEMORY
              && hr != static_cast<HRESULT>(0x8007000E))       // E_OUTOFMEMORY
        {
            ::renddx9abi::logf("RendDX9Draw.cpp:200 Present returned unknown error.  hr=0x%08X",
                               static_cast<unsigned int>(hr));
        }
        chain  = activeSwapChain(b);
        hr = chain->Present(0, 0, 0, 0, mode);
        if (!hr)
            break;
    }

    r->framePresented = 1;
    return true;
}


// Begins a frame, rolls statistics, and optionally clears color/depth/stencil.
// A null clearRgb selects base defaults, currently black from zero-initialized storage.

bool rendererBeginScene(const unsigned int* clearRgb, bool doClear)
{
    unsigned char* b = base();
    RendDX9Base* r = rb();
    if (!r->framePresented)
    {
        if (!rendererPresent(2))
            return false;
        r->framePresented = 1;
    }

    statsBeginFrame();

    if (device()->BeginScene() < 0)
    {
        ::renddx9abi::logf("RendDX9Draw.cpp:86 Failed to begin scene");
        return false;
    }
#if defined(_M_IX86) || defined(__i386__)
    ++*reinterpret_cast<unsigned int*>(b + 260);
#else
    (void)b;
#endif

    if (doClear)
    {
        unsigned int colour;
        if (clearRgb)
            colour = (clearRgb[2] & 0xFF)
                   | ((clearRgb[1] & 0xFF) << 8)
                   | ((clearRgb[0] & 0xFF) << 16);
        else
            colour = 0;
#if defined(_M_IX86) || defined(__i386__)
        if (!clearRgb)
            colour = (*reinterpret_cast<unsigned int*>(b + 920) & 0xFF)
                   | (static_cast<unsigned int>(b[916]) << 8)
                   | (static_cast<unsigned int>(b[912]) << 16);
#endif
        flushRenderTargetsSeam();
        device()->Clear(0, 0, 7, colour, 1.0f, 0);
    }

    r->inScene = 1;
    return true;
}


// Ends the scene, clears frame flags and handles pending screenshot capture.

extern void* g_endSceneOverlayHook;   // dword_10247C58 - never published on the recovered paths
void* g_endSceneOverlayHook = 0;

bool rendererEndScene()
{
    RendDX9Base* r = rb();
    if (!r->inScene)
        return false;

    if (g_endSceneOverlayHook)
    {
        typedef void (__fastcall* HookFn)(void*, void*);
        reinterpret_cast<HookFn>((*static_cast<void***>(g_endSceneOverlayHook))[6])(
            g_endSceneOverlayHook, 0);
    }

    if (device()->EndScene() < 0)
    {
        ::renddx9abi::logf("RendDX9Draw.cpp:130 Failed to end scene: FrameInProgress %u",
                           static_cast<unsigned int>(r->inScene));
        return false;
    }

#if defined(_M_IX86) || defined(__i386__)
    unsigned char* b = base();
    const bool wantReset = b[1000] != 0;
#else
    const bool wantReset = false;
#endif
    r->framePresented = 0;
    r->inScene = 0;
    if (wantReset)
    {
#if defined(_M_IX86) || defined(__i386__)
        // sub_10005200 - the screenshot capture (see the corrected note above). Unwritten; only a
        // screenshot request (0x10004F89) sets base+0x3E8.
        RD9_FRONTIER_AT("dice::hfe::dx9rend::RendDX9 - the screenshot capture "
                        "(sub_10005200)", b, 0xCC);
        b[1000] = 0;
#endif
    }
    return true;
}

} // namespace dx9rend
} // namespace hfe
} // namespace dice

#endif // BF2_IMAGE_RENDDX9
