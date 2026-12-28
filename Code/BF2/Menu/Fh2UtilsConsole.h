// Native fh2utils.* console command bindings for Forgotten Hope 2 mod support.
#ifndef MENU_FH2UTILSCONSOLE_H
#define MENU_FH2UTILSCONSOLE_H
#include "../Core/BuildConfig.h"
#if !DEDICATED
#include <string>
namespace dice { namespace hfe { namespace hud {

struct Fh2Color {
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    float a = 1.0f;
};

void registerFh2UtilsConsoleObjects();
void unregisterFh2UtilsConsoleObjects();

// Accessors for Phase 3 wiring (changeColor / minimap config / etc.).
bool fh2UtilsGetColor(const std::string& name, Fh2Color& out);
bool fh2UtilsGetDisableMinimapFrame();
bool fh2UtilsGetRoundMinimapMask();
bool fh2UtilsGetHideTicketsInRoundWonText();
float fh2UtilsGetMinimapRotationSpeed();
float fh2UtilsGetMinimapInterpolationSpeed();
float fh2UtilsGetWeaponScrollMenuDelay();
bool fh2UtilsGetSniperRanging(const std::string& weaponName,
                             std::string& prevOut,
                             std::string& currOut,
                             std::string& nextOut);

} } }
#endif // !DEDICATED
#endif // MENU_FH2UTILSCONSOLE_H
