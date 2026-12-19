#include "modules/brush_palette/contract.h"
#include "runtime/services.h"
#include "runtime/module.h"
#include "runtime/game/contract/input.h"
#include "modules/native_layers/contract/session.h"
#include "modules/native_layers/contract/editing.h"
#include "modules/native_layers/contract/presentation.h"
#include "modules/native_layers/contract/overlay.h"
#include "modules/canvas_transform/contract.h"
#include "modules/immersive_mode/contract.h"
#include "runtime/game/contract/tools.h"
#include "runtime/game/contract/privacy.h"
#include "runtime/game/contract/gameplay.h"
#include "modules/brush_controls/contract.h"
#include "modules/pen_pressure/contract.h"
#include "modules/color_mixing/contract.h"
#include "modules/drag_scissors/contract.h"
#include "modules/free_polygon/contract.h"
#include <stdexcept>

namespace Strokora::Core {

ModuleServices::ModuleServices(
    const ModuleDescriptor& descriptor,
    void* access) noexcept
    : _descriptor(&descriptor), _access(access) {}

void* ModuleServices::resolve(const std::type_info& type) const {
    using namespace Strokora::Game;
    auto* access = static_cast<Internal::CapabilityAccess*>(_access);
    if (!_descriptor || !access)
        return nullptr;
    const Capability declared =
        static_cast<Capability>(_descriptor->requirements);

#define STROKORA_RESOLVE_SERVICE(TYPE, FLAG, MEMBER)                 \
    if (type == typeid(Capabilities::TYPE)) {                        \
        if (!containsCapabilities(declared, Capability::FLAG))       \
            throw std::logic_error(                                  \
                "module requested a service absent from its descriptor"); \
        return access->MEMBER;                                       \
    }

    STROKORA_RESOLVE_SERVICE(Hooks, Hooks, hooks)
    STROKORA_RESOLVE_SERVICE(Input, Input, input)
    STROKORA_RESOLVE_SERVICE(Undo, Undo, undo)
    STROKORA_RESOLVE_SERVICE(Brush, Brush, brush)
    STROKORA_RESOLVE_SERVICE(Pressure, Pressure, pressure)
    STROKORA_RESOLVE_SERVICE(Palette, Palette, palette)
    STROKORA_RESOLVE_SERVICE(Scissors, Scissors, scissors)
    STROKORA_RESOLVE_SERVICE(Shapes, Shapes, shapes)
    STROKORA_RESOLVE_SERVICE(Immersive, Immersive, immersive)
    STROKORA_RESOLVE_SERVICE(Chain, Chain, chain)
    STROKORA_RESOLVE_SERVICE(Canvas, Canvas, canvas)
    STROKORA_RESOLVE_SERVICE(Privacy, Privacy, privacy)
    STROKORA_RESOLVE_SERVICE(Ui, Ui, ui)
    STROKORA_RESOLVE_SERVICE(Shortcuts, Shortcuts, shortcuts)

#undef STROKORA_RESOLVE_SERVICE

    if (type == typeid(Capabilities::LayerSession) || type == typeid(Capabilities::LayerEditing) ||
        type == typeid(Capabilities::LayerPresentation)) {
        if (_descriptor->id != ModuleIds::ConNativeLayers || !containsCapabilities(declared, Capability::Layers))
            throw std::logic_error("module requested an undeclared or foreign layer port");
    }
    if (type == typeid(Capabilities::LayerOverlay) && _descriptor->id != ModuleIds::ConNativeLayers)
        throw std::logic_error("module requested a foreign layer overlay port");
    if ((type == typeid(BrushPalette::Overlay) || type == typeid(Capabilities::ImmersiveOverlay) ||
         type == typeid(Capabilities::CanvasOverlay) ||
         type == typeid(Capabilities::LayerOverlay)) &&
        !containsCapabilities(declared, Capability::Ui)) {
        throw std::logic_error("module requested a UI port absent from its descriptor");
    }
    return access->moduleBackends ? access->moduleBackends->resolve(_descriptor->id, type) : nullptr;
}

}
