#pragma once

#include "runtime/game/contract/objects.h"
#include <cstdint>

namespace Strokora::Game::Capabilities {

using namespace Events;

struct LayerClearOperation {
    std::int64_t value = 0;
    explicit operator bool() const noexcept { return value > 0; }
};

class LayerEditing {
public:
    virtual ~LayerEditing() = default;
    virtual bool finishComicShape(ShapeCreatorRef creator) = 0;
    virtual bool usesNativeLayerPreciseClear(DrawModuleRef module) = 0;
    virtual bool suppressHiddenNativeLayerMessage(
        SyncControllerRef controller, PartyMessageRef message) = 0;
    virtual void trackNativeLayerDrawable(
        DrawModuleRef module,
        DrawableRef drawable) = 0;
    virtual void trackNativeLayerActiveDrawables(
        DrawModuleRef module) = 0;
    virtual void completeNativeLayerHistoryMutation(
        DrawModuleRef module) = 0;
    virtual DrawableListRef filterNativeLayerDrawables(
        DrawModuleRef module,
        DrawableListRef original) = 0;
    virtual bool isDrawableInSelectedNativeLayer(
        DrawModuleRef module,
        DrawableRef drawable) = 0;
    virtual LayerClearOperation beginNativeLayerClear(
        DrawModuleRef module,
        bool isSync) = 0;
    virtual void completeNativeLayerClear(
        DrawModuleRef module,
        LayerClearOperation operation,
        bool isOriginalCalled) = 0;
};

}
