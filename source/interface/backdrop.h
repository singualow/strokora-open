#pragma once

#include <imgui.h>

struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11Texture2D;
struct IDXGISwapChain;

namespace Strokora::Ui::Backdrop {

inline constexpr float ConBlurRadiusPixels = 24.0f;

void capture(ID3D11Device*, ID3D11DeviceContext*, IDXGISwapChain*) noexcept;
void capture(ID3D11Device*, ID3D11DeviceContext*, ID3D11Texture2D*) noexcept;
bool draw(ImDrawList&, ImVec2 minimum, ImVec2 maximum, float radius, float opacity = 1.0f);
bool drawGlass(ImDrawList&, ImVec2 minimum, ImVec2 maximum, float radius, float scale);
ImVec4 materialTint(ImVec2 minimum, ImVec2 maximum);
float materialStrength();
void invalidate() noexcept;
void reset() noexcept;

}
