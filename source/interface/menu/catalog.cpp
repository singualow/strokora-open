#include "interface/interface.h"
#include <algorithm>

namespace Strokora::Ui {
namespace {
std::optional<MainMenu> mainMenuForPage(std::string_view page) {
    if (page == "enhancements") return MainMenu::Enhancements;
    if (page == "settings") return MainMenu::Settings;
    return std::nullopt;
}

}

std::vector<ModuleMenuBinding> MenuCatalog::pluginBindings(const Core::ModuleAdmin& modules) {
    std::vector<ModuleMenuBinding> result;
    for (const auto& descriptor : modules.descriptors()) {
        const auto menu = mainMenuForPage(descriptor.page);
        if (!menu || descriptor.title.empty())
            continue;
        result.push_back({
            descriptor.id,
            *menu,
            descriptor.title.data(),
            descriptor.description.data(),
            descriptor.warning.data(),
            descriptor.uiOrder,
            descriptor.control});
    }
    std::stable_sort(
        result.begin(), result.end(),
        [](const auto& left, const auto& right) {
            if (left.menu != right.menu)
                return left.menu < right.menu;
            return left.order < right.order;
        });
    return result;
}

std::optional<ModuleMenuBinding> MenuCatalog::find(const Core::ModuleAdmin& modules, Core::ModuleId id) {
    const auto& bindings = pluginBindings(modules);
    const auto found = std::find_if(
        bindings.begin(), bindings.end(),
        [id](const ModuleMenuBinding& binding) {
            return binding.id == id;
        });
    return found == bindings.end() ? std::nullopt : std::optional<ModuleMenuBinding>(*found);
}

}
