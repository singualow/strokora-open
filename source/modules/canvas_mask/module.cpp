#include "modules/canvas_mask/contract.h"
#include "runtime/game/module.h"
#include "runtime/game/contract/input.h"

namespace Strokora::Game::CanvasMask {
namespace {

class MaskModule final : public Core::IModule {
public:
    explicit MaskModule(const Core::ModuleServices& services)
        : _backend(services.service<Backend>()), _input(services.service<Capabilities::Input>()),
          _shortcuts(services.service<Capabilities::Shortcuts>()) {}

    Core::Result enable() override {
        _cursor.synchronize(_input);
        return Core::Result::ok();
    }
    void tick(const Core::ModuleTick& event) override {
        const auto frame = _cursor.consume(_input);
        if (event.isUserInputAvailable && frame && Capabilities::isShortcutPressed(
                *frame, _shortcuts.binding(ShortcutId::ToggleCanvasMask))) {
            _backend.updateMask(true);
        }
    }
    Core::Result disable() override {
        _backend.updateMask(false);
        return Core::Result::ok();
    }
    void suspendAfterFault() noexcept override {
        try { disable(); } catch (...) {}
    }
    void shutdown() override { disable(); }

private:
    Backend& _backend;
    Capabilities::Input& _input;
    Capabilities::Shortcuts& _shortcuts;
    Capabilities::InputCursor _cursor;
};

}
}

STROKORA_MODULE_ENTRY(
    Core::ActivationPolicy::Toggle, Core::PersistencePolicy::Persistent, true, 117,
    Capability::Input | Capability::Shortcuts, "enhancements", "一键遮挡接龙展示的画布",
    "按快捷键遮挡或恢复猜词、作品展示和「最爱的画作」卡片中的画作", "", 122, Core::ModuleControl::Toggle,
    std::make_unique<CanvasMask::MaskModule>(context))
