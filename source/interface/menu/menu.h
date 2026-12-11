#pragma once


#include "interface/interface.h"

#include "runtime/contract/options.h"
#include "modules/virtual_layers/contract.h"
#include <string>

namespace Strokora::Ui::Panels {

std::unique_ptr<IPanel> makeEnhancementsPanel(Core::ModuleAdmin& modules, Game::LegacyOptions& options,
    const Game::ShortcutSource& shortcuts, std::unique_ptr<Core::SettingsPort> immersiveSettings,
    std::unique_ptr<Core::SettingsPort> fillSettings,
    std::unique_ptr<Core::SettingsPort> colorSettings,
    std::unique_ptr<Core::SettingsPort> layerSettings, std::unique_ptr<Core::SettingsPort> smoothingSettings,
    std::function<float()> fillPixelScale = {}, std::function<bool()> fullscreenActive = {},
    std::function<Game::VirtualLayers::State()> boardState = {}, Game::VirtualLayers::SwitchRequest switchBoard = {});
std::unique_ptr<IPanel> makeSettingsPanel(Core::ModuleAdmin& modules, Game::ShortcutEditor& shortcuts,
    std::function<bool()> fullscreenActive = {});
std::unique_ptr<IPanel> makeAboutPanel(const Game::RuntimeInfoSource& info);

}
