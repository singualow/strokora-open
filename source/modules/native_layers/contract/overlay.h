#pragma once

#include "modules/native_layers/contract/model.h"

namespace Strokora::Game::Capabilities {

class LayerOverlay {
public:
    virtual ~LayerOverlay() = default;
    virtual bool isGameMouseBlocked() const noexcept = 0;
    virtual void publishLayerSelector(const LayerSelectorModel& model) = 0;
    virtual LayerCommand renderLayerSelector() = 0;
    virtual bool isLayerSelectorRequestCurrent(const LayerCommand& command) const noexcept = 0;
    virtual void resetLayerSelector() noexcept = 0;
    virtual void restoreLayerSelectorGeometry(std::uint16_t x,
        std::uint16_t y,
        std::uint16_t width,
        std::uint16_t height, bool virtualBoard = false) noexcept = 0;
    virtual void resetLayerSelectorGeometry() noexcept = 0;
    virtual bool consumeLayerSelectorGeometry(std::uint16_t& x,
        std::uint16_t& y,
        std::uint16_t& width,
        std::uint16_t& height, bool virtualBoard = false) noexcept = 0;
};

}
