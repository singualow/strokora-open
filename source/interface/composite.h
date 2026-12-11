#pragma once

#include <imgui.h>

namespace Strokora::Ui::Composite {

void begin(ImDrawList&);
void end(ImDrawList&, float opacity, ImVec2 minimum, ImVec2 maximum,
         float scale = 1.0f, ImVec2 origin = {});
bool multiplyOpacity(ImDrawList&, float opacity);
float opacity(const ImDrawList&);
void page(ImDrawList&, ImVec2 minimum, ImVec2 maximum, float progress,
          bool changed, bool reset, bool capture);
void beginAdaptiveInk(ImDrawList&, ImVec2 minimum, ImVec2 maximum);
void contrastAdaptiveInk(ImDrawList&, ImVec4 fill);
void endAdaptiveInk(ImDrawList&);
void reset() noexcept;

}
