#include "interface/menu/menu.h"
#include "modules/lobby_fullscreen/contract.h"
#include "interface/menu/model.h"

#include <algorithm>
#include <atomic>
#include <cfloat>
#include <memory>
#include <optional>
#include <string>

namespace Strokora::Ui {
namespace {

std::atomic<bool> g_isShortcutCaptureActive{false};

}

bool isShortcutCaptureActive() noexcept {
    return g_isShortcutCaptureActive.load(std::memory_order_acquire);
}

void setShortcutCaptureActive(bool isActive) noexcept {
    g_isShortcutCaptureActive.store(isActive, std::memory_order_release);
}

}

namespace Strokora::Ui::Panels {

using namespace Strokora::Ui::PanelWidgets;

namespace {

enum class SettingsPage {
    Overview,
    Shortcuts,
};

constexpr char ConShortcutPageTitle[] = "插件快捷键";

using namespace Strokora::Ui::SettingsModel;

bool isModifierKey(ImGuiKey key) noexcept {
    return key == ImGuiKey_LeftCtrl || key == ImGuiKey_RightCtrl ||
        key == ImGuiKey_LeftShift || key == ImGuiKey_RightShift ||
        key == ImGuiKey_LeftAlt || key == ImGuiKey_RightAlt;
}

int virtualKeyFromImGuiKey(ImGuiKey key) noexcept {
    if (key >= ImGuiKey_0 && key <= ImGuiKey_9)
        return '0' + static_cast<int>(key - ImGuiKey_0);
    if (key >= ImGuiKey_A && key <= ImGuiKey_Z)
        return 'A' + static_cast<int>(key - ImGuiKey_A);
    if (key >= ImGuiKey_F1 && key <= ImGuiKey_F24)
        return 0x70 + static_cast<int>(key - ImGuiKey_F1);
    if (key >= ImGuiKey_Keypad0 && key <= ImGuiKey_Keypad9)
        return 0x60 + static_cast<int>(key - ImGuiKey_Keypad0);

    switch (key) {
    case ImGuiKey_Tab: return 0x09;
    case ImGuiKey_LeftArrow: return 0x25;
    case ImGuiKey_RightArrow: return 0x27;
    case ImGuiKey_UpArrow: return 0x26;
    case ImGuiKey_DownArrow: return 0x28;
    case ImGuiKey_PageUp: return 0x21;
    case ImGuiKey_PageDown: return 0x22;
    case ImGuiKey_Home: return 0x24;
    case ImGuiKey_End: return 0x23;
    case ImGuiKey_Insert: return 0x2D;
    case ImGuiKey_Delete: return 0x2E;
    case ImGuiKey_Backspace: return 0x08;
    case ImGuiKey_Space: return 0x20;
    case ImGuiKey_Enter:
    case ImGuiKey_KeypadEnter: return 0x0D;
    case ImGuiKey_LeftCtrl: return 0xA2;
    case ImGuiKey_RightCtrl: return 0xA3;
    case ImGuiKey_LeftShift: return 0xA0;
    case ImGuiKey_RightShift: return 0xA1;
    case ImGuiKey_LeftAlt: return 0xA4;
    case ImGuiKey_RightAlt: return 0xA5;
    case ImGuiKey_Menu: return 0x5D;
    case ImGuiKey_Apostrophe: return 0xDE;
    case ImGuiKey_Comma: return 0xBC;
    case ImGuiKey_Minus: return 0xBD;
    case ImGuiKey_Period: return 0xBE;
    case ImGuiKey_Slash: return 0xBF;
    case ImGuiKey_Semicolon: return 0xBA;
    case ImGuiKey_Equal: return 0xBB;
    case ImGuiKey_LeftBracket: return 0xDB;
    case ImGuiKey_Backslash:
    case ImGuiKey_Oem102: return 0xDC;
    case ImGuiKey_RightBracket: return 0xDD;
    case ImGuiKey_GraveAccent: return 0xC0;
    case ImGuiKey_CapsLock: return 0x14;
    case ImGuiKey_ScrollLock: return 0x91;
    case ImGuiKey_NumLock: return 0x90;
    case ImGuiKey_PrintScreen: return 0x2C;
    case ImGuiKey_Pause: return 0x13;
    case ImGuiKey_KeypadDecimal: return 0x6E;
    case ImGuiKey_KeypadDivide: return 0x6F;
    case ImGuiKey_KeypadMultiply: return 0x6A;
    case ImGuiKey_KeypadSubtract: return 0x6D;
    case ImGuiKey_KeypadAdd: return 0x6B;
    default: return 0;
    }
}

std::string joinedNames(const std::vector<std::string>& names) {
    std::string result;
    for (const auto& name : names) {
        if (!result.empty())
            result += "、";
        result += name;
    }
    return result;
}

}

class PanelSettings final : public IPanel {
public:
    PanelSettings(Core::ModuleAdmin& modules, Game::ShortcutEditor& shortcuts,
            std::function<bool()> fullscreenActive)
        : _modules(modules), _shortcuts(shortcuts), _fullscreenActive(std::move(fullscreenActive)) {}
    ~PanelSettings() override {
        cancelShortcutCapture();
    }

    bool drawPageHeader(ImVec2 position) override {
        if (_page == SettingsPage::Overview)
            return false;

        ImDrawList* drawList = ImGui::GetWindowDrawList();
        ImFont* font = ImGui::GetFont();
        const float titleSize = Theme::dp(Theme::ConTextPage);
        constexpr const char* ConParent = "设置";
        constexpr const char* ConSeparator = "›";
        const ImVec2 parentSize = font->CalcTextSizeA(
            titleSize, FLT_MAX, 0.0f, ConParent);
        const ImVec2 separatorSize = font->CalcTextSizeA(
            titleSize, FLT_MAX, 0.0f, ConSeparator);
        const ImVec2 currentSize = font->CalcTextSizeA(
            titleSize, FLT_MAX, 0.0f, ConShortcutPageTitle);
        const float height = std::max(
            parentSize.y, std::max(separatorSize.y, currentSize.y));
        const float padding = Strokora::Ui::Theme::dp(4.0f);

        ImGui::SetCursorScreenPos({
            position.x - padding, position.y - padding});
        ImGui::PushID("settings_parent_breadcrumb");
        if (ImGui::InvisibleButton(
                "##parent",
                {parentSize.x + padding * 2.0f,
                 height + padding * 2.0f})) {
            returnToParentPage();
            ImGui::PopID();
            return false;
        }
        const bool isHovered = ImGui::IsItemHovered();
        if (isHovered)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImGui::PopID();

        const float centerY = position.y + height * 0.5f;
        float x = position.x;
        const ImU32 parentColor = ImGui::ColorConvertFloat4ToU32(
            isHovered ? Strokora::Ui::Theme::palette().primary
                      : Strokora::Ui::Theme::palette().primaryHover);
        drawList->AddText(
            font, titleSize,
            {x, centerY - parentSize.y * 0.5f},
            parentColor, ConParent);
        x += parentSize.x + Strokora::Ui::Theme::dp(10.0f);
        drawList->AddText(
            font, titleSize,
            {x, centerY - separatorSize.y * 0.5f},
            ImGui::ColorConvertFloat4ToU32(
                Strokora::Ui::Theme::palette().onSurfaceMuted),
            ConSeparator);
        x += separatorSize.x + Strokora::Ui::Theme::dp(10.0f);
        drawList->AddText(
            font, titleSize,
            {x, centerY - currentSize.y * 0.5f},
            ImGui::ColorConvertFloat4ToU32(
                Strokora::Ui::Theme::palette().onSurface),
            ConShortcutPageTitle);
        return true;
    }

    bool canReturnToParentPage() const override {
        return _page == SettingsPage::Shortcuts;
    }

    float pageHeaderActionWidth() const override {
        return _page == SettingsPage::Shortcuts ? 206.0f : 0.0f;
    }

    void drawPageHeaderAction(ImVec2 size) override {
        if (_page != SettingsPage::Shortcuts)
            return;
        if (Strokora::Ui::Theme::dangerButton(
                "恢复全部默认快捷键", size)) {
            cancelShortcutCapture();
            _shortcuts.resetShortcuts();
        }
    }

    void returnToParentPage() override {
        cancelShortcutCapture();
        _page = SettingsPage::Overview;
        _scrollTarget = _overviewScroll;
    }

    void onNavigationSelected() override {
        _overviewScroll = 0.0f;
        returnToParentPage();
    }

    void onUiClosed() override {
        cancelShortcutCapture();
    }

    bool isPluginEnabled(Core::ModuleId id) {
        const auto status = _modules.status(id);
        return status && status->isEnabled();
    }

    void drawInterfaceCard() {
        Strokora::Ui::Theme::cardHeader("界面交互");
        beginList("##interface_settings");
        bool isPassthrough = isPluginEnabled(
            Core::ModuleIds::ConMousePassthrough);
        if (toggleRow("鼠标穿透",
                "mouse_passthrough", &isPassthrough)) {
            _modules.setEnabled(
                Core::ModuleIds::ConMousePassthrough,
                isPassthrough);
        }
        bool isRightClickToggles = isPluginEnabled(
            Core::ModuleIds::ConClickToggle);
        const bool suspended = _fullscreenActive && _fullscreenActive();
        if (suspended) isRightClickToggles = false;
        const TextSpans rightClickDescription{{
            "在非绘画位置点击鼠标右键打开插件",
            Theme::palette().onSurfaceMuted}};
        if (toggleRow(
                "右键显示界面",
                rightClickDescription,
                "right_click_toggles",
                &isRightClickToggles,
                Strokora::Ui::Theme::palette().primary,
                !suspended, nullptr, Theme::palette().onSurface, true,
                suspended ? Game::LobbyFullscreen::ConSuspendedReason : nullptr)) {
            _modules.setEnabled(
                Core::ModuleIds::ConClickToggle,
                isRightClickToggles);
        }
        endList();
    }

    void drawPrivacyCard() {
        Strokora::Ui::Theme::cardHeader("隐私显示");
        beginList("##privacy_settings");

        bool isHideRoomCode = isPluginEnabled(
            Core::ModuleIds::ConRoomPrivacy);
        if (toggleRow(
                "隐藏房间号",
                "hide_room_code",
                &isHideRoomCode,
                Strokora::Ui::Theme::palette().primary)) {
            _modules.setEnabled(
                Core::ModuleIds::ConRoomPrivacy,
                isHideRoomCode);
        }

        bool isHideGameName = isPluginEnabled(
            Core::ModuleIds::ConNamePrivacy);
        if (toggleRow(
                "隐藏用户名",
                "hide_game_name",
                &isHideGameName,
                Strokora::Ui::Theme::palette().primary)) {
            _modules.setEnabled(
                Core::ModuleIds::ConNamePrivacy,
                isHideGameName);
        }
        endList();
    }

    void drawRoomCard() {
        bool started = false;
        if (!_bindings) _bindings = MenuCatalog::pluginBindings(_modules);
        for (const auto& binding : *_bindings) {
            if (binding.menu != MainMenu::Settings || binding.id == Core::ModuleIds::ConMousePassthrough ||
                binding.id == Core::ModuleIds::ConClickToggle || binding.id == Core::ModuleIds::ConRoomPrivacy ||
                binding.id == Core::ModuleIds::ConNamePrivacy) continue;
            const auto status = _modules.status(binding.id);
            if (!status) continue;
            if (!started) {
                Theme::cardHeader("房间设置");
                beginList("##room_settings"); started = true;
            }
            bool enabled = status->isEnabled();
            const std::string id(Core::moduleIdName(binding.id));
            const bool showHelp = binding.id == Core::ModuleIds::ConLevelUnlock;
            const TextSpans description = showHelp ? TextSpans{{
                binding.description, Theme::palette().onSurfaceMuted}} : TextSpans{};
            if (toggleRow(binding.title, description, id.c_str(), &enabled, Theme::palette().primary,
                    status->isAvailable(), status->error.c_str(), Theme::palette().onSurface, showHelp))
                _modules.setEnabled(binding.id, enabled);
        }
        if (started) endList();
    }

    void draw() override {
        if (_scrollTarget >= 0.0f) {
            ImGui::SetScrollY(Theme::dp(_scrollTarget));
            _scrollTarget = -1.0f;
        }
        if (_page == SettingsPage::Shortcuts) {
            drawShortcutSettings();
            return;
        }
        drawInterfaceCard();
        drawPrivacyCard();
        drawRoomCard();
        Theme::cardHeader("插件配置");
        beginList("##shortcut_settings");
        bool openShortcuts = false;
        toggleRowWithAction(ConShortcutPageTitle, "shortcut_settings_entry", nullptr, &openShortcuts,
            Theme::palette().primary, true, nullptr);
        endList();
        if (openShortcuts) {
            _overviewScroll = ImGui::GetScrollY() / Theme::dpiScale();
            _page = SettingsPage::Shortcuts;
            _scrollTarget = 0.0f;
        }
    }

private:
    void beginShortcutCapture(Game::ShortcutId id) {
        _releaseKey.reset();
        _pendingSingleModifier.reset();
        _capturing = id;
        _captureMessage.clear();
        Strokora::Ui::setShortcutCaptureActive(true);
    }

    void cancelShortcutCapture() {
        _releaseKey.reset();
        _pendingSingleModifier.reset();
        _capturing.reset();
        _captureMessage.clear();
        Strokora::Ui::setShortcutCaptureActive(false);
    }

    bool saveCapturedShortcut(
        Game::ShortcutId id,
        ImGuiKey key,
        Game::ShortcutModifier modifiers,
        bool waitForRelease) {
        const int virtualKey = virtualKeyFromImGuiKey(key);
        if (virtualKey == 0)
            return false;
        if (Game::isReservedLayerShortcutKey(virtualKey)) {
            _captureMessage =
                "数字键 1–9 固定用于选择图层，不能改成其他插件快捷键。";
            return true;
        }

        const auto result = _shortcuts.setShortcut(
            id, {virtualKey, modifiers});
        if (!result) {
            _captureMessage = result.message.empty()
                ? "这个按键暂时不能使用，请换一个按键。"
                : result.message;
            return true;
        }

        _pendingSingleModifier.reset();
        _capturing.reset();
        _captureMessage.clear();
        if (waitForRelease) {
            _releaseKey = key;
        } else {
            Strokora::Ui::setShortcutCaptureActive(false);
        }
        return true;
    }

    void processShortcutCapture() {
        if (_releaseKey) {
            ImGui::SetNextFrameWantCaptureKeyboard(true);
            const ImGuiIO& io = ImGui::GetIO();
            if (!ImGui::IsKeyDown(*_releaseKey) &&
                !io.KeyCtrl && !io.KeyShift && !io.KeyAlt) {
                _releaseKey.reset();
                Strokora::Ui::setShortcutCaptureActive(false);
            }
            return;
        }
        if (!_capturing)
            return;

        ImGui::SetNextFrameWantCaptureKeyboard(true);
        const Game::ShortcutId id = *_capturing;
        if (_pendingSingleModifier) {
            bool hasNonModifierPress = false;
            for (int value = ImGuiKey_NamedKey_BEGIN;
                 value < ImGuiKey_GamepadStart;
                 ++value) {
                const auto candidate = static_cast<ImGuiKey>(value);
                if (!isModifierKey(candidate) &&
                    ImGui::IsKeyPressed(candidate, false)) {
                    hasNonModifierPress = true;
                    break;
                }
            }
            if (hasNonModifierPress) {
                _pendingSingleModifier.reset();
                if (!Game::shortcutAllowsModifiers(id)) {
                    _captureMessage =
                        "这个操作只支持单个按键，请松开 Ctrl、Shift 或 Alt 后重试。";
                    return;
                }
            }
            if (_pendingSingleModifier &&
                ImGui::IsKeyReleased(*_pendingSingleModifier)) {
                saveCapturedShortcut(
                    id,
                    *_pendingSingleModifier,
                    Game::ShortcutModifier::None,
                    false);
                return;
            }
            if (_pendingSingleModifier)
                return;
        }

        for (int value = ImGuiKey_NamedKey_BEGIN;
             value < ImGuiKey_GamepadStart;
             ++value) {
            const auto key = static_cast<ImGuiKey>(value);
            if (key == ImGuiKey_Escape ||
                !ImGui::IsKeyPressed(key, false)) {
                continue;
            }

            if (isModifierKey(key)) {
                _pendingSingleModifier = key;
                continue;
            }

            Game::ShortcutModifier modifiers =
                Game::ShortcutModifier::None;
            const ImGuiIO& io = ImGui::GetIO();
            if (Game::shortcutAllowsModifiers(id)) {
                if (io.KeyCtrl) {
                    modifiers = modifiers |
                        Game::ShortcutModifier::Control;
                }
                if (io.KeyShift) {
                    modifiers = modifiers |
                        Game::ShortcutModifier::Shift;
                }
                if (io.KeyAlt) {
                    modifiers = modifiers |
                        Game::ShortcutModifier::Alt;
                }
            } else if (!isModifierKey(key) &&
                       (io.KeyCtrl || io.KeyShift || io.KeyAlt)) {
                _pendingSingleModifier.reset();
                _captureMessage =
                    "这个操作只支持单个按键，请松开 Ctrl、Shift 或 Alt 后重试。";
                return;
            }

            if (saveCapturedShortcut(
                    id, key, modifiers, true)) {
                return;
            }
        }
    }

    std::string conflictText(
        std::size_t index,
        const Game::ShortcutSnapshot& snapshot) const {
        const auto binding = snapshot.bindings[index];
        std::vector<std::string> pluginConflicts;
        for (std::size_t other = 0;
             other < snapshot.bindings.size();
             ++other) {
            if (other == index)
                continue;
            const auto candidate = snapshot.bindings[other];
            if (binding.key == candidate.key &&
                Game::Capabilities::shortcutEffectiveModifiers(binding) ==
                    Game::Capabilities::shortcutEffectiveModifiers(
                        candidate)) {
                pluginConflicts.emplace_back(
                    ConShortcutDescriptions[other].title);
            }
        }

        std::vector<std::string> gameConflicts;
        for (const auto& candidate : snapshot.gameBindings) {
            if (!Game::gameShortcutConflicts(
                    binding, candidate.binding)) {
                continue;
            }
            const std::string name = gameShortcutName(candidate.action);
            if (std::find(
                    gameConflicts.begin(),
                    gameConflicts.end(),
                    name) == gameConflicts.end()) {
                gameConflicts.push_back(name);
            }
        }

        std::string result;
        if (!gameConflicts.empty()) {
            result = "与游戏当前快捷键冲突：" +
                joinedNames(gameConflicts);
        }
        if (!pluginConflicts.empty()) {
            if (!result.empty())
                result += "，";
            result += "与插件快捷键重复：" +
                joinedNames(pluginConflicts);
        }
        return result;
    }

    void drawShortcutRow(
        std::size_t index,
        const Game::ShortcutSnapshot& snapshot) {
        const auto& item = ConShortcutDescriptions[index];
        const std::string conflict = conflictText(index, snapshot);
        const bool isCapturing = _capturing && *_capturing == item.id;
        const std::string& message =
            isCapturing && !_captureMessage.empty()
            ? _captureMessage
            : conflict;
        const std::string cardId =
            "##shortcut_row_" + std::to_string(index);
        beginRow(cardId.c_str());
        {
            Theme::FontScope bodyFont(Theme::ConTextBody);

            const ImVec2 origin = ImGui::GetCursorScreenPos();
            const float textOffsetY = Strokora::Ui::Theme::dp(
                Strokora::Ui::Theme::ConFeatureCardTextOffsetY);
            ImGui::SetCursorScreenPos({origin.x, origin.y + textOffsetY});
            const float right = ImGui::GetWindowPos().x +
                ImGui::GetWindowContentRegionMax().x;
            const float available = right - origin.x;
            const bool isCompact = available <
                Strokora::Ui::Theme::dp(430.0f);
            const float buttonLogicalWidth = isCompact
                ? std::min(
                    190.0f,
                    available / Strokora::Ui::Theme::dpiScale())
                : 190.0f;
            const float buttonWidth =
                Strokora::Ui::Theme::dp(buttonLogicalWidth);
            ImGui::PushTextWrapPos(
                isCompact
                ? right - ImGui::GetWindowPos().x
                : std::max(
                    origin.x + Strokora::Ui::Theme::dp(120.0f),
                    right - buttonWidth -
                        Strokora::Ui::Theme::dp(20.0f)) -
                    ImGui::GetWindowPos().x);
            if (!isCompact && message.empty())
                ImGui::SetCursorScreenPos({origin.x, origin.y + (Theme::dp(38) - ImGui::GetFontSize()) * 0.5f});
            ImGui::PushStyleColor(ImGuiCol_Text, Theme::palette().onSurface);
            ImGui::TextUnformatted(item.title);
            ImGui::PopStyleColor();
            {
                Theme::FontScope descriptionFont(Theme::ConTextDescription);
                if (!message.empty()) {
                    ImGui::PushStyleColor(
                        ImGuiCol_Text,
                        isCapturing && !_captureMessage.empty()
                            ? Strokora::Ui::Theme::palette().bad
                            : Strokora::Ui::Theme::palette().warn);
                    ImGui::TextUnformatted(message.c_str());
                    ImGui::PopStyleColor();
                }
            }
            ImGui::PopTextWrapPos();

            const float textBottomY =
                ImGui::GetCursorScreenPos().y - ImGui::GetStyle().ItemSpacing.y -
                textOffsetY;
            constexpr float ConButtonHeight = 38.0f;
            float contentBottomY = origin.y + std::max(
                textBottomY - origin.y,
                Strokora::Ui::Theme::dp(ConButtonHeight));
            const float buttonY = isCompact
                ? textBottomY + Strokora::Ui::Theme::dp(10.0f)
                : origin.y +
                    (contentBottomY - origin.y -
                        Strokora::Ui::Theme::dp(ConButtonHeight)) * 0.5f;

            std::string buttonLabel = isCapturing
                ? "请按新快捷键…"
                : Game::shortcutBindingText(snapshot.bindings[index]);
            ImGui::SetCursorScreenPos({
                isCompact ? origin.x : right - buttonWidth,
                buttonY,
            });
            ImGui::PushID(static_cast<int>(index));
            if (Strokora::Ui::Theme::shortcutButton(
                    buttonLabel.c_str(),
                    {buttonLogicalWidth, ConButtonHeight},
                    isCapturing)) {
                if (isCapturing)
                    cancelShortcutCapture();
                else
                    beginShortcutCapture(item.id);
            }
            ImGui::PopID();
            if (isCompact) {
                contentBottomY = buttonY +
                    Strokora::Ui::Theme::dp(ConButtonHeight);
            }

            ImGui::SetCursorScreenPos({origin.x, contentBottomY});
            ImGui::Dummy({0.0f, 0.0f});
        }
        endRow();
    }

    void drawShortcutSettings() {
        processShortcutCapture();
        const auto snapshot =
            _shortcuts.shortcutSnapshot();

        if (!snapshot.areGameBindingsAvailable) {
            Theme::FontScope font(Theme::ConTextDescription);
            ImGui::PushStyleColor(
                ImGuiCol_Text, Strokora::Ui::Theme::palette().info);
            ImGui::TextWrapped(
                "正在读取游戏快捷键，完成后会自动检查冲突。");
            ImGui::PopStyleColor();
        }
        ImGui::Spacing();

        beginList("##shortcut_bindings");
        for (std::size_t index = 0;
             index < ConShortcutDescriptions.size();
             ++index) {
            drawShortcutRow(index, snapshot);
        }
        endList();
    }

    Core::ModuleAdmin& _modules;
    std::optional<std::vector<ModuleMenuBinding>> _bindings;
    Game::ShortcutEditor& _shortcuts;
    std::function<bool()> _fullscreenActive;
    SettingsPage _page = SettingsPage::Overview;
    std::optional<Game::ShortcutId> _capturing;
    std::optional<ImGuiKey> _releaseKey;
    std::optional<ImGuiKey> _pendingSingleModifier;
    std::string _captureMessage;
    float _overviewScroll = 0.0f;
    float _scrollTarget = -1.0f;
};

std::unique_ptr<IPanel> makeSettingsPanel(Core::ModuleAdmin& modules, Game::ShortcutEditor& shortcuts,
        std::function<bool()> fullscreenActive) {
    return std::make_unique<PanelSettings>(modules, shortcuts, std::move(fullscreenActive));
}

}
