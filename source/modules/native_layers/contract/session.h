#pragma once

#include "runtime/game/contract/objects.h"
#include "modules/native_layers/contract/model.h"
#include <string>

namespace Strokora::Game::Capabilities {

using namespace Events;

class LayerSession {
public:
    virtual ~LayerSession() = default;
    virtual DrawModuleRef drawModule() = 0;
    virtual bool isNativeLayerBridgeReady() const noexcept = 0;
    virtual int tickNativeLayers(
        DrawModuleRef module, int defaultLayerId) = 0;
    virtual bool isNativeLayerChainModule(DrawModuleRef module) = 0;
    virtual bool isPointerOverNativeLayerDrawSurface(
        DrawModuleRef module) = 0;
    virtual bool readNativeLayerDocument(DrawModuleRef module, LayerDocumentSnapshot& snapshot) = 0;
    virtual LayerEditResult applyNativeLayerCommand(DrawModuleRef module, const LayerCommand& command) = 0;
    virtual void stopNativeLayerEditing(DrawModuleRef module) = 0;
    virtual std::string nativeLayerStatus() = 0;
    virtual void resetNativeLayers() = 0;
    virtual bool isGameTextInputFocused() = 0;
};

}
