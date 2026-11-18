#include "runtime/game/module.h"
#include "runtime/defaults.h"
#include "runtime/game/contract/input.h"
#include "runtime/game/contract/gameplay.h"

#include <memory>
#include <string>

namespace Strokora::Game {

using namespace Capabilities;

namespace {

class HostSkipPlugin final : public Core::IModule {
public:
    explicit HostSkipPlugin(const Core::ModuleServices& context)
        : _game(context.service<Capabilities::Chain>()),
          _input(context.service<Capabilities::Input>()),
          _shortcuts(context.service<Capabilities::Shortcuts>()) {}

    void tick(
        const Core::ModuleTick& event) override {
        const auto frame = _inputFrames.consume(_input);
        if (!frame)
            return;

        if (!event.isUserInputAvailable)
            return;

        if (isShortcutPressed(
                *frame,
                _shortcuts.binding(ShortcutId::HostSkip))) {
            _game.tryHostSkipChainPresentation();
        }
    }

private:
    Capabilities::Chain& _game;
    Capabilities::Input& _input;
    Capabilities::Shortcuts& _shortcuts;
    Capabilities::InputCursor _inputFrames;
};

}

}

STROKORA_MODULE_ENTRY(
    Core::ActivationPolicy::Toggle,
    Core::PersistencePolicy::Persistent,
    Strokora::SwitchDefaults::HostSkipEnabled,
    110,
    Capability::Chain | Capability::Input | Capability::Shortcuts,
    "enhancements",
    "快捷键跳过作品展示",
    "房主可跳过接龙作品展示，或结束当前漫画的播放并进入策展",
    "",
    120,
    Strokora::Core::ModuleControl::Toggle,
    std::make_unique<Strokora::Game::HostSkipPlugin>(context))
