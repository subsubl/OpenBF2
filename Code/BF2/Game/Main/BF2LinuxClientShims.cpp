// Native 64-bit Linux client link shims (Path A, bf2_linux_client only).
// Windows x86 (bf2_client) and dedicated server targets never compile this file.
#include "../../Core/BuildConfig.h"
#if !DEDICATED && !defined(_WIN32)

#include "../../Core/Ids.h"
#include "../../IO/Input/Input.h"
#include "../../IO/Input/KeyboardDevice.h"
#include "../../IO/Input/MouseDevice.h"
#include "../../IO/Input/GameControllerDevice.h"
#include "../../Game/MatchMaking/Client/CdKeyStore.h"
#include "../../External/BFMeme/Object.h"
#include "../../External/BFMeme/TypeDescriptor.h"
#include <SDL.h>
#include <cstring>
#include <string>

namespace BF2VoipServer {
class CBF2VoipServer {
public:
    CBF2VoipServer();
    ~CBF2VoipServer();
    void CreateInstance(unsigned int, std::string, int&);
    void Initialize(bool);
    void Shutdown();
    void Update();
};
CBF2VoipServer::CBF2VoipServer() {}
CBF2VoipServer::~CBF2VoipServer() {}
void CBF2VoipServer::CreateInstance(unsigned int, std::string, int&) {}
void CBF2VoipServer::Initialize(bool) {}
void CBF2VoipServer::Shutdown() {}
void CBF2VoipServer::Update() {}
}

namespace dice { namespace hfe {

std::string getRegistryCdKey(std::string) { return std::string(); }
std::string translateCdKey(const std::string& storedKey) { return storedKey; }
std::string getExpansionProductName(std::string) { return std::string(); }
int getExpansionGameId(std::string) { return -1; }

void* modInfo_vslot0x30(IBase*, const std::string&) { return nullptr; }
int unresolvedGlobalA33C08_vslot0x18() { return 0; }

namespace ai {
class IAIEventCourier;
struct Vec2 { float x, y; };
}
namespace Math { struct Vec2 { float x, y; }; }
namespace ai {
void dispatchArtilleryRequest(IAIEventCourier*, int, Math::Vec2) {}
}

namespace io { class IStream; }
namespace world {
class AreaObject { public: void handleFrameUpdate(float); };
void AreaObject::handleFrameUpdate(float) {}
class BundleTemplate { public: struct TemplateInfo; };
class EffectBundleTemplate {
public:
    bool makeMemberScript(const BundleTemplate::TemplateInfo*, dice::hfe::io::IStream*);
};
bool EffectBundleTemplate::makeMemberScript(const BundleTemplate::TemplateInfo*, dice::hfe::io::IStream*) { return false; }
class ObjectPriorityCalculator { public: void update(); };
void ObjectPriorityCalculator::update() {}
}

namespace io {

// Minimal SDL2-backed KeyboardDevice for Path A Linux client
KeyboardDevice::KeyboardDevice()
    : m_refCount(1), m_mode(static_cast<InputDeviceMode>(0)), m_device(nullptr), m_directInput(nullptr), m_active(false)
{
    std::memset(m_keys, 0, sizeof(m_keys));
    std::memset(m_previousKeys, 0, sizeof(m_previousKeys));
}
KeyboardDevice::~KeyboardDevice() {}
void KeyboardDevice::addRef() { ++m_refCount; }
int KeyboardDevice::getRef() { return m_refCount; }
int KeyboardDevice::release() { const int r = --m_refCount; if (!r) delete this; return r; }
void* KeyboardDevice::queryInterface(unsigned int iid) const
{
    return (iid == IID_IBase || iid == IID_IInputDevice || iid == IID_IKeyboardDevice)
        ? const_cast<KeyboardDevice*>(this) : nullptr;
}
InputDeviceTypes KeyboardDevice::getType() const { return IDTKeyboard; }
bool KeyboardDevice::setCooperativeMode(InputDeviceMode mode) { m_mode = mode; return true; }
InputDeviceMode KeyboardDevice::getCooperativeMode() const { return m_mode; }
bool KeyboardDevice::activate() { m_active = true; return true; }
bool KeyboardDevice::deActivate() { m_active = false; return true; }
bool KeyboardDevice::isActive() const { return m_active; }
void KeyboardDevice::update(float)
{
    std::memcpy(m_previousKeys, m_keys, sizeof(m_keys));
    SDL_PumpEvents();
    int numKeys = 0;
    const Uint8* state = SDL_GetKeyboardState(&numKeys);
    std::memset(m_keys, 0, sizeof(m_keys));
    if (state) {
        if (SDL_SCANCODE_ESCAPE < numKeys && state[SDL_SCANCODE_ESCAPE]) m_keys[1] = 0x80;
        if (SDL_SCANCODE_RETURN < numKeys && state[SDL_SCANCODE_RETURN]) m_keys[28] = 0x80;
        if (SDL_SCANCODE_SPACE < numKeys && state[SDL_SCANCODE_SPACE]) m_keys[57] = 0x80;
        if (SDL_SCANCODE_W < numKeys && state[SDL_SCANCODE_W]) m_keys[17] = 0x80;
        if (SDL_SCANCODE_A < numKeys && state[SDL_SCANCODE_A]) m_keys[30] = 0x80;
        if (SDL_SCANCODE_S < numKeys && state[SDL_SCANCODE_S]) m_keys[31] = 0x80;
        if (SDL_SCANCODE_D < numKeys && state[SDL_SCANCODE_D]) m_keys[32] = 0x80;
    }
}
bool KeyboardDevice::getNextInput(InputDeviceAxes&, InputDeviceButtons&, InputDeviceKeys&, bool&) { return false; }
bool KeyboardDevice::keyDown(InputDeviceKeys key) const
{
    const int k = static_cast<int>(key);
    return (k >= 0 && k < 256) && (m_keys[k] != 0);
}
bool KeyboardDevice::keyPressed(InputDeviceKeys key) const
{
    const int k = static_cast<int>(key);
    return (k >= 0 && k < 256) && (m_keys[k] != 0 && m_previousKeys[k] == 0);
}
bool KeyboardDevice::keyReleased(InputDeviceKeys key) const
{
    const int k = static_cast<int>(key);
    return (k >= 0 && k < 256) && (m_keys[k] == 0 && m_previousKeys[k] != 0);
}
std::wstring KeyboardDevice::getKeyName(InputDeviceKeys) const { return std::wstring(); }
bool KeyboardDevice::init() { m_active = true; return true; }
bool KeyboardDevice::setCooperativeModeForWindow(HWND, InputDeviceMode mode) { m_mode = mode; return true; }
bool KeyboardDevice::initDirectInput() { return true; }
void KeyboardDevice::updateCurrentState(float dt) { update(dt); }

// Minimal SDL2-backed MouseDevice for Path A Linux client
MouseDevice::MouseDevice()
    : m_refCount(1), m_mode(static_cast<InputDeviceMode>(0)), m_numButtons(3), m_buttons(0), m_previousButtons(0),
      m_numAxes(3), m_active(false), m_pollTime(0), m_sampleTime(0),
      m_device(nullptr), m_directInput(nullptr),
      m_field0f0(0), m_field0f4(0), m_field0f8(0), m_field0fc(false), m_lastSequence(0)
{
    std::memset(m_axes, 0, sizeof(m_axes));
    std::memset(m_axisArmed, 0, sizeof(m_axisArmed));
    for (int i = 0; i < 4; ++i) { m_axisScale[i] = 1.0f; m_invertAxis[i] = false; }
    std::memset(m_buttonLatency, 0, sizeof(m_buttonLatency));
}
MouseDevice::~MouseDevice() {}
void MouseDevice::addRef() { ++m_refCount; }
int MouseDevice::getRef() { return m_refCount; }
int MouseDevice::release() { const int r = --m_refCount; if (!r) delete this; return r; }
void* MouseDevice::queryInterface(unsigned int iid) const
{
    return (iid == IID_IBase || iid == IID_IInputDevice || iid == IID_IAdvancedInputDevice)
        ? const_cast<MouseDevice*>(this) : nullptr;
}
InputDeviceTypes MouseDevice::getType() const { return IDTMouse; }
bool MouseDevice::setCooperativeMode(InputDeviceMode mode) { m_mode = mode; return true; }
InputDeviceMode MouseDevice::getCooperativeMode() const { return m_mode; }
bool MouseDevice::activate() { m_active = true; return true; }
bool MouseDevice::deActivate() { m_active = false; return true; }
extern IBase* controlMapManager;

namespace {
int s_peakDx = 0;
int s_peakDy = 0;
}

void MouseDevice::update(float deltaTime)
{
    int dx = 0, dy = 0;
    const Uint32 btn = SDL_GetRelativeMouseState(&dx, &dy);
    m_field0f0 += dx;
    m_field0f4 += dy;
    s_peakDx += dx;
    s_peakDy += dy;
    m_field0f8 = static_cast<int>(btn);
    if (deltaTime > 0.0f)
        updateSamples(deltaTime);
}
bool MouseDevice::isActive() const { return m_active; }
bool MouseDevice::getNextInput(InputDeviceAxes&, InputDeviceButtons&, InputDeviceKeys&, bool&) { return false; }
int MouseDevice::getNumAxes() const { return m_numAxes; }
float MouseDevice::readAxis(InputDeviceAxes axis, bool) const
{
    const int a = static_cast<int>(axis);
    return (a >= 0 && a < 4) ? m_axes[a] : 0.0f;
}
void MouseDevice::setInvertAxis(InputDeviceAxes axis, bool inv)
{ const int a = static_cast<int>(axis); if (a >= 0 && a < 4) m_invertAxis[a] = inv; }
bool MouseDevice::getInvertAxis(InputDeviceAxes axis) const
{ const int a = static_cast<int>(axis); return (a >= 0 && a < 4) ? m_invertAxis[a] : false; }
void MouseDevice::setAxisScale(InputDeviceAxes axis, float scale)
{ const int a = static_cast<int>(axis); if (a >= 0 && a < 4) m_axisScale[a] = scale; }
float MouseDevice::getAxisScale(InputDeviceAxes axis) const
{ const int a = static_cast<int>(axis); return (a >= 0 && a < 4) ? m_axisScale[a] : 1.0f; }
void MouseDevice::setAxisAdd(InputDeviceAxes, float) {}
float MouseDevice::getAxisAdd(InputDeviceAxes) const { return 0.0f; }
int MouseDevice::getNumButtons() const { return static_cast<int>(m_numButtons); }
bool MouseDevice::buttonDown(InputDeviceButtons b) const { return (m_buttons & static_cast<unsigned int>(b)) != 0; }
bool MouseDevice::buttonPressed(InputDeviceButtons b) const
{ const unsigned int mask = static_cast<unsigned int>(b); return ((m_buttons & mask) != 0) && ((m_previousButtons & mask) == 0); }
bool MouseDevice::buttonReleased(InputDeviceButtons b) const
{ const unsigned int mask = static_cast<unsigned int>(b); return ((m_buttons & mask) == 0) && ((m_previousButtons & mask) != 0); }
float MouseDevice::buttonPressedSampleLatency(InputDeviceButtons) const { return 0.0f; }
void MouseDevice::peakXYAxis(float& x, float& y)
{
    int dx = 0, dy = 0;
    SDL_GetRelativeMouseState(&dx, &dy);
    x = static_cast<float>(s_peakDx + dx);
    y = static_cast<float>(s_peakDy + dy);
    s_peakDx = 0;
    s_peakDy = 0;
    float sx = 0.05f, sy = 0.05f;
    if (controlMapManager)
    {
        IControlMap* map = static_cast<IControlMapManager*>(controlMapManager)->getActive();
        if (map)
        {
            const float ax = map->getAxisScale(static_cast<InputDeviceAxes>(0));
            const float ay = map->getAxisScale(static_cast<InputDeviceAxes>(1));
            const float sens = map->getMouseSensitivity();
            if (ax != 0.0f && sens != 0.0f) sx = ax * sens;
            if (ay != 0.0f && sens != 0.0f) sy = ay * sens;
            if (map->getInvertMouse())
                sy = -sy;
        }
    }
    static const float s_sdlScale = []() {
        if (const char* v = std::getenv("BF2_MOUSE_SCALE"))
        {
            const float f = static_cast<float>(std::atof(v));
            if (f > 0.0f) return f;
        }
        return 1.0f; // Soldier camera angles are in degrees: 0.03 * 5.0 = 0.15 deg/px (retail BF2)
    }();
    x *= sx * s_sdlScale;
    y *= sy * s_sdlScale;
    static int s_pLog = 0;
    if (std::getenv("BF2_DEV_DIAG") && (x != 0.0f || y != 0.0f) && ++s_pLog <= 15)
        std::fprintf(stderr, "[DIAG-MOUSE] peakXY raw=(%.1f,%.1f) scale=(%.4f,%.4f)*%.4f -> (%.4f,%.4f)\n",
                     (x / (sx * s_sdlScale)), (y / (sy * s_sdlScale)), sx, sy, s_sdlScale, x, y);
}
bool MouseDevice::init() { m_active = true; return true; }
bool MouseDevice::setCooperativeModeForWindow(HWND, InputDeviceMode mode) { m_mode = mode; return true; }
bool MouseDevice::initDirectInput() { return true; }
void MouseDevice::updateSamples(float)
{
    m_previousButtons = m_buttons;
    m_axes[0] = static_cast<float>(m_field0f0);
    m_axes[1] = static_cast<float>(m_field0f4);
    m_axes[2] = 0.0f;
    m_field0f0 = 0;
    m_field0f4 = 0;
    // Match retail MouseDevice::peakXYAxis (dwSequence > m_lastSequence): once updateSamples
    // consumes a sample for the sim tick, peakXYAxis must not replay the same delta.
    s_peakDx = 0;
    s_peakDy = 0;
    const Uint32 btn = static_cast<Uint32>(m_field0f8);
    m_buttons = 0;
    if (btn & SDL_BUTTON(SDL_BUTTON_LEFT))   m_buttons |= 1u;
    if (btn & SDL_BUTTON(SDL_BUTTON_RIGHT))  m_buttons |= 2u;
    if (btn & SDL_BUTTON(SDL_BUTTON_MIDDLE)) m_buttons |= 4u;
    if (controlMapManager)
    {
        IControlMap* map = static_cast<IControlMapManager*>(controlMapManager)->getActive();
        if (map)
        {
            static const float s_sdlScale = []() {
                if (const char* v = std::getenv("BF2_MOUSE_SCALE"))
                {
                    const float f = static_cast<float>(std::atof(v));
                    if (f > 0.0f) return f;
                }
                return 1.0f;
            }();
            for (int i = 0; i < 4; ++i)
            {
                const float s = map->getAxisScale(static_cast<InputDeviceAxes>(i));
                if (s != 0.0f)
                    m_axes[i] = s * s_sdlScale * m_axes[i];
            }
        }
    }
}

// Minimal GameControllerDevice stub for Path A Linux client
GameControllerDevice::GameControllerDevice()
    : m_refCount(1), m_mode(static_cast<InputDeviceMode>(0)), m_numButtons(0), m_buttons(0), m_previousButtons(0),
      m_numAxes(0), m_active(false), m_device(nullptr), m_directInput(nullptr) {}
GameControllerDevice::~GameControllerDevice() {}
void GameControllerDevice::addRef() { ++m_refCount; }
int GameControllerDevice::getRef() { return m_refCount; }
int GameControllerDevice::release() { const int r = --m_refCount; if (!r) delete this; return r; }
void* GameControllerDevice::queryInterface(unsigned int) const { return nullptr; }
InputDeviceTypes GameControllerDevice::getType() const { return static_cast<InputDeviceTypes>(2); }
bool GameControllerDevice::setCooperativeMode(InputDeviceMode mode) { m_mode = mode; return true; }
InputDeviceMode GameControllerDevice::getCooperativeMode() const { return m_mode; }
bool GameControllerDevice::activate() { return false; }
bool GameControllerDevice::deActivate() { return true; }
void GameControllerDevice::update(float) {}
bool GameControllerDevice::isActive() const { return false; }
bool GameControllerDevice::getNextInput(InputDeviceAxes&, InputDeviceButtons&, InputDeviceKeys&, bool&) { return false; }
int GameControllerDevice::getNumAxes() const { return 0; }
float GameControllerDevice::readAxis(InputDeviceAxes, bool) const { return 0.0f; }
void GameControllerDevice::setInvertAxis(InputDeviceAxes, bool) {}
bool GameControllerDevice::getInvertAxis(InputDeviceAxes) const { return false; }
void GameControllerDevice::setAxisScale(InputDeviceAxes, float) {}
float GameControllerDevice::getAxisScale(InputDeviceAxes) const { return 1.0f; }
void GameControllerDevice::setAxisAdd(InputDeviceAxes, float) {}
float GameControllerDevice::getAxisAdd(InputDeviceAxes) const { return 0.0f; }
int GameControllerDevice::getNumButtons() const { return 0; }
bool GameControllerDevice::buttonDown(InputDeviceButtons) const { return false; }
bool GameControllerDevice::buttonPressed(InputDeviceButtons) const { return false; }
bool GameControllerDevice::buttonReleased(InputDeviceButtons) const { return false; }
float GameControllerDevice::buttonPressedSampleLatency(InputDeviceButtons) const { return 0.0f; }
void GameControllerDevice::peakXYAxis(float& x, float& y) { x = 0.0f; y = 0.0f; }
int GameControllerDevice::getNumPOVs() const { return 0; }
int GameControllerDevice::readPOV(InputDevicePOVs) const { return -1; }
bool GameControllerDevice::slot_0x70() const { return false; }
int GameControllerDevice::getDeviceIndex() const { return 0; }
bool GameControllerDevice::init(int) { return false; }

} // namespace io
} // namespace hfe

namespace meme {
TypeDescriptor* getTreeClassType() { return nullptr; }
void releaseListBoxCellResource(hfe::IBase*, int) {}
class IStream { public: TypeDescriptor* getType(); };
class OStream { public: TypeDescriptor* getType(); };
class ClassIStream { public: TypeDescriptor* getType(); };
class MovePointer { public: static TypeDescriptor* getClassType(); };
TypeDescriptor* IStream::getType() { return nullptr; }
TypeDescriptor* OStream::getType() { return nullptr; }
TypeDescriptor* ClassIStream::getType() { return nullptr; }
TypeDescriptor* MovePointer::getClassType() { return nullptr; }
}

} // namespace dice
#endif
