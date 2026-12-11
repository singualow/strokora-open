#include "runtime/game/module.h"
#include "runtime/defaults.h"
#include "runtime/game/contract/subscriptions.h"
#include "runtime/game/contract/input.h"
#include "modules/canvas_transform/contract.h"
#include "modules/lobby_fullscreen/contract.h"
#include "runtime/game/contract/drawing.h"
#include "runtime/game/contract/controls.h"

#include <memory>

namespace Strokora::Game {

using namespace Events;
using namespace Capabilities;

namespace {

class CanvasTransformPlugin final : public Core::IModule {
public:
    explicit CanvasTransformPlugin(const Core::ModuleServices& context)
        : _canvas(context.service<Capabilities::Canvas>()),
          _hooks(context.service<Capabilities::Hooks>()),
          _input(context.service<Capabilities::Input>()),
          _overlay(context.service<Capabilities::CanvasOverlay>()) {}

    Core::Result initialize() override {
        if (!_canvas.isCanvasTransformBridgeReady())
            return Core::Result::failure("画布缩放桥不可用");
        _hooks.before<GetPrimaryDownContext>(
            25,
            [this](GetPrimaryDownContext& context) {
                if (LobbyFullscreen::isActive())
                    return;
                if (!isControlDown() ||
                    !_input.isLiveDown(InputKeys::ConMouseLeft)) {
                    return;
                }
                int cursorX = 0;
                int cursorY = 0;
                if (!_overlay.tryGetCursorClientPosition(
                        cursorX, cursorY) ||
                    _overlay.isCanvasTransformControlHit(
                        static_cast<float>(cursorX),
                        static_cast<float>(cursorY)) ||
                    !_overlay.isCanvasTransformCanvasHit(
                        static_cast<float>(cursorX),
                        static_cast<float>(cursorY))) {
                    return;
                }
                context.overrideReturn(false);
            });
        _hooks.after<DrawWorldCoordsContext>(
            100,
            [this](DrawWorldCoordsContext& context) {
                if (!LobbyFullscreen::isActive() && context.resultOr(false)) {
                    _canvas.remapCanvasTransformPoint(
                        context.drawModule, context.point);
                }
            });
        return Core::Result::ok();
    }

    void tick(const Core::ModuleTick& event) override {
        if (LobbyFullscreen::isActive()) {
            if (!_fullscreenSuspended) {
                reset();
                _fullscreenSuspended = true;
            }
            _inputFrames.synchronize(_input);
            return;
        }
        _fullscreenSuspended = false;
        auto frame = _inputFrames.consume(_input);
        const DrawModuleRef module = _canvas.drawModule();
        if (module != _activeModule) {
            _activeModule = module;
            _isViewTransformed = false;
            _isLeftDragging = false;
            _overlay.resetCanvasTransformOverlay();
            _inputFrames.synchronize(_input);
            frame.reset();
        }
        const bool isTextInputFocused =
            event.isUserInputAvailable &&
            _canvas.isGameTextInputFocused();
        const bool isControlHeld = frame &&
            event.isUserInputAvailable &&
            !isTextInputFocused &&
            hasShortcutModifier(
                shortcutModifiersDown(*frame),
                ShortcutModifier::Control);

        int wheelSteps = 0;
        int navigationLeft = -1;
        int navigationTop = -1;
        std::uint16_t requestedLeft = 0;
        std::uint16_t requestedTop = 0;
        if (_overlay.consumeCanvasTransformNavigationRequest(
                requestedLeft, requestedTop) && _isViewTransformed) {
            navigationLeft = requestedLeft;
            navigationTop = requestedTop;
        }
        int cursorX = 0;
        int cursorY = 0;
        const bool isCursorAvailable =
            _overlay.tryGetCursorClientPosition(cursorX, cursorY);
        const bool isPointerOverTransformControl =
            isCursorAvailable &&
            _overlay.isCanvasTransformControlHit(
                static_cast<float>(cursorX),
                static_cast<float>(cursorY));
        if (!isCursorAvailable) {
            cursorX = -1;
            cursorY = -1;
        }
        if (isControlHeld && navigationLeft < 0 &&
            !isPointerOverTransformControl &&
            frame) {
            wheelSteps = frame->wheelDelta / InputKeys::ConWheelDelta;
        }

        int dragDeltaX = 0;
        int dragDeltaY = 0;
        const bool isPointerOverCanvas = isCursorAvailable &&
            _overlay.isCanvasTransformCanvasHit(
                static_cast<float>(cursorX),
                static_cast<float>(cursorY));
        if (_isLeftDragging) {
            if (isControlHeld && frame &&
                frame->isDown(InputKeys::ConMouseLeft) &&
                isCursorAvailable) {
                dragDeltaX = cursorX - _lastDragX;
                dragDeltaY = cursorY - _lastDragY;
                _lastDragX = cursorX;
                _lastDragY = cursorY;
            } else {
                _isLeftDragging = false;
            }
        } else if (isControlHeld && frame &&
                   frame->isPressedThisFrame(InputKeys::ConMouseLeft) &&
                   isPointerOverCanvas &&
                   !isPointerOverTransformControl) {
            _isLeftDragging = true;
            _lastDragX = cursorX;
            _lastDragY = cursorY;
        }

        const bool shouldKeepTransform =
            isControlHeld || _isViewTransformed;
        int clientWidth = 0, clientHeight = 0;
        _overlay.tryGetCanvasClientSize(clientWidth, clientHeight);
        const Canvas::TransformSnapshot snapshot =
            _canvas.tickCanvasTransform(
                module,
                shouldKeepTransform,
                wheelSteps,
                navigationLeft,
                navigationTop,
                dragDeltaX,
                dragDeltaY,
                cursorX,
                cursorY,
                clientWidth,
                clientHeight);
        if (!snapshot.isAvailable) {
            _isViewTransformed = false;
            _isLeftDragging = false;
        } else {
            _isViewTransformed = snapshot.zoomPercent > 100;
        }
        publish(snapshot);
    }

    void shutdown() override {
        reset();
        _fullscreenSuspended = false;
    }

    void suspendAfterFault() noexcept override {
        try { reset(); _fullscreenSuspended = false; } catch (...) {}
    }

protected:
    Core::Result enable() override {
        _activeModule = {};
        _isViewTransformed = false;
        _isLeftDragging = false;
        _inputFrames.synchronize(_input);
        _canvas.resetCanvasTransform();
        _overlay.resetCanvasTransformOverlay();
        _fullscreenSuspended = LobbyFullscreen::isActive();
        return Core::Result::ok();
    }

    Core::Result disable() override {
        reset();
        _fullscreenSuspended = false;
        return Core::Result::ok();
    }

private:
    bool isControlDown() const noexcept {
        return _input.isLiveDown(InputKeys::ConControl) ||
            _input.isLiveDown(InputKeys::ConLeftControl) ||
            _input.isLiveDown(InputKeys::ConRightControl);
    }

    void publish(const Canvas::TransformSnapshot& snapshot) noexcept {
        CanvasTransformOverlayModel model;
        model.isVisible = snapshot.isAvailable;
        model.isActive = snapshot.isAvailable;
        model.isAnchorValid = snapshot.isAvailable &&
            snapshot.normalizedMapWidth != 0 && snapshot.normalizedMapHeight != 0;
        model.normalizedMapLeft = snapshot.normalizedMapLeft;
        model.normalizedMapTop = snapshot.normalizedMapTop;
        model.normalizedMapWidth = snapshot.normalizedMapWidth;
        model.normalizedMapHeight = snapshot.normalizedMapHeight;
        model.zoomPercent = snapshot.zoomPercent;
        model.normalizedCanvasLeft = snapshot.normalizedCanvasLeft;
        model.normalizedCanvasTop = snapshot.normalizedCanvasTop;
        model.normalizedCanvasWidth = snapshot.normalizedCanvasWidth;
        model.normalizedCanvasHeight = snapshot.normalizedCanvasHeight;
        model.normalizedViewLeft = snapshot.normalizedViewLeft;
        model.normalizedViewTop = snapshot.normalizedViewTop;
        model.normalizedViewWidth = snapshot.normalizedViewWidth;
        model.normalizedViewHeight = snapshot.normalizedViewHeight;
        _overlay.publishCanvasTransform(model);
    }

    void reset() {
        _activeModule = {};
        _isViewTransformed = false;
        _isLeftDragging = false;
        _canvas.resetCanvasTransform();
        _overlay.resetCanvasTransformOverlay();
    }

    Canvas& _canvas;
    Hooks& _hooks;
    Input& _input;
    CanvasOverlay& _overlay;
    InputCursor _inputFrames;
    DrawModuleRef _activeModule;
    bool _isLeftDragging = false;
    bool _fullscreenSuspended = false;
    int _lastDragX = 0;
    int _lastDragY = 0;
    bool _isViewTransformed = false;
};

}
}

STROKORA_MODULE_ENTRY(
    Strokora::Core::ActivationPolicy::Toggle,
    Strokora::Core::PersistencePolicy::Persistent,
    Strokora::SwitchDefaults::CanvasTransformEnabled,
    15,
    Strokora::Game::Capability::Canvas |
        Strokora::Game::Capability::Hooks |
        Strokora::Game::Capability::Input |
        Strokora::Game::Capability::Ui,
    "enhancements",
    "放大游戏画布",
    "按住 Ctrl，左键拖动画布，滚轮放大或缩小",
    "",
    44,
    Strokora::Core::ModuleControl::Toggle,
    std::make_unique<Strokora::Game::CanvasTransformPlugin>(context))
