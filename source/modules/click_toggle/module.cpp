#include "runtime/game/module.h"
#include "runtime/defaults.h"

#include <memory>

namespace Strokora::Game {
namespace {

std::unique_ptr<Core::IModule> createClickToggle(
    const Core::ModuleServices&) {
    return std::make_unique<Core::IModule>();
}

}
}

STROKORA_MODULE_ENTRY(
    Core::ActivationPolicy::Toggle,
    Core::PersistencePolicy::Persistent,
    Strokora::SwitchDefaults::ClickToggleEnabled,
    20,
    Capability::None,
    "settings",
    "右键显示界面",
    "在非画布区域用右键显示或隐藏插件界面",
    "",
    20,
    Strokora::Core::ModuleControl::Toggle,
    Strokora::Game::createClickToggle(context))
