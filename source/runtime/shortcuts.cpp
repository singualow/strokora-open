#include "runtime/game/contract/input.h"

namespace Strokora::Game {
namespace {

std::string shortcutKeyText(int key) {
    if (key >= 'A' && key <= 'Z')
        return std::string(1, static_cast<char>(key));
    if (key >= '0' && key <= '9')
        return std::string(1, static_cast<char>(key));
    if (key >= 0x70 && key <= 0x87)
        return "F" + std::to_string(key - 0x70 + 1);
    if (key >= 0x60 && key <= 0x69)
        return "小键盘 " + std::to_string(key - 0x60);

    switch (key) {
    case 0x08: return "退格";
    case 0x09: return "Tab";
    case 0x0D: return "Enter";
    case 0x10: return "Shift";
    case 0x11: return "Ctrl";
    case 0x12: return "Alt";
    case 0x13: return "Pause";
    case 0x14: return "Caps Lock";
    case 0x1B: return "Esc";
    case 0x20: return "空格";
    case 0x21: return "Page Up";
    case 0x22: return "Page Down";
    case 0x23: return "End";
    case 0x24: return "Home";
    case 0x25: return "←";
    case 0x26: return "↑";
    case 0x27: return "→";
    case 0x28: return "↓";
    case 0x2C: return "Print Screen";
    case 0x2D: return "Insert";
    case 0x2E: return "Delete";
    case 0x5B: return "左 Windows";
    case 0x5C: return "右 Windows";
    case 0x5D: return "菜单键";
    case 0x6A: return "小键盘 *";
    case 0x6B: return "小键盘 +";
    case 0x6D: return "小键盘 -";
    case 0x6E: return "小键盘 .";
    case 0x6F: return "小键盘 /";
    case 0x90: return "Num Lock";
    case 0x91: return "Scroll Lock";
    case 0xA0: return "左 Shift";
    case 0xA1: return "右 Shift";
    case 0xA2: return "左 Ctrl";
    case 0xA3: return "右 Ctrl";
    case 0xA4: return "左 Alt";
    case 0xA5: return "右 Alt";
    case 0xBA: return ";";
    case 0xBB: return "=";
    case 0xBC: return ",";
    case 0xBD: return "-";
    case 0xBE: return ".";
    case 0xBF: return "/";
    case 0xC0: return "~";
    case 0xDB: return "[";
    case 0xDC: return "\\";
    case 0xDD: return "]";
    case 0xDE: return "'";
    default: return "按键 " + std::to_string(key);
    }
}

}

bool gameShortcutKeysEquivalent(int left, int right) noexcept {
    if (left == right)
        return true;
    const bool isMinusPair =
        (left == 0xBD && right == 0x6D) ||
        (left == 0x6D && right == 0xBD);
    return isMinusPair;
}

std::string shortcutBindingText(ShortcutBinding binding) {
    std::string result;
    if (hasShortcutModifier(
            binding.modifiers,
            ShortcutModifier::Control)) {
        result += "Ctrl + ";
    }
    if (hasShortcutModifier(
            binding.modifiers,
            ShortcutModifier::Shift)) {
        result += "Shift + ";
    }
    if (hasShortcutModifier(
            binding.modifiers,
            ShortcutModifier::Alt)) {
        result += "Alt + ";
    }
    result += shortcutKeyText(binding.key);
    return result;
}

bool gameShortcutConflicts(
    ShortcutBinding pluginBinding,
    ShortcutBinding gameBinding) noexcept {
    if (!gameShortcutKeysEquivalent(
            pluginBinding.key,
            gameBinding.key)) {
        return false;
    }
    const auto pluginModifiers = static_cast<std::uint8_t>(
        Capabilities::shortcutEffectiveModifiers(pluginBinding));
    const auto requiredGameModifiers = static_cast<std::uint8_t>(
        Capabilities::shortcutEffectiveModifiers(gameBinding));
    return pluginModifiers == requiredGameModifiers;
}

}

