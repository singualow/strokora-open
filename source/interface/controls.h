#pragma once

#include "interface/interface.h"
#include "interface/integer.h"
#include "runtime/module.h"
#include "imgui.h"

#include <functional>
#include <map>
#include <optional>
#include <string>

namespace Strokora::Ui {

class ModuleSettingsView final {
public:
    using Submit = std::function<Core::Result(Core::SettingId, Core::SettingValue)>;

    explicit ModuleSettingsView(std::optional<Core::SettingId> helpSetting = std::nullopt)
        : _helpSetting(helpSetting) {}

    void draw(const Core::SettingsSnapshot& snapshot, const Submit& submit,
        const std::function<float(Core::SettingId)>& lengthScale = {},
        const std::function<const char*(Core::SettingId)>& titleNote = {}) {
        for (const auto& setting : snapshot.values) {
            const auto& definition = setting.definition;
            const std::string id = "##module_setting_" + std::string(definition.owner.name()) +
                "_" + std::to_string(definition.id.value);
            const auto previousError = _errors.find(id);
            if (previousError != _errors.end() && previousError->second.revision != snapshot.revision)
                _errors.erase(previousError);
            const std::string label(definition.label);
            bool changed = false;
            Core::SettingValue proposed = setting.value;
            const char* reason = setting.pending ? "设置正在应用" : setting.error.c_str();
            const bool editable = setting.editable && !setting.pending;
            const char* note = titleNote ? titleNote(definition.id) : nullptr;
            const bool hasNote = note && note[0];
            if (definition.type == Core::SettingType::Boolean && std::holds_alternative<bool>(proposed)) {
                const bool showHelp = _helpSetting == definition.id && !definition.description.empty();
                PanelWidgets::TextSpans help;
                if (showHelp)
                    help.push_back({definition.description, Theme::palette().helpText});
                changed = PanelWidgets::toggleRow(label.c_str(), help, id.c_str(),
                    &std::get<bool>(proposed), Theme::palette().primary, editable, reason,
                    Theme::palette().onSurface, showHelp, note);
            } else if (definition.type == Core::SettingType::Integer && std::holds_alternative<int>(proposed)) {
                PanelWidgets::integerSlider(id.c_str(), label.c_str(), std::get<int>(proposed),
                    definition.minimum, definition.maximum, editable, reason, [&](int value) {
                        proposed = value;
                        changed = true;
                    }, lengthScale ? lengthScale(definition.id) : -1.0f);
            }
            if (changed) {
                const auto result = submit(definition.id, std::move(proposed));
                if (result) _errors.erase(id);
                else _errors[id] = {snapshot.revision, result.message};
            }
            const auto rejected = _errors.find(id);
            if (!hasNote && (!setting.error.empty() || rejected != _errors.end())) {
                ImGui::PushStyleColor(ImGuiCol_Text, Theme::palette().bad);
                ImGui::TextWrapped("%s", !setting.error.empty() ? setting.error.c_str() : rejected->second.message.c_str());
                ImGui::PopStyleColor();
            }
        }
    }

private:
    struct Rejection { std::uint64_t revision; std::string message; };
    std::optional<Core::SettingId> _helpSetting;
    std::map<std::string, Rejection> _errors;
};

}
