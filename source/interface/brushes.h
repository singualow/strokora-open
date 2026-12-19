#pragma once

#include "modules/brush_palette/contract.h"
#include <imgui.h>
#include <mutex>

namespace Strokora::Ui::Overlay {


struct BrushLayout {
    ImVec2 origin{}, size{}, button{}, panel{}, panelSize{};
    float row = 0, padding = 0;
    bool scroll = false;
    Game::BrushPalette::ToolPosition options{};
};

BrushLayout layoutBrushes(const Game::BrushPalette::Model& model, ImVec2 display, float dpi);

class Brushes {
public:
    void publish(const Game::BrushPalette::Model& frame) noexcept;
    Game::BrushPalette::Command consume() noexcept;
    void render();
    void invalidateLayout() noexcept;
    void setInputAvailable(bool available) noexcept;
    bool active() const noexcept;
    bool hit(float x, float y) const noexcept;

private:
    void invalidateLocked();
    mutable std::mutex _mutex;
    Game::BrushPalette::Model _model;
    Game::BrushPalette::Command _pending;
    BrushLayout _bounds;
    bool _available = true;
    std::uint64_t _revision = 1;
    ImVec2 _display{};
    float _dpi = 0;

    std::uint64_t _shown = 0;
    bool _release = false;
    int _editing = -1;
    int _hintSession = 0, _mutedHint = -1;
};

}
