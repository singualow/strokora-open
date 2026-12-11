#pragma once

#include "runtime/game/contract/objects.h"
#include "modules/native_layers/contract/model.h"

namespace Strokora::Game::Capabilities {

using namespace Events;

class LayerPresentation {
public:
    virtual ~LayerPresentation() = default;
    virtual bool tryGetNativeLayerExpandHintAnchor(
        LayerHintAnchor& anchor) = 0;
    virtual bool loadNativeLayerPanelGeometry(std::uint16_t& x,
        std::uint16_t& y,
        std::uint16_t& width,
        std::uint16_t& height, bool virtualBoard = false) = 0;
    virtual void saveNativeLayerPanelGeometry(std::uint16_t x,
        std::uint16_t y,
        std::uint16_t width,
        std::uint16_t height, bool virtualBoard = false) = 0;
};

}
