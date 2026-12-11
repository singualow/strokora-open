#pragma once

#include <imgui.h>

#include <filesystem>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>


namespace Strokora::Ui::Theme {


struct Palette {
    ImVec4 surfaceBackground = {1.00f, 1.00f, 1.00f, 0.92f};
    ImVec4 glassTint = {0.96f, 0.98f, 1.00f, 0.76f};
    ImVec4 glassDarkTint = {0.97f, 0.985f, 1.00f, 0.90f};
    ImVec4 glassBrightTint = {0.87f, 0.888f, 0.905f, 0.84f};
    ImVec4 surface = {1.00f, 1.00f, 1.00f, 0.60f};
    ImVec4 surfaceContainerLow = {241/255.0f, 245/255.0f, 249/255.0f, 0.94f};
    ImVec4 surfaceContainer = {226/255.0f, 232/255.0f, 240/255.0f, 0.96f};
    ImVec4 surfaceContainerHigh = {219/255.0f, 234/255.0f, 254/255.0f, 0.96f};
    ImVec4 surfaceContainerHighest = {203/255.0f, 213/255.0f, 225/255.0f, 1.00f};
    ImVec4 outline = {100/255.0f, 116/255.0f, 139/255.0f, 0.40f};
    ImVec4 outlineVariant = {148/255.0f, 163/255.0f, 184/255.0f, 0.28f};
    ImVec4 cardOutline = {1.00f, 1.00f, 1.00f, 0.62f};
    ImVec4 windowOutline = {0.35f, 0.44f, 0.58f, 0.24f};
    ImVec4 onSurface = {31/255.0f, 41/255.0f, 55/255.0f, 1.00f};
    ImVec4 onSurfaceVariant = {55/255.0f, 65/255.0f, 81/255.0f, 1.00f};
    ImVec4 onSurfaceMuted = {55/255.0f, 67/255.0f, 85/255.0f, 1.00f};
    ImVec4 primary = {29/255.0f, 78/255.0f, 216/255.0f, 1.00f};
    ImVec4 primaryHover = {30/255.0f, 64/255.0f, 175/255.0f, 1.00f};
    ImVec4 primarySoft = {219/255.0f, 234/255.0f, 254/255.0f, 0.78f};
    ImVec4 actionBackground = {0.80f, 0.87f, 0.97f, 1.00f};
    ImVec4 actionHover = {0.74f, 0.83f, 0.95f, 1.00f};
    ImVec4 shortcutText = {30/255.0f, 64/255.0f, 175/255.0f, 1.00f};
    ImVec4 shortcutSoft = {0.88f, 0.93f, 1.00f, 0.85f};
    ImVec4 good = {22/255.0f, 101/255.0f, 52/255.0f, 1.00f};
    ImVec4 warn = {146/255.0f, 64/255.0f, 14/255.0f, 1.00f};
    ImVec4 bad = {185/255.0f, 28/255.0f, 28/255.0f, 1.00f};
    ImVec4 info = {29/255.0f, 78/255.0f, 216/255.0f, 1.00f};
    ImVec4 backdropDim = {0.04f, 0.07f, 0.12f, 0.14f};
    ImVec4 helpBackground = {0.16f, 0.17f, 0.19f, 1};
    ImVec4 helpText = {0.95f, 0.96f, 0.98f, 1};
    ImVec4 helpShortcut = {0.72f, 0.84f, 1, 1};
    ImVec4 popupBackground = {1.00f, 1.00f, 1.00f, 0.99f};
    ImVec4 sidebarBackground = {0.78f, 0.87f, 1.00f, 0.12f};
    ImVec4 toggleOff = {0.65f, 0.69f, 0.77f, 1.0f};
    ImVec4 toggleKnob = {0.98f, 0.99f, 1, 1};
    ImVec4 navigationInk = {30/255.0f, 64/255.0f, 175/255.0f, 1.00f};
    ImVec4 navigationMark = primary;
    ImVec4 sectionText = onSurface;
    ImVec4 headerBackground = surfaceBackground;
    ImVec4 layerHeaderBackground = surface;
};

namespace Detail {
inline constexpr Palette ConClassicPalette{};
}
inline const Palette& palette() noexcept { return Detail::ConClassicPalette; }
void applyColors();

}
