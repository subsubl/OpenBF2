// [INFERRED] local ABI header; no Novint implementation is reconstructed here.
// Narrow declarations from BF2.exe's NovintHFX imports and its call-site layouts.
// See IO/Input/FALCON_DEVICE_STATUS.md. The matching stock DLL supplies all bodies.
#ifndef EXTERNAL_NOVINTHFX_ABI_H
#define EXTERNAL_NOVINTHFX_ABI_H
#ifdef _WIN32
#include <windows.h>
namespace NovintHFX {
struct ApplicationData {
    struct mouse_settings {
        __declspec(dllimport) mouse_settings();
    private:
        // Opaque SDK state, 28-byte stack extent at BF2.exe 0x6A4EF0.
        // Its own SDK constructor owns every field; no fabricated initialization.
        alignas(4) unsigned char m_sdkState[28];
    };
    HWND window; // [INFERRED] name; HWND at byte 0, 0x6A4F23.
    mouse_settings mouse;
};
class Device {
public:
    __declspec(dllimport) void InputUpdate();
    __declspec(dllimport) void GetButtonData(int*, int*, int*) const;
    __declspec(dllimport) void GetToolPosition(double* const) const;
private:
    Device(); // Opaque DLL-owned instance; never allocate from this declaration.
};
class HapticsSystem {
public:
    __declspec(dllimport) bool AttachApplication(ApplicationData&);
    __declspec(dllimport) void RecountConnectedDevices();
    __declspec(dllimport) int ConnectedDeviceCount() const;
    __declspec(dllimport) bool RunDevice(Device**, int);
    __declspec(dllimport) void StartMouse(Device*);
    __declspec(dllimport) bool StopRunningDevice(Device**);
    __declspec(dllimport) int InputUpdate();
private:
    HapticsSystem(); // Opaque DLL-owned instance; never allocate or copy.
};
}
// PE IAT 0x87F788: a single IAT load supplies this, i.e. the exported object's
// address. This is neither a pointer variable nor a callable Haptics() function.
extern "C" __declspec(dllimport) NovintHFX::HapticsSystem Haptics;
#if defined(_M_IX86) || defined(__i386__)
static_assert(sizeof(NovintHFX::ApplicationData::mouse_settings) == 28, "SDK ABI");
static_assert(sizeof(NovintHFX::ApplicationData) == 32, "x86 SDK ABI");
#endif
#else
namespace NovintHFX {
struct ApplicationData {
    struct mouse_settings { mouse_settings() {} };
    void* window = nullptr;
    mouse_settings mouse;
};
class Device {
public:
    void InputUpdate() {}
    void GetButtonData(int*, int*, int*) const {}
    void GetToolPosition(double* const) const {}
};
class HapticsSystem {
public:
    bool AttachApplication(ApplicationData&) { return false; }
    void RecountConnectedDevices() {}
    int ConnectedDeviceCount() const { return 0; }
    bool RunDevice(Device**, int) { return false; }
    void StartMouse(Device*) {}
    bool StopRunningDevice(Device**) { return false; }
    int InputUpdate() { return 0; }
};
}
#endif
#endif
