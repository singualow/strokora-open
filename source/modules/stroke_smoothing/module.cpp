#include "modules/stroke_smoothing/contract.h"
#include "modules/stroke_smoothing/internal.h"
#include "runtime/game/contract/drawing.h"
#include "runtime/game/contract/subscriptions.h"
#include "runtime/game/contract/ui.h"
#include "runtime/game/module.h"

namespace Strokora::Game {
namespace {

using namespace Events;

class StrokeSmoothingModule final : public Core::IModule {
public:
    explicit StrokeSmoothingModule(const Core::ModuleServices& services)
        : _backend(services.service<StrokeSmoothing::Backend>()),
          _hooks(services.service<Capabilities::Hooks>()),
          _ui(services.service<Capabilities::Ui>()) {}

    std::vector<Core::SettingDefinition> settings() const override {
        return {StrokeSmoothing::strengthDefinition()};
    }

    Core::Result applySetting(Core::SettingId key, const Core::SettingValue& value) override {
        if (key != StrokeSmoothing::ConStrength.id || !StrokeSmoothing::strengthDefinition().accepts(value))
            return Core::Result::failure("无效的平滑强度");
        _strength = std::get<int>(value);
        return Core::Result::ok();
    }

    Core::Result initialize() override {
        if (!_backend.ready())
            return Core::Result::failure("抑制线条抖动桥不可用");

        _hooks.after<CreateNewLineContext>(350, [this](CreateNewLineContext& event) {
            if (!event.isOriginalCalled())
                return;
            if (hasInput() && _strength > 0 && _backend.begin(event.drawModule, _strength))
                _activeModule = event.drawModule;
            else
                reset();
        });
        _hooks.before<DrawUpdateContext>(25, [this](DrawUpdateContext& event) {
            if (_activeModule && _activeModule != event.drawModule)
                reset();
        });
        _hooks.after<TryAddPointContext>(150, [this](TryAddPointContext& event) {
            if (event.isOriginalCalled())
                observe(event.drawModule, true);
        });
        _hooks.after<FinishLineContext>(350, [this](FinishLineContext& event) {
            observe(event.drawModule, false);
        });
        _hooks.after<ActivateToolContext>(350, [this](ActivateToolContext& event) {
            observe(event.drawModule, false);
        });
        return Core::Result::ok();
    }

    void tick(const Core::ModuleTick& event) override {
        _isUserInputAvailable = event.isUserInputAvailable;
        if (!hasInput())
            reset();
    }

    void suspendAfterFault() noexcept override {
        try { reset(); } catch (...) {}
    }

    Core::Result disable() override {
        _isUserInputAvailable = false;
        reset();
        return Core::Result::ok();
    }

    void shutdown() override { reset(); }

private:
    bool hasInput() const noexcept {
        return _isUserInputAvailable && !_ui.isGameMouseBlocked();
    }

    void observe(DrawModuleRef module, bool observeAppend) {
        if (_activeModule && module == _activeModule &&
            (!hasInput() || !_backend.observe(module, observeAppend)))
            reset();
    }

    void reset() {
        if (!_activeModule)
            return;
        _activeModule = {};
        _backend.reset();
    }

    StrokeSmoothing::Backend& _backend;
    Capabilities::Hooks& _hooks;
    Capabilities::Ui& _ui;
    DrawModuleRef _activeModule;
    int _strength = StrokeSmoothing::ConDefaultStrength;
    bool _isUserInputAvailable = false;
};

}
}

STROKORA_MODULE_ENTRY(
    Core::ActivationPolicy::Toggle,
    Core::PersistencePolicy::Persistent,
    true,
    66,
    Capability::Hooks | Capability::Ui,
    "enhancements",
    "抑制线条抖动",
    "开启平滑采样，降低手抖导致的线条抖动",
    "",
    41,
    Core::ModuleControl::Toggle,
    std::make_unique<Strokora::Game::StrokeSmoothingModule>(context))
