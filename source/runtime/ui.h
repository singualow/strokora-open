#pragma once
#include "modules/brush_palette/contract.h"


#include "runtime/runtime.h"
#include "runtime/game/contract/ui.h"
#include "modules/immersive_mode/contract.h"
#include "modules/canvas_transform/contract.h"
#include "modules/native_layers/contract/overlay.h"
#include <memory>

namespace Strokora::Game::Internal {

using namespace Events;

class UiService final : public Capabilities::Ui,
                        public BrushPalette::Overlay,
                        public Capabilities::ImmersiveOverlay,
                        public Capabilities::CanvasOverlay,
                        public Capabilities::LayerOverlay {
public:
    UiService();
    ~UiService() override;
    UiService(const UiService&) = delete;
    UiService& operator=(const UiService&) = delete;

    void initialize(const HostCallbacks& callbacks);
    void prepareFrame(RenderFrame frame);
    void onWindowMessage(std::uint32_t message, std::uintptr_t wordParameter) noexcept;
    void renderOverlay();
    void reset() noexcept;
    bool isRightClickReserved() const noexcept;
    bool consumeRightClickToggleSuppression() noexcept;
    bool isImmersiveModeActive() const noexcept;
    bool isOverlayActive(OverlayKind kind) const noexcept;
    bool isOverlayHit(OverlayKind kind, float x, float y) const noexcept;

    bool isRightButtonDown() const noexcept override;
    bool isGameMouseBlocked() const noexcept override;
    bool tryGetCursorClientPosition(int& x, int& y) const noexcept override;
    bool tryGetCanvasClientSize(int& width, int& height) const noexcept override;
    void requestMainThreadTick() override;
    void renderDragSwatch(
        std::uint32_t packedRgb,
        std::uint16_t x,
        std::uint16_t y) override;
    void reserveRightClick(
        Capabilities::RightClickReservation owner,
        bool isReserved) noexcept override;
    void suppressNextRightClickToggle() noexcept override;
    void publishImmersive(
        const Capabilities::ImmersiveOverlayModel& model) noexcept override;
    bool consumeImmersiveToggleRequest() noexcept override;
    void resetImmersive() noexcept override;
    void publishBrushPalette(const BrushPalette::Model& frame) noexcept override;
    BrushPalette::Command consumeBrushCommand() noexcept override;
    void publishLayerSelector(const Capabilities::LayerSelectorModel& model) override;
    Capabilities::LayerCommand renderLayerSelector() override;
    bool isLayerSelectorRequestCurrent(const Capabilities::LayerCommand& command) const noexcept override;
    void publishCanvasTransform(
        const Capabilities::CanvasTransformOverlayModel& model)
        noexcept override;
    bool consumeCanvasTransformNavigationRequest(
        std::uint16_t& normalizedLeft,
        std::uint16_t& normalizedTop) noexcept override;
    bool isCanvasTransformControlHit(
        float x,
        float y) const noexcept override;
    bool isCanvasTransformCanvasHit(
        float x,
        float y) const noexcept override;
    void resetCanvasTransformOverlay() noexcept override;
    void resetLayerSelector() noexcept override;
    void restoreLayerSelectorGeometry(std::uint16_t x,
        std::uint16_t y,
        std::uint16_t width,
        std::uint16_t height) noexcept override;
    void resetLayerSelectorGeometry() noexcept override;
    bool consumeLayerSelectorGeometry(std::uint16_t& x,
        std::uint16_t& y,
        std::uint16_t& width,
        std::uint16_t& height) noexcept override;
    Core::Result setMousePassthrough(bool isEnabled) override;

private:
    class Impl;
    std::unique_ptr<Impl> _impl;
};

}
