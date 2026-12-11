#include "runtime/game/shortcuts.h"
#include <charconv>
#include <utility>

namespace Strokora::Game::Internal {
namespace {

int inputSystemKeyToVirtualKey(int key) noexcept {
    if (key >= 15 && key <= 40)
        return 'A' + key - 15;
    if (key >= 41 && key <= 49)
        return '1' + key - 41;
    if (key == 50)
        return '0';
    if (key >= 84 && key <= 93)
        return 0x60 + key - 84;
    if (key >= 94 && key <= 105)
        return 0x70 + key - 94;
    if (key >= 112 && key <= 123)
        return 0x7C + key - 112;

    switch (key) {
    case 1: return 0x20;
    case 2: return 0x0D;
    case 3: return 0x09;
    case 4: return 0xC0;
    case 5: return 0xDE;
    case 6: return 0xBA;
    case 7: return 0xBC;
    case 8: return 0xBE;
    case 9: return 0xBF;
    case 10: return 0xDC;
    case 11: return 0xDB;
    case 12: return 0xDD;
    case 13: return 0xBD;
    case 14: return 0xBB;
    case 51: return 0xA0;
    case 52: return 0xA1;
    case 53: return 0xA4;
    case 54: return 0xA5;
    case 55: return 0xA2;
    case 56: return 0xA3;
    case 57: return 0x5B;
    case 58: return 0x5C;
    case 59: return 0x5D;
    case 60: return 0x1B;
    case 61: return 0x25;
    case 62: return 0x27;
    case 63: return 0x26;
    case 64: return 0x28;
    case 65: return 0x08;
    case 66: return 0x22;
    case 67: return 0x21;
    case 68: return 0x24;
    case 69: return 0x23;
    case 70: return 0x2D;
    case 71: return 0x2E;
    case 72: return 0x14;
    case 73: return 0x90;
    case 74: return 0x2C;
    case 75: return 0x91;
    case 76: return 0x13;
    case 77: return 0x0D;
    case 78: return 0x6F;
    case 79: return 0x6A;
    case 80: return 0x6B;
    case 81: return 0x6D;
    case 82: return 0x6E;
    case 83: return 0x92;
    case 106: return 0xBA;
    case 107: return 0xBF;
    case 108: return 0xC0;
    case 109: return 0xDB;
    case 110: return 0xDC;
    case 124: return 0xB3;
    case 125: return 0xB1;
    case 126: return 0xB0;
    default: return 0;
    }
}

bool parseInteger(std::string_view text, int& value) noexcept {
    if (text.empty())
        return false;
    const auto result = std::from_chars(
        text.data(), text.data() + text.size(), value);
    return result.ec == std::errc{} &&
        result.ptr == text.data() + text.size();
}

}

ShortcutSnapshot decodeGameShortcuts(std::string_view serialized) {
    std::vector<GameShortcutBinding> parsed;
    bool isAvailable = serialized.size() >= 2 &&
        serialized[0] == '1' && serialized[1] == '|';
    std::size_t start = 2;
    while (isAvailable && start < serialized.size()) {
        const std::size_t end = serialized.find(';', start);
        const std::string_view entry = serialized.substr(
            start,
            end == std::string_view::npos
                ? serialized.size() - start
                : end - start);
        if (!entry.empty()) {
            const std::size_t first = entry.find(',');
            const std::size_t second = first == std::string_view::npos
                ? std::string_view::npos
                : entry.find(',', first + 1);
            int action = 0;
            int inputSystemKey = 0;
            int modifiers = 0;
            if (first == std::string_view::npos ||
                second == std::string_view::npos ||
                !parseInteger(entry.substr(0, first), action) ||
                !parseInteger(
                    entry.substr(first + 1, second - first - 1),
                    inputSystemKey) ||
                !parseInteger(entry.substr(second + 1), modifiers)) {
                isAvailable = false;
                break;
            }
            const int virtualKey =
                inputSystemKeyToVirtualKey(inputSystemKey);
            if (action >= 0 && action <= 255 && virtualKey > 0 &&
                (modifiers & ~0x07) == 0) {
                parsed.push_back({
                    {virtualKey,
                     static_cast<ShortcutModifier>(modifiers)},
                    static_cast<std::uint8_t>(action),
                });
            }
        }
        if (end == std::string_view::npos)
            break;
        start = end + 1;
    }

    ShortcutSnapshot result;
    result.gameBindings = isAvailable ? std::move(parsed) : std::vector<GameShortcutBinding>{};
    result.areGameBindingsAvailable = isAvailable;
    return result;
}
}
