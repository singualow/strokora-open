#pragma once

#include <imgui.h>
#include "interface/palette.h"

namespace Strokora::Ui::Brand {

bool initialize();
void draw(ImDrawList&, ImVec2 center, float size);
bool drawBrush(ImDrawList&, int index, ImVec2 center, float size);
void shutdown();

}
