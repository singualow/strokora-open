#include "runtime/game/module.h"
#include "runtime/defaults.h"
#include "runtime/game/configurable.h"
#include "runtime/game/contract/input.h"
#include "modules/immersive_mode/contract.h"
#include "modules/immersive_mode/internal.h"

#include <memory>
#include <string>

namespace Strokora::Game {

using namespace Capabilities;

namespace {

class ImmersiveModePlugin final : public GameModule {
public:
    explicit ImmersiveModePlugin(const Core::ModuleServices& context)
        : _game(context.service<Capabilities::Immersive>()),
          _input(context.service<Capabilities::Input>()),
          _overlay(context.service<Capabilities::ImmersiveOverlay>()),
          _shortcuts(context.service<Capabilities::Shortcuts>()) {}

    Core::Result initialize() override {
        if (!_game.isImmersiveModeBridgeReady()) {
            return Core::Result::failure(
                "接龙沉浸模式桥不可用");
        }
        return Core::Result::ok();
    }

    void tick(
        const Core::ModuleTick& event) override {
        const auto frame = _inputFrames.consume(_input);
        Capabilities::ImmersiveSnapshot snapshot =
            _game.tickImmersiveMode();
        if (!snapshot.isAvailable) {
            publishUnavailable();
            return;
        }

        const bool isButtonRequested =
            _overlay.consumeImmersiveToggleRequest();
        const bool isSpacePressed =
            frame &&
            isShortcutPressed(
                *frame,
                _shortcuts.binding(ShortcutId::ToggleImmersive));
        bool isImmersive = snapshot.isHidden;

        if (isImmersive &&
            (isButtonRequested || isSpacePressed)) {
            if (_game.setImmersiveModeHidden(false))
                isImmersive = false;
        } else if (!isImmersive &&
                   (isButtonRequested ||
                    (isSpacePressed &&
                     event.isUserInputAvailable &&
                     !_game.isGameTextInputFocused()))) {
            if (_game.setImmersiveModeHidden(true))
                isImmersive = true;
        }

        Capabilities::ImmersiveOverlayModel model;
        model.isVisible = true;
        model.isImmersive = isImmersive;
        model.isAnchorValid = snapshot.isAnchorValid;
        model.hasTimer = snapshot.hasTimer;
        model.normalizedAnchorX = snapshot.normalizedAnchorX;
        model.normalizedToggleTop =
            snapshot.normalizedToggleTop;
        model.normalizedTimerTop = snapshot.normalizedTimerTop;
        model.remainingSeconds = snapshot.remainingSeconds;
        model.viewportWidth = snapshot.viewportWidth;
        model.viewportHeight = snapshot.viewportHeight;
        model.toggleShortcut = shortcutBindingText(_shortcuts.binding(ShortcutId::ToggleImmersive));
        _overlay.publishImmersive(model);
    }

    void shutdown() override {
        _game.resetImmersiveMode();
        _overlay.resetImmersive();
    }

    void suspendAfterFault() noexcept override {
        _overlay.resetImmersive();
    }

    std::vector<Core::SettingDefinition> settings() const override {
        return {ImmersiveSettings::definitions().begin(), ImmersiveSettings::definitions().end()};
    }

    Core::Result applySetting(Core::SettingId key, const Core::SettingValue& proposed) override {
        return _options.apply(key, proposed, [this](bool blockChat, bool keepTools) {
            return _game.setImmersiveModeOptions(blockChat, keepTools);
        });
    }

protected:
    Core::Result enable() override {
        _game.resetImmersiveMode();
        _overlay.resetImmersive();
        _inputFrames.synchronize(_input);
        return _game.setImmersiveModeOptions(_options.blockChat, _options.keepTools)
            ? Core::Result::ok()
            : Core::Result::failure("无法应用沉浸模式配置");
    }

    Core::Result disable() override {
        _game.resetImmersiveMode();
        _overlay.resetImmersive();
        return Core::Result::ok();
    }

private:
    void publishUnavailable() noexcept {
        Capabilities::ImmersiveOverlayModel model;
        _overlay.publishImmersive(model);
        _overlay.consumeImmersiveToggleRequest();
    }

    Capabilities::Immersive& _game;
    Capabilities::Input& _input;
    Capabilities::ImmersiveOverlay& _overlay;
    Capabilities::Shortcuts& _shortcuts;
    Capabilities::InputCursor _inputFrames;
    ImmersiveSettings::Options _options;
};

}

}

STROKORA_MODULE_ENTRY(
    Core::ActivationPolicy::Toggle,
    Core::PersistencePolicy::Persistent,
    Strokora::SwitchDefaults::ImmersiveModeEnabled,
    5,
    Capability::Immersive | Capability::Input |
        Capability::Ui | Capability::Shortcuts,
    "enhancements",
    "一键沉浸式绘画",
    "隐藏绘画时的多余界面，只保留需要的操作内容",
    "",
    30,
    Strokora::Core::ModuleControl::Toggle,
    std::make_unique<Strokora::Game::ImmersiveModePlugin>(context))
