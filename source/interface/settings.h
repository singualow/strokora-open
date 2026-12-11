#pragma once

#include "interface/controls.h"

namespace Strokora::Ui::Panels {

class ModuleSettingsPage final {
public:
    explicit ModuleSettingsPage(Core::SettingsPort& port) : _port(port) {}

    void draw(bool editable = true) {
        ImGui::PushStyleColor(ImGuiCol_Text, Theme::palette().onSurface);
        {
            Theme::FontScope font(Theme::ConTextSection);
            ImGui::TextUnformatted("高级设置");
        }
        ImGui::PopStyleColor();
        ImGui::Dummy({0.0f, Theme::dp(10.0f)});
        auto snapshot = _port.snapshot();
        for (auto& setting : snapshot.values)
            setting.editable = setting.editable && editable;
        _view.draw(snapshot, [this](Core::SettingId key, Core::SettingValue value) {
            return _port.submit(key, std::move(value));
        });
    }

private:
    Core::SettingsPort& _port;
    ModuleSettingsView _view;
};

}
