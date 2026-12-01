#include "interface/menu/menu.h"



#include "imgui.h"

#include <algorithm>
#include <cfloat>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>

namespace Strokora::Ui::Panels {

namespace {

class AboutPanel final : public IPanel {
public:
    explicit AboutPanel(const Game::RuntimeInfoSource& info) : _info(info) {}

    void draw() override {
        Strokora::Ui::Theme::beginCard("##about_runtime", {0, 0});
        Strokora::Ui::Theme::cardHeader(
            "运行状态");
        if (ImGui::BeginTable(
                "##runtime_info", 4,
                ImGuiTableFlags_SizingStretchSame)) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted("当前版本");
            ImGui::PushStyleColor(
                ImGuiCol_Text, Strokora::Ui::Theme::palette().onSurfaceVariant);
            const std::string version = Strokora::Ui::runtimeVersionText();
            {
                Theme::FontScope font(Theme::ConTextDescription);
                ImGui::TextUnformatted(version.c_str());
            }
            ImGui::PopStyleColor();

            ImGui::TableNextColumn();
            ImGui::TextUnformatted("功能状态");
            ImGui::PushStyleColor(
                ImGuiCol_Text, Strokora::Ui::Theme::palette().onSurfaceVariant);
            {
                Theme::FontScope font(Theme::ConTextDescription);
                ImGui::TextWrapped("%s", _info.statusText().c_str());
            }
            ImGui::PopStyleColor();

            ImGui::TableNextColumn();
            ImGui::TextUnformatted("界面框架");
            ImGui::PushStyleColor(
                ImGuiCol_Text, Strokora::Ui::Theme::palette().onSurfaceVariant);
            {
                Theme::FontScope font(Theme::ConTextDescription);
                ImGui::TextUnformatted(IMGUI_VERSION);
            }
            ImGui::PopStyleColor();

            ImGui::TableNextColumn();
            ImGui::TextUnformatted("当前环节");
            ImGui::PushStyleColor(
                ImGuiCol_Text, Strokora::Ui::Theme::palette().onSurfaceVariant);
            {
                Theme::FontScope font(Theme::ConTextDescription);
                ImGui::TextUnformatted(_info.currentSceneText().c_str());
            }
            ImGui::PopStyleColor();

            ImGui::EndTable();
        }
        ImGui::TextUnformatted("咕咕插件开源版 · MIT License");
        Theme::endCard();
    }
private:
    const Game::RuntimeInfoSource& _info;
};
}

std::unique_ptr<IPanel> makeAboutPanel(const Game::RuntimeInfoSource& info) {
    return std::make_unique<AboutPanel>(info);
}

}
