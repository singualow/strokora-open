#pragma once

#include "runtime/contract/lifecycle.h"
#include "modules/native_layers/contract/session.h"
#include "modules/native_layers/contract/editing.h"
#include "modules/native_layers/contract/presentation.h"
#include "modules/native_layers/contract/overlay.h"

#include <typeinfo>

namespace Strokora::Game::Internal {

class LayerServices final {
public:
    LayerServices(Capabilities::LayerSession& session, Capabilities::LayerEditing& editing,
            Capabilities::LayerPresentation& presentation,
            Capabilities::LayerOverlay& overlay) noexcept
        : _session(session), _editing(editing), _presentation(presentation), _overlay(overlay) {}

    void* resolve(Core::ModuleId owner, const std::type_info& type) const noexcept {
        if (owner == Core::ModuleIds::ConVirtualLayers && type == typeid(Capabilities::LayerOverlay)) return &_overlay;
        if (owner != Core::ModuleIds::ConNativeLayers) return nullptr;
        if (type == typeid(Capabilities::LayerSession)) return &_session;
        if (type == typeid(Capabilities::LayerEditing)) return &_editing;
        if (type == typeid(Capabilities::LayerPresentation)) return &_presentation;
        if (type == typeid(Capabilities::LayerOverlay)) return &_overlay;
        return nullptr;
    }

private:
    Capabilities::LayerSession& _session;
    Capabilities::LayerEditing& _editing;
    Capabilities::LayerPresentation& _presentation;
    Capabilities::LayerOverlay& _overlay;
};

}
