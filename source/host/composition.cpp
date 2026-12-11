#include "interface/interface.h"
#include "interface/menu/menu.h"
#include "runtime/runtime.h"
#include "modules/fill_management/contract.h"
#include "modules/lobby_fullscreen/contract.h"

#include <iterator>
#include <utility>


namespace Strokora::Ui {

using Panels::PanelDefinition;
using Panels::PanelIcon;

void MenuCatalog::registerMenus(ClickGui& gui) {
    const PanelDefinition panels[] = {
        {
            {
                "enhancements",
                "增强",
                "绘画增强",
                PanelIcon::Enhancements,
            },
            +[]() -> std::unique_ptr<Panels::IPanel> {
                return Panels::makeEnhancementsPanel(Game::ModuleRuntime::moduleAdmin(), Game::ModuleRuntime::legacyOptions(),
                    Game::ModuleRuntime::shortcutEditor(), Game::ModuleRuntime::makeSettingsPort(Core::ModuleIds::ConImmersiveMode),
                    Game::ModuleRuntime::makeSettingsPort(Core::ModuleIds::ConFillManagement),
                    Game::ModuleRuntime::makeSettingsPort(Core::ModuleIds::ConColorMixing),
                    Game::ModuleRuntime::makeSettingsPort(Core::ModuleIds::ConNativeLayers),
                    Game::ModuleRuntime::makeSettingsPort(Core::ModuleIds::ConStrokeSmoothing), Game::FillManagement::tolerancePixelsPerUnit,
                    Game::LobbyFullscreen::isActive,
                    Game::VirtualLayers::state, Game::VirtualLayers::request);
            },
        },
        {
            {
                "settings",
                "设置",
                "设置",
                PanelIcon::Settings,
            },
            +[]() { return Panels::makeSettingsPanel(Game::ModuleRuntime::moduleAdmin(), Game::ModuleRuntime::shortcutEditor(),
                Game::LobbyFullscreen::isActive); },
        },
        {
            {
                "about",
                "关于",
                "关于",
                PanelIcon::About,
            },
            +[]() { return Panels::makeAboutPanel(Game::ModuleRuntime::runtimeInfo()); },
        },
    };
    gui.bindRuntimeViews(Game::ModuleRuntime::runtimeInfo(), Game::ModuleRuntime::shortcutEditor(),
        Game::ModuleRuntime::rightClickPolicy());
    for (const auto& panel : panels)
        gui.addPanel(panel);
}

}
