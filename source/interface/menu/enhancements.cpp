#include "interface/menu/menu.h"
#include "interface/settings.h"
#include <cstdio>
#include "modules/fill_management/internal.h"
#include "modules/color_mixing/internal.h"
#include "modules/native_layers/contract/settings.h"
#include "modules/lobby_fullscreen/contract.h"

#include "imgui.h"

#include <algorithm>
#include <array>
#include <cfloat>
#include <string>
#include <string_view>
#include <functional>
#include <optional>
#include <utility>

namespace Strokora::Ui::Panels {

namespace {

enum class EnhancementPage {
    Overview,
    NativeLayers,
    Immersive,
    PenPressure,
    FillManagement,
    ColorMixing,
    StrokeSmoothing,
};

class PanelEnhancements final : public IPanel {
public:
    PanelEnhancements(Core::ModuleAdmin& modules, Game::LegacyOptions& options,
            const Game::ShortcutSource& shortcuts, std::unique_ptr<Core::SettingsPort> immersiveSettings,
            std::unique_ptr<Core::SettingsPort> fillSettings,
            std::unique_ptr<Core::SettingsPort> colorSettings,
            std::unique_ptr<Core::SettingsPort> layerSettings, std::unique_ptr<Core::SettingsPort> smoothingSettings,
            std::function<float()> fillPixelScale, std::function<bool()> fullscreenActive,
            std::function<Game::VirtualLayers::State()> boardState, Game::VirtualLayers::SwitchRequest switchBoard)
        : _immersiveSettings(std::move(immersiveSettings)), _immersivePage(*_immersiveSettings),
          _fillSettings(std::move(fillSettings)),
          _colorSettings(std::move(colorSettings)), _layerSettings(std::move(layerSettings)),
          _smoothingSettings(std::move(smoothingSettings)), _smoothingPage(*_smoothingSettings),
          _modules(modules), _options(options), _shortcuts(shortcuts), _fillPixelScale(std::move(fillPixelScale)),
          _fullscreenActive(std::move(fullscreenActive)), _boardState(std::move(boardState)), _switchBoard(std::move(switchBoard)) {}

    bool drawPageHeader(ImVec2 position) override {
        if (_page == EnhancementPage::Overview)
            return false;

        const char* current = "快速取色与混色";
        if (_page == EnhancementPage::NativeLayers)
            current = "分层图层控制";
        else if (_page == EnhancementPage::Immersive)
            current = "一键沉浸式绘画";
        else if (_page == EnhancementPage::PenPressure)
            current = "数位板压感增强";
        else if (_page == EnhancementPage::FillManagement)
            current = "油漆桶涂色优化";
        else if (_page == EnhancementPage::StrokeSmoothing)
            current = "抑制线条抖动";
        return true;
    }

    bool canReturnToParentPage() const override {
        return _page != EnhancementPage::Overview;
    }

    void returnToParentPage() override {
        _page = EnhancementPage::Overview;
        _scrollTarget = _overviewScroll;
    }

    void onNavigationSelected() override {
        _overviewScroll = 0.0f;
        returnToParentPage();
    }

    void draw() override {
        _fullscreenActiveForFrame = _fullscreenActive && _fullscreenActive();
        if (_scrollTarget >= 0.0f) {
            ImGui::SetScrollY(Theme::dp(_scrollTarget));
            _scrollTarget = -1.0f;
        }
        if (_page == EnhancementPage::PenPressure) {
            drawPenPressureSettings();
            return;
        }
        if (_page == EnhancementPage::NativeLayers) {
            drawNativeLayerSettings();
            return;
        }
        if (_page == EnhancementPage::Immersive) {
            _immersivePage.draw(isModuleEnabled(Core::ModuleIds::ConImmersiveMode));
            return;
        }
        if (_page == EnhancementPage::ColorMixing) {
            drawColorMixingSettings();
            return;
        }
        if (_page == EnhancementPage::FillManagement) {
            drawFillManagementSettings();
            return;
        }
        if (_page == EnhancementPage::StrokeSmoothing) {
            _smoothingPage.draw(isModuleEnabled(Core::ModuleIds::ConStrokeSmoothing));
            return;
        }
        const auto statuses = _modules.statuses();
        const auto board = _boardState ? _boardState() : Game::VirtualLayers::State{};
        if (_fullscreenRequestPending) {
            const auto current = _modules.status(Core::ModuleIds::ConLobbyFullscreen);
            if (!current || !current->isAvailable() ||
                current->isEnabled() == _fullscreenRequestedValue || !current->error.empty())
                _fullscreenRequestPending = false;
        }
        if (!_bindings) _bindings = MenuCatalog::pluginBindings(_modules);
        const auto& bindings = *_bindings;
        const auto layerSettings = _layerSettings->snapshot();
        const auto layerToggle = std::find_if(layerSettings.values.begin(), layerSettings.values.end(),
            [](const auto& setting) { return setting.definition.id == Game::NativeLayerSettings::ConEnabled.id; });
        const char* groupTitles[] = {"绘画工具", "画布与交互", "对局辅助"};
        for (int group = 0; group < 3; ++group) {
            const auto belongs = [group](const ModuleMenuBinding& binding) {
                return binding.menu == MainMenu::Enhancements && groupFor(binding.id) == group;
            };
            if (std::none_of(bindings.begin(), bindings.end(), belongs)) continue;
            Theme::cardHeader(groupTitles[group]);
            const std::string listId = "##enhancement_group_" + std::to_string(group);
            PanelWidgets::beginList(listId.c_str());
            for (const auto& binding : bindings) {
                if (!belongs(binding)) continue;
                const auto description =
                    descriptionWithCurrentShortcuts(binding);
                const auto status = std::find_if(
                    statuses.begin(), statuses.end(),
                    [&binding](const Core::ModuleStatus& candidate) {
                        return candidate.descriptor.id == binding.id;
                    });
                const bool suspended = fullscreenActive() && binding.id == Core::ModuleIds::ConCanvasTransform;
                const bool isAvailable = status != statuses.end() &&
                    status->isAvailable() && !suspended &&
                    !(binding.id == Core::ModuleIds::ConLobbyFullscreen && _fullscreenRequestPending);
                bool isEnabled = status != statuses.end() &&
                    status->isEnabled() && !suspended;
                if (binding.id == Core::ModuleIds::ConFillManagement)
                    isEnabled = _fillSettings->snapshot().valueOr(Game::FillSettings::ConEnabled, true);
                if (binding.id == Core::ModuleIds::ConNativeLayers)
                    isEnabled = layerSettings.valueOr(Game::NativeLayerSettings::ConEnabled, true);
                const std::string toggleId =
                    "##plugin_" +
                    std::string(Core::moduleIdName(binding.id));
                const bool hasWarning = binding.warning &&
                    binding.warning[0] != '\0';
                const char* error = status == statuses.end()
                    ? "插件尚未完成注册"
                    : status->error.c_str();
                const bool isToggleAvailable = isAvailable && (binding.id != Core::ModuleIds::ConNativeLayers ||
                    (layerToggle != layerSettings.values.end() && layerToggle->editable && !layerToggle->pending && !board.pending));
                if (binding.id == Core::ModuleIds::ConNativeLayers && layerToggle != layerSettings.values.end() && !layerToggle->error.empty())
                    error = layerToggle->error.c_str();
                bool isAdvancedPressed = false;
                const auto destination = pageFor(binding.id);
                const bool hasAdvancedSettings = destination != EnhancementPage::Overview;
                const bool hasChanged = hasAdvancedSettings
                    ? Strokora::Ui::PanelWidgets::toggleRowWithAction(
                          binding.title,
                          toggleId.c_str(),
                          &isEnabled,
                          &isAdvancedPressed,
                          Strokora::Ui::Theme::palette().primary,
                          isToggleAvailable,
                          error,
                          binding.id == Core::ModuleIds::ConStrokeSmoothing ||
                                  binding.id == Core::ModuleIds::ConImmersiveMode
                              ? description : PanelWidgets::TextSpans{})
                    : Strokora::Ui::PanelWidgets::toggleRow(
                          binding.title,
                          description,
                          toggleId.c_str(),
                          &isEnabled,
                          Strokora::Ui::Theme::palette().primary,
                          isAvailable,
                          error, Theme::palette().onSurface,
                          !hasWarning && (binding.id == Core::ModuleIds::ConCanvasTransform ||
                          binding.id == Core::ModuleIds::ConSketchbookLayers ||
                          binding.id == Core::ModuleIds::ConStraightLines ||
                          binding.id == Core::ModuleIds::ConBrushControls ||
                          binding.id == Core::ModuleIds::ConReconnectDrawing ||
                          binding.id == Core::ModuleIds::ConHostSkip ||
                          binding.id == Core::ModuleIds::ConCanvasMask ||
                          binding.id == Core::ModuleIds::ConEndingGuard),
                          suspended ? Game::LobbyFullscreen::ConSuspendedReason : nullptr);
                if (hasChanged) {
                    if (binding.id == Core::ModuleIds::ConNativeLayers && board.preferred && _switchBoard) {
                        requestBoardChange(Game::VirtualLayers::SwitchSetting::Master, isEnabled, board);
                    } else if (binding.id == Core::ModuleIds::ConLobbyFullscreen && isEnabled) {
                        _openFullscreenConfirmation = true;
                        _requestError.clear();
                    } else {
                        const bool accepted = binding.id == Core::ModuleIds::ConFillManagement
                            ? static_cast<bool>(_fillSettings->submit(Game::FillSettings::ConEnabled.id, isEnabled))
                            : binding.id == Core::ModuleIds::ConNativeLayers
                            ? static_cast<bool>(_layerSettings->submit(Game::NativeLayerSettings::ConEnabled.id, isEnabled))
                            : _modules.setEnabled(binding.id, isEnabled);
                        if (!accepted)
                            _requestError = "功能开关未被接受，请检查模块状态后重试";
                        else
                            _requestError.clear();
                        if (accepted && binding.id == Core::ModuleIds::ConLobbyFullscreen) {
                            _fullscreenRequestPending = true;
                            _fullscreenRequestedValue = isEnabled;
                        }
                    }
                }
                if (isAdvancedPressed) {
                    _overviewScroll = ImGui::GetScrollY() / Theme::dpiScale();
                    _page = destination;
                    _scrollTarget = 0.0f;
                }
            }
            PanelWidgets::endList();
        }
        drawFullscreenConfirmation();
        drawBoardConfirmation(board);
        if (!_requestError.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, Theme::palette().bad);
            ImGui::TextWrapped("%s", _requestError.c_str());
            ImGui::PopStyleColor();
        }
    }

private:
    static int groupFor(Core::ModuleId id) {
        if (id == Core::ModuleIds::ConMinimumPlayers ||
            id == Core::ModuleIds::ConReconnectDrawing || id == Core::ModuleIds::ConHostSkip ||
            id == Core::ModuleIds::ConEndingGuard || id == Core::ModuleIds::ConCanvasMask) return 2;
        if (id == Core::ModuleIds::ConImmersiveMode || id == Core::ModuleIds::ConColorMixing ||
            id == Core::ModuleIds::ConLegacyBrush || id == Core::ModuleIds::ConCanvasTransform || id == Core::ModuleIds::ConSketchbookLayers ||
            id == Core::ModuleIds::ConLobbyFullscreen) return 1;
        return 0;
    }
    static EnhancementPage pageFor(Core::ModuleId id) {
        if (id == Core::ModuleIds::ConNativeLayers) return EnhancementPage::NativeLayers;
        if (id == Core::ModuleIds::ConImmersiveMode) return EnhancementPage::Immersive;
        if (id == Core::ModuleIds::ConPenPressure) return EnhancementPage::PenPressure;
        if (id == Core::ModuleIds::ConFillManagement) return EnhancementPage::FillManagement;
        if (id == Core::ModuleIds::ConColorMixing) return EnhancementPage::ColorMixing;
        if (id == Core::ModuleIds::ConStrokeSmoothing) return EnhancementPage::StrokeSmoothing;
        return EnhancementPage::Overview;
    }
    std::string _requestError;
    bool _openFullscreenConfirmation = false;
    bool _fullscreenRequestPending = false;
    bool _fullscreenRequestedValue = false;
    bool fullscreenActive() const { return _fullscreenActiveForFrame; }
    void requestBoardChange(Game::VirtualLayers::SwitchSetting setting, bool value, const Game::VirtualLayers::State& board) {
        _boardSetting = setting;
        _targetBoard = value;
        _boardTicket = board.ticket;
        _requestError.clear();
        if (board.ticket) _openBoardConfirmation = true;
        else if (!_switchBoard(setting, value, 0)) _requestError = "画板状态已变化，请重新选择";
    }
    void drawBoardConfirmation(const Game::VirtualLayers::State& board) {
        const char* title = _targetBoard ? "切换到虚拟画板？" : "切换到原生三层画板？";
        if (_openBoardConfirmation) { ImGui::OpenPopup(title); _openBoardConfirmation=false; }
        if (!ImGui::IsPopupOpen(title)) return;
        const float width = std::min(Theme::dp(560.0f),ImGui::GetMainViewport()->WorkSize.x-Theme::dp(32.0f));
        ImGui::SetNextWindowSize({width,0},ImGuiCond_Always);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,Theme::dp({24.0f,24.0f}));
        Theme::FontScope bodyFont(Theme::ConTextBody);
        if (ImGui::BeginPopupModal(title,nullptr,ImGuiWindowFlags_NoTitleBar|ImGuiWindowFlags_AlwaysAutoResize)) {
            Theme::cardHeader(title);
            ImGui::TextWrapped("切换会立即清空当前画布的所有图层，包括隐藏图层，并清除撤销和重做记录。此操作无法撤销。");
            ImGui::Dummy({0,Theme::dp(14.0f)});
            if (board.ticket!=_boardTicket) { _requestError="画作或内容已变化，请重新确认切换"; ImGui::CloseCurrentPopup(); }
            ImGui::BeginDisabled(board.pending || board.ticket!=_boardTicket);
            if (Theme::primaryButton("清空并切换")) {
                if (!_switchBoard || !_switchBoard(_boardSetting,_targetBoard,_boardTicket)) _requestError="画布已变化，请重新确认切换";
                else _requestError.clear();
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndDisabled();
            ImGui::SameLine(0,Theme::dp(16.0f));
            if (Theme::ghostButton("取消") || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        ImGui::PopStyleVar();
    }

    void drawFullscreenConfirmation() {
        constexpr const char* ConTitle = "启用茶绘全屏绘画？";
        if (_openFullscreenConfirmation) {
            ImGui::OpenPopup(ConTitle);
            _openFullscreenConfirmation = false;
        }
        const float popupWidth = std::min(Theme::dp(560.0f),
            ImGui::GetMainViewport()->WorkSize.x - Theme::dp(32.0f));
        ImGui::SetNextWindowSize({popupWidth, 0}, ImGuiCond_Always);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, Theme::dp({24.0f, 24.0f}));
        Theme::FontScope bodyFont(Theme::ConTextBody);
        if (ImGui::BeginPopupModal(ConTitle, nullptr,
                ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize)) {
            Theme::cardHeader(ConTitle);
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x);
            ImGui::TextWrapped("%s", Game::LobbyFullscreen::ConConfirmation);
            const std::string menuShortcut = Game::shortcutBindingText(_shortcuts.shortcut(Game::ShortcutId::ToggleUi));
            ImGui::TextWrapped("按 %s 还能打开或收起插件。", menuShortcut.c_str());
            ImGui::PopTextWrapPos();
            ImGui::Dummy({0, Theme::dp(14.0f)});
            const auto status = _modules.status(Core::ModuleIds::ConLobbyFullscreen);
            ImGui::BeginDisabled(!status || !status->isAvailable() || status->isEnabled() || _fullscreenRequestPending);
            if (Theme::primaryButton("确认开启")) {
                if (!_modules.setEnabled(Core::ModuleIds::ConLobbyFullscreen, true))
                    _requestError = "茶绘全屏绘画开关未被接受，请检查模块状态后重试";
                else {
                    _requestError.clear();
                    _fullscreenRequestPending = true;
                    _fullscreenRequestedValue = true;
                }
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndDisabled();
            ImGui::SameLine(0, Theme::dp(16.0f));
            if (Theme::ghostButton("取消") || ImGui::IsKeyPressed(ImGuiKey_Escape))
                ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        ImGui::PopStyleVar();
    }
    std::string shortcutGroup(
            Game::ShortcutId first,
            Game::ShortcutId second,
            Game::ShortcutId third,
            bool collapseCommonModifiers) {
        const auto label = [this](Game::ShortcutId id) {
            return Game::shortcutBindingText(
                _shortcuts.shortcut(id));
        };
        const std::array<std::string, 3> labels{
            label(first), label(second), label(third)};
        if (collapseCommonModifiers) {
            const auto split = [](const std::string& value) {
                const std::size_t separator = value.rfind(" + ");
                return separator == std::string::npos
                    ? std::pair<std::string, std::string>{"", value}
                    : std::pair<std::string, std::string>{
                        value.substr(0, separator + 3),
                        value.substr(separator + 3)};
            };
            const auto firstParts = split(labels[0]);
            const auto secondParts = split(labels[1]);
            const auto thirdParts = split(labels[2]);
            if (!firstParts.first.empty() &&
                firstParts.first == secondParts.first &&
                firstParts.first == thirdParts.first) {
                return firstParts.first + firstParts.second + " " +
                    secondParts.second + " " + thirdParts.second;
            }
        }
        return labels[0] + " / " + labels[1] + " / " + labels[2];
    }

    Strokora::Ui::PanelWidgets::TextSpans
    descriptionWithCurrentShortcuts(
            const ModuleMenuBinding& binding) {
        const auto shortcut = [this](Game::ShortcutId id) {
            return Game::shortcutBindingText(
                _shortcuts.shortcut(id));
        };
        const auto appendShortcut = [&binding, &shortcut](
                Game::ShortcutId id,
                const char* action) {
            return Strokora::Ui::PanelWidgets::TextSpans{
                {binding.description,
                 Strokora::Ui::Theme::palette().onSurfaceMuted},
                {"，按  ", Strokora::Ui::Theme::palette().onSurfaceMuted},
                {shortcut(id), Strokora::Ui::Theme::palette().shortcutText, true},
                {std::string("  ") + action,
                 Strokora::Ui::Theme::palette().onSurfaceMuted},
            };
        };

        switch (binding.id) {
        case Core::ModuleIds::ConCanvasTransform:
            return {
                {binding.description,
                 Strokora::Ui::Theme::palette().onSurfaceMuted},
            };
        case Core::ModuleIds::ConPenPressure:
            return appendShortcut(
                Game::ShortcutId::TogglePressure,
                "开关压感");
        case Core::ModuleIds::ConImmersiveMode:
            return {
                {"接龙或漫画绘画时按下 ", Strokora::Ui::Theme::palette().onSurfaceMuted},
                {shortcut(Game::ShortcutId::ToggleImmersive),
                 Strokora::Ui::Theme::palette().shortcutText, true},
                {" 进入沉浸绘画模式", Strokora::Ui::Theme::palette().onSurfaceMuted},
            };
        case Core::ModuleIds::ConBrushControls:
            return {
                {"滚轮调节粗细，按 ",
                 Strokora::Ui::Theme::palette().onSurfaceMuted},
                {shortcutGroup(
                     Game::ShortcutId::LoadBrushSlot1,
                     Game::ShortcutId::LoadBrushSlot2,
                     Game::ShortcutId::LoadBrushSlot3,
                     false),
                 Strokora::Ui::Theme::palette().shortcutText, true},
                {" 切换，按 ", Strokora::Ui::Theme::palette().onSurfaceMuted},
                {shortcutGroup(
                     Game::ShortcutId::SaveBrushSlot1,
                     Game::ShortcutId::SaveBrushSlot2,
                     Game::ShortcutId::SaveBrushSlot3,
                     true),
                 Strokora::Ui::Theme::palette().shortcutText, true},
                {" 保存尺寸，同时扩大笔刷范围",
                 Strokora::Ui::Theme::palette().onSurfaceMuted},
            };
        case Core::ModuleIds::ConStraightLines:
            return {
                {"按住 ", Strokora::Ui::Theme::palette().onSurfaceMuted},
                {shortcut(Game::ShortcutId::StraightLine),
                 Strokora::Ui::Theme::palette().shortcutText, true},
                {" 落笔，以当前画笔粗细画出一条直线",
                 Strokora::Ui::Theme::palette().onSurfaceMuted},
            };
        case Core::ModuleIds::ConCanvasMask:
            return {
                {"按 ", Theme::palette().onSurfaceMuted},
                {shortcut(Game::ShortcutId::ToggleCanvasMask), Theme::palette().shortcutText, true},
                {" 一键遮挡接龙展示的画布，再按一次恢复", Theme::palette().onSurfaceMuted},
            };
        case Core::ModuleIds::ConHostSkip:
            return {
                {"按 ", Strokora::Ui::Theme::palette().onSurfaceMuted},
                {shortcut(Game::ShortcutId::HostSkip),
                 Strokora::Ui::Theme::palette().shortcutText, true},
                {" 跳过当前展示，直接查看下一幅作品",
                 Strokora::Ui::Theme::palette().onSurfaceMuted},
            };
        default:
            return {{
                binding.description,
                Strokora::Ui::Theme::palette().onSurfaceMuted}};
        }
    }

    static void drawAdvancedHeading() {
        ImGui::PushStyleColor(
            ImGuiCol_Text,
            Strokora::Ui::Theme::palette().onSurface);
        {
            Theme::FontScope font(Theme::ConTextSection);
            ImGui::TextUnformatted("高级设置");
        }
        ImGui::PopStyleColor();
        ImGui::Dummy({0.0f, Strokora::Ui::Theme::dp(10.0f)});
    }

    bool isModuleEnabled(Core::ModuleId id) const {
        const auto status = _modules.status(id);
        return status && status->isEnabled();
    }

    void drawDefaultLayer(const Core::SettingState& state, std::uint64_t revision, bool reversed) {
        if (_defaultLayerErrorRevision != revision) _defaultLayerError.clear();
        PanelWidgets::beginRow("##module_setting_native_layers_4.row");
        {
            Theme::FontScope font(Theme::ConTextBody);
            const auto start = ImGui::GetCursorScreenPos();
            const float right = start.x + ImGui::GetContentRegionAvail().x;
            const float height = std::max(ImGui::GetFontSize(), Theme::dp(28));
            ImGui::SetCursorScreenPos({start.x, start.y + (height - ImGui::GetFontSize()) * 0.5f});
            ImGui::TextUnformatted(state.definition.label.c_str());
            const char* choices[] = {"图层 1", "图层 2", "图层 3"};
            const int selected = std::clamp(std::get<int>(state.value), 1, 3);
            const bool editable = state.editable && !state.pending;
            ImGui::BeginDisabled(!editable);
            ImGui::PushID("native_layer_default");
            constexpr float ConChoiceWidth = 78, ConChoiceGap = 8;
            const float left = right - Theme::dp(ConChoiceWidth * 3 + ConChoiceGap * 2);
            for (int index = 0; index < 3; ++index) {
                const int layerId = reversed ? 3 - index : index + 1;
                ImGui::PushID(index);
                ImGui::SetCursorScreenPos({left + Theme::dp(index * (ConChoiceWidth + ConChoiceGap)), start.y});
                const ImVec2 size{ConChoiceWidth, height / Theme::dpiScale()};
                const bool pressed = selected == layerId
                    ? Theme::primaryButton(choices[index], size)
                    : Theme::ghostButton(choices[index], size);
                if (pressed && selected != layerId) {
                    const auto result = _layerSettings->submit(state.definition.id, layerId);
                    _defaultLayerError = result ? std::string{} : result.message;
                    _defaultLayerErrorRevision = revision;
                }
                ImGui::PopID();
            }
            ImGui::PopID();
            ImGui::EndDisabled();
            ImGui::SetCursorScreenPos({start.x, start.y + height});
            ImGui::Dummy({0, 0});
            const auto& error = state.error.empty() ? _defaultLayerError : state.error;
            if (!error.empty()) {
                ImGui::PushStyleColor(ImGuiCol_Text, Theme::palette().bad);
                ImGui::TextWrapped("%s", error.c_str());
                ImGui::PopStyleColor();
            }
        }
        PanelWidgets::endRow();
    }

    void drawNativeLayerSettings() {
        const auto status = _modules.status(Core::ModuleIds::ConNativeLayers);
        const bool available = status && status->isAvailable();
        const char* error = status ? status->error.c_str() : "插件尚未完成注册";
        drawAdvancedHeading();
        auto settings = _layerSettings->snapshot();
        const bool enabled = settings.valueOr(Game::NativeLayerSettings::ConEnabled, true);
        const bool panelEnabled = settings.valueOr(Game::NativeLayerSettings::ConPanelEnabled, true);
        const bool masterEditable = std::any_of(settings.values.begin(), settings.values.end(), [](const auto& setting) {
            return setting.definition.id == Game::NativeLayerSettings::ConEnabled.id && setting.editable && !setting.pending;
        });
        const auto board = _boardState ? _boardState() : Game::VirtualLayers::State{};
        const auto virtualStatus = _modules.status(Core::ModuleIds::ConVirtualLayers);
        bool useVirtual = board.preferred;
        if (PanelWidgets::toggleRow("使用虚拟图层", "##plugin_virtual_layers", &useVirtual, Theme::palette().primary,
                available && enabled && masterEditable && virtualStatus && virtualStatus->isEnabled() && _switchBoard && !board.pending, error))
            requestBoardChange(Game::VirtualLayers::SwitchSetting::Virtual, useVirtual, board);
        settings.values.erase(std::remove_if(settings.values.begin(), settings.values.end(), [](const auto& setting) {
            return setting.definition.id == Game::NativeLayerSettings::ConEnabled.id;
        }), settings.values.end());
        for (auto& setting : settings.values)
            setting.editable = setting.editable && available && enabled &&
                (setting.definition.id != Game::NativeLayerSettings::ConCollapsed.id || panelEnabled);
        const auto defaultLayer = std::find_if(settings.values.begin(), settings.values.end(), [](const auto& setting) {
            return setting.definition.id == Game::NativeLayerSettings::ConDefaultLayer.id;
        });
        std::optional<Core::SettingState> defaultLayerSetting;
        if (defaultLayer != settings.values.end()) {
            defaultLayerSetting = *defaultLayer;
            settings.values.erase(defaultLayer);
        }
        _layerView.draw(settings, [this](Core::SettingId key, Core::SettingValue value) {
            return _layerSettings->submit(key, std::move(value));
        });
        bool numbers = _options.config(Core::ModuleIds::ConNativeLayers, Game::ConfigKey::VirtualLayerNumberShortcuts).value_or(true);
        if (PanelWidgets::toggleRow("使用数字键选择图层", "##virtual_layer_number_shortcuts", &numbers, Theme::palette().primary, available && enabled, error))
            _options.config(Core::ModuleIds::ConNativeLayers, Game::ConfigKey::VirtualLayerNumberShortcuts, numbers);
        bool reverse = _options.config(Core::ModuleIds::ConNativeLayers, Game::ConfigKey::VirtualLayerReverseNumberShortcuts).value_or(false);
        if (PanelWidgets::toggleRow("数字键倒序选择图层", "##virtual_layer_reverse_number_shortcuts", &reverse, Theme::palette().primary, available && enabled && numbers, error))
            _options.config(Core::ModuleIds::ConNativeLayers, Game::ConfigKey::VirtualLayerReverseNumberShortcuts, reverse);
        if (defaultLayerSetting)
            drawDefaultLayer(*defaultLayerSetting, settings.revision,
                _options.config(Core::ModuleIds::ConNativeLayers, Game::ConfigKey::VirtualLayerReverseNumberShortcuts).value_or(false));
        drawBoardConfirmation(board);
        if (!_requestError.empty()) ImGui::TextWrapped("%s", _requestError.c_str());
        else if (board.hasError) ImGui::TextWrapped("%s", board.status.c_str());
    }


    void drawFillManagementSettings() {
        drawAdvancedHeading();
        const auto parent = _modules.status(Core::ModuleIds::ConFillManagement);
        auto settings = _fillSettings->snapshot();
        const bool enabled = settings.valueOr(Game::FillSettings::ConEnabled, true);
        const bool vector = settings.valueOr(Game::FillSettings::ConVector, true);
        settings.values.erase(std::remove_if(settings.values.begin(), settings.values.end(), [](const auto& setting) {
            return setting.definition.id == Game::FillSettings::ConEnabled.id;
        }), settings.values.end());
        for (auto& setting : settings.values) {
            setting.editable = setting.editable && parent && parent->isAvailable() && parent->isEnabled() && enabled &&
                (setting.definition.id != Game::FillSettings::ConGapTolerance.id || (vector && !fullscreenActive()));
            if (fullscreenActive() && (setting.definition.id == Game::FillSettings::ConVector.id ||
                    setting.definition.id == Game::FillSettings::ConDrag.id)) {
                setting.value = false;
                setting.editable = false;
            }
        }
        _fillView.draw(settings, [this](Core::SettingId key, Core::SettingValue value) {
            return _fillSettings->submit(key, std::move(value));
        }, [this](Core::SettingId key) {
            return key == Game::FillSettings::ConGapTolerance.id ? (_fillPixelScale ? _fillPixelScale() : 0.0f) : -1.0f;
        }, [this](Core::SettingId key) {
            return fullscreenActive() && (key == Game::FillSettings::ConVector.id || key == Game::FillSettings::ConDrag.id)
                ? Game::LobbyFullscreen::ConSuspendedReason : nullptr;
        });
    }

    std::unique_ptr<Core::SettingsPort> _immersiveSettings;
    ModuleSettingsPage _immersivePage;
    std::unique_ptr<Core::SettingsPort> _fillSettings;
    ModuleSettingsView _fillView{Game::FillSettings::ConVector.id};
    ModuleSettingsView _layerView, _colorView;
    std::string _defaultLayerError;
    std::uint64_t _defaultLayerErrorRevision = 0;
    std::unique_ptr<Core::SettingsPort> _colorSettings, _layerSettings;
    std::unique_ptr<Core::SettingsPort> _smoothingSettings;
    ModuleSettingsPage _smoothingPage;

    void drawPenPressureSettings() {
        const auto status = _modules.status(Core::ModuleIds::ConPenPressure);
        const bool editable = status && status->isEnabled();
        const char* error = status ? status->error.c_str() : "插件尚未完成注册";
        drawAdvancedHeading();

        drawPressureConfig(
            "起笔圆润化修正",
            "##pen_pressure_optimize_start",
            Game::ConfigKey::PenPressureOptimizeStart,
            editable,
            error);
        drawPressureConfig(
            "收笔圆润化修正",
            "##pen_pressure_optimize_end",
            Game::ConfigKey::PenPressureOptimizeEnd,
            editable,
            error);
        drawPressureConfig(
            "防止收笔出现缝隙",
            "##pen_pressure_fill_end_gap",
            Game::ConfigKey::PenPressureFillEndGap,
            editable,
            error);
        drawPressureConfig(
            "忽略单次点击形成的圆点",
            "##pen_pressure_ignore_single_click",
            Game::ConfigKey::PenPressureIgnoreSingleClick,
            editable,
            error);

    }

    void drawPressureConfig(
        const char* title,
        const char* id,
        Game::ConfigKey key,
        bool editable,
        const char* error) {
        bool isEnabled = _options.config(
            Core::ModuleIds::ConPenPressure,
            key).value_or(true);
        if (Strokora::Ui::PanelWidgets::toggleRow(
                title,
                id,
                &isEnabled,
                Strokora::Ui::Theme::palette().primary,
                editable,
                error)) {
            _options.config(
                Core::ModuleIds::ConPenPressure,
                key,
                isEnabled);
        }
    }

    void drawColorMixingSettings() {
        const auto status = _modules.status(
            Core::ModuleIds::ConColorMixing);
        const bool isAvailable = status && status->isAvailable() && status->isEnabled();
        const bool pickingAvailable = isAvailable && !fullscreenActive();
        const char* error = status && !status->isEnabled() ? "请先开启快速取色与混色" : status
            ? status->error.c_str()
            : "插件尚未完成注册";

        drawAdvancedHeading();

        const auto paletteSettings = _colorSettings->snapshot();
        bool quickPalette = paletteSettings.valueOr(Game::ColorMixing::ConQuickPalette, Strokora::SwitchDefaults::QuickPaletteEnabled);
        const PanelWidgets::TextSpans paletteDescription{
            {"在当前画笔位置快速打开游戏自带调色盘  ", Theme::palette().onSurfaceMuted},
            {Game::shortcutBindingText(_shortcuts.shortcut(Game::ShortcutId::ToggleQuickPalette)), Theme::palette().shortcutText, true},
            {"  打开或关闭游戏调色盘", Theme::palette().onSurfaceMuted}};
        if (PanelWidgets::toggleRow("快速唤出调色盘", paletteDescription, "##color_mixing_quick_palette", &quickPalette,
                Theme::palette().primary, isAvailable, error, Theme::palette().onSurface, true))
            _colorSettings->submit(Game::ColorMixing::ConQuickPalette.id, quickPalette);

        auto rightClickSettings = paletteSettings;
        rightClickSettings.values.erase(std::remove_if(rightClickSettings.values.begin(), rightClickSettings.values.end(), [](const auto& setting) {
            return setting.definition.id != Game::ColorMixing::ConRightClickPick.id;
        }), rightClickSettings.values.end());
        for (auto& setting : rightClickSettings.values) {
            setting.editable = setting.editable && pickingAvailable;
            if (fullscreenActive()) {
                setting.value = false;
            }
        }
        _colorView.draw(rightClickSettings, [this](Core::SettingId key, Core::SettingValue value) {
            return _colorSettings->submit(key, std::move(value));
        }, {}, [this](Core::SettingId) {
            return fullscreenActive() ? Game::LobbyFullscreen::ConSuspendedReason : nullptr;
        });

        bool keyboardPick = _options.config(
            Core::ModuleIds::ConColorMixing,
            Game::ConfigKey::ColorMixingKeyboardPick)
            .value_or(Game::ColorMixingKeyboardPick);
        if (fullscreenActive()) keyboardPick = false;
        const Strokora::Ui::PanelWidgets::TextSpans keyboardPickDescription{
            {"按住 ", Strokora::Ui::Theme::palette().onSurfaceMuted},
            {Game::shortcutBindingText(_shortcuts.shortcut(
                 Game::ShortcutId::HoldColorPicker)),
             Strokora::Ui::Theme::palette().shortcutText, true},
            {" 在当前位置取色，拖动时混合经过的颜色",
             Strokora::Ui::Theme::palette().onSurfaceMuted},
        };
        if (Strokora::Ui::PanelWidgets::toggleRow(
                "使用键盘取色",
                keyboardPickDescription,
                "##color_mixing_keyboard_pick",
                &keyboardPick,
                Strokora::Ui::Theme::palette().primary,
                pickingAvailable,
                error, Theme::palette().onSurface, true,
                fullscreenActive() ? Game::LobbyFullscreen::ConSuspendedReason : nullptr)) {
            _options.config(
                Core::ModuleIds::ConColorMixing,
                Game::ConfigKey::ColorMixingKeyboardPick,
                keyboardPick);
        }

        int fallback = _options.integerConfig(
            Core::ModuleIds::ConColorMixing,
            Game::ConfigKey::ColorMixingEmptyFallback)
            .value_or(static_cast<int>(
                Game::DefaultColorPickFallback));
        const int backgroundFallback = static_cast<int>(
            Game::ColorPickFallback::Background);
        const int whiteFallback = static_cast<int>(
            Game::ColorPickFallback::White);
        if (fallback != backgroundFallback && fallback != whiteFallback)
            fallback = backgroundFallback;

        bool picksWhite = fallback == whiteFallback;
        const PanelWidgets::TextSpans emptyPickDescription{{
            "在没有笔画的空白位置取色时，关闭则吸取当前画布背景色，打开则始终吸取纯白色",
            Theme::palette().onSurfaceMuted}};
        if (Strokora::Ui::PanelWidgets::toggleRow(
                "空白位置始终吸取白色",
                emptyPickDescription,
                "##color_mixing_pick_white",
                &picksWhite,
                Strokora::Ui::Theme::palette().primary,
                isAvailable,
                error, Theme::palette().onSurface, true)) {
            _options.config(
                Core::ModuleIds::ConColorMixing,
                Game::ConfigKey::ColorMixingEmptyFallback,
                picksWhite ? whiteFallback : backgroundFallback);
        }

        bool modifiesDropper = _options.config(
            Core::ModuleIds::ConColorMixing,
            Game::ConfigKey::ColorMixingModifyDropper)
            .value_or(Game::ColorMixingModifyDropper);
        if (fullscreenActive()) modifiesDropper = false;
        if (Strokora::Ui::PanelWidgets::toggleRow(
                "解除游戏取色限制",
                {},
                "##color_mixing_modify_dropper",
                &modifiesDropper,
                Strokora::Ui::Theme::palette().primary,
                pickingAvailable,
                error, Theme::palette().onSurface, false,
                fullscreenActive() ? Game::LobbyFullscreen::ConSuspendedReason : nullptr)) {
            _options.config(
                Core::ModuleIds::ConColorMixing,
                Game::ConfigKey::ColorMixingModifyDropper,
                modifiesDropper);
        }

        bool optimizesGameDropper = _options.config(
            Core::ModuleIds::ConColorMixing,
            Game::ConfigKey::ColorMixingOptimizeGameDropper)
            .value_or(Game::ColorMixingOptimizeGameDropper);
        if (fullscreenActive()) optimizesGameDropper = false;
        if (Strokora::Ui::PanelWidgets::toggleRow(
                "优化大量绘画时游戏取色器性能",
                {},
                "##color_mixing_optimize_game_dropper",
                &optimizesGameDropper,
                Strokora::Ui::Theme::palette().primary,
                pickingAvailable,
                error, Theme::palette().onSurface, false,
                fullscreenActive() ? Game::LobbyFullscreen::ConSuspendedReason : nullptr)) {
            _options.config(
                Core::ModuleIds::ConColorMixing,
                Game::ConfigKey::ColorMixingOptimizeGameDropper,
                optimizesGameDropper);
        }
    }

    Core::ModuleAdmin& _modules;
    std::optional<std::vector<ModuleMenuBinding>> _bindings;
    Game::LegacyOptions& _options;
    const Game::ShortcutSource& _shortcuts;
    std::function<float()> _fillPixelScale;
    std::function<bool()> _fullscreenActive;
    std::function<Game::VirtualLayers::State()> _boardState;
    Game::VirtualLayers::SwitchRequest _switchBoard;
    Game::VirtualLayers::SwitchSetting _boardSetting = Game::VirtualLayers::SwitchSetting::Virtual;
    bool _openBoardConfirmation = false, _targetBoard = false;
    std::int64_t _boardTicket = 0;
    bool _fullscreenActiveForFrame = false;
    EnhancementPage _page = EnhancementPage::Overview;
    float _overviewScroll = 0.0f;
    float _scrollTarget = -1.0f;
};

}

std::unique_ptr<IPanel> makeEnhancementsPanel(Core::ModuleAdmin& modules, Game::LegacyOptions& options,
    const Game::ShortcutSource& shortcuts, std::unique_ptr<Core::SettingsPort> immersiveSettings,
    std::unique_ptr<Core::SettingsPort> fillSettings,
            std::unique_ptr<Core::SettingsPort> colorSettings,
            std::unique_ptr<Core::SettingsPort> layerSettings, std::unique_ptr<Core::SettingsPort> smoothingSettings,
            std::function<float()> fillPixelScale, std::function<bool()> fullscreenActive,
            std::function<Game::VirtualLayers::State()> boardState, Game::VirtualLayers::SwitchRequest switchBoard) {
    if (!immersiveSettings || !fillSettings || !colorSettings || !layerSettings || !smoothingSettings)
        throw std::invalid_argument("missing module settings port");
    return std::make_unique<PanelEnhancements>(modules, options, shortcuts, std::move(immersiveSettings), std::move(fillSettings),
        std::move(colorSettings), std::move(layerSettings), std::move(smoothingSettings),
        std::move(fillPixelScale), std::move(fullscreenActive),
        std::move(boardState), std::move(switchBoard));
}

}
