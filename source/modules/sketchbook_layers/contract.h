#pragma once

#include "runtime/game/contract/context.h"

namespace Strokora::Game::SketchbookLayers {

class SaveDuplicateContext final : public Events::HookInvocation {
public:
    static constexpr Events::HookPoint ConHookPoint =
        Events::HookPoint::SaveSketchbook;

    SaveDuplicateContext(bool pixelArt, bool layerOverride) noexcept
        : isPixelArt(pixelArt), matchDrawingLayerOverride(layerOverride) {}

    const bool isPixelArt;
    bool matchDrawingLayerOverride;
};

}
