#pragma once

#include "runtime/game/bindings/bridge.h"
#include "runtime/game/bindings/native.h"
#include "runtime/game/bindings/state.h"
#include "runtime/game/contract/capability.h"

#include <initializer_list>

namespace Strokora::Game::Bindings {

inline Capability bindingCapabilities(GroupMask groups,
        const std::array<bool, static_cast<std::size_t>(NativeMethod::Count)>& methods,
        const std::array<bool, static_cast<std::size_t>(NativeField::Count)>& fields,
        std::uint32_t stateGroups) {
    const auto ready = [&](GroupMask requiredGroups, std::initializer_list<NativeMethod> requiredMethods,
            std::initializer_list<NativeField> requiredFields) {
        if ((groups & requiredGroups) != requiredGroups) return false;
        for (auto method : requiredMethods) if (!methods[static_cast<std::size_t>(method)]) return false;
        for (auto field : requiredFields) if (!fields[static_cast<std::size_t>(field)]) return false;
        return true;
    };
    Capability result = Capability::Hooks | Capability::Input | Capability::Undo | Capability::Ui |
        Capability::Shortcuts;
    const bool commonState = (stateGroups & stateGroupBit(StateGroup::Common)) != 0;
    if (commonState && (stateGroups & stateGroupBit(StateGroup::Chain)) != 0 &&
        ready(0, {NativeMethod::IsHost, NativeMethod::NextChain}, {})) result |= Capability::Chain;
    if (ready(groupBit(BridgeGroup::Brush) | groupBit(BridgeGroup::Persistence),
            {NativeMethod::SetBrushSize, NativeMethod::GetInt, NativeMethod::SetInt},
            {NativeField::BrushSize, NativeField::BrushSlider, NativeField::LineInProgress})) result |= Capability::Brush;
    if (ready(groupBit(BridgeGroup::Pressure),
            {NativeMethod::GetBool, NativeMethod::SetBool, NativeMethod::PolylineCount, NativeMethod::PolylineThickness},
            {NativeField::UsePenPressure, NativeField::LineInProgress, NativeField::Polyline})) result |= Capability::Pressure;
    if (ready(groupBit(BridgeGroup::NativeLayer), {},
            {NativeField::LineInProgress, NativeField::ShapeInProgress})) result |= Capability::Layers;
    if (ready(0, {NativeMethod::SetRgbColor, NativeMethod::TextInputFocused}, {})) result |= Capability::Palette;
    if (ready(groupBit(BridgeGroup::Pressure), {NativeMethod::DeletePrecise},
            {NativeField::ScissorHovered, NativeField::ScissorModule, NativeField::ScissorDrawable})) result |= Capability::Scissors;
    if (ready(0, {}, {NativeField::PolygonDistance})) result |= Capability::Shapes;
    if (ready(groupBit(BridgeGroup::ChainImmersion), {NativeMethod::TextInputFocused}, {})) result |= Capability::Immersive;
    if (ready(groupBit(BridgeGroup::CanvasTransform), {}, {NativeField::Surface, NativeField::SurfaceMinX,
            NativeField::SurfaceMaxX, NativeField::SurfaceMinY, NativeField::SurfaceMaxY})) result |= Capability::Canvas;
    if (ready(groupBit(BridgeGroup::Privacy), {}, {})) result |= Capability::Privacy;
    if ((stateGroups & stateGroupBit(StateGroup::Drawing)) == 0) {
        const auto drawing = Capability::Brush | Capability::Pressure | Capability::Layers |
            Capability::Palette | Capability::Scissors | Capability::Canvas;
        result = static_cast<Capability>(static_cast<std::uint64_t>(result) & ~static_cast<std::uint64_t>(drawing));
    }
    return result;
}

}
