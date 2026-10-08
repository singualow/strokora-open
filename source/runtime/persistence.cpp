#include "runtime/persistence.h"
#include "modules/native_layers/contract/settings.h"
#include <algorithm>
#include <vector>

#include <cstdint>
#include <limits>

namespace Strokora::Game::Internal {
namespace {

constexpr std::array<ConfigKey, 9> ConBooleanConfigKeys{
    ConfigKey::PenPressureOptimizeStart,
    ConfigKey::PenPressureOptimizeEnd,
    ConfigKey::PenPressureFillEndGap,
    ConfigKey::PenPressureIgnoreSingleClick,
    ConfigKey::VirtualLayerNumberShortcuts,
    ConfigKey::VirtualLayerReverseNumberShortcuts,
    ConfigKey::ColorMixingModifyDropper,
    ConfigKey::ColorMixingOptimizeGameDropper,
    ConfigKey::ColorMixingKeyboardPick,
};

constexpr std::array<ConfigKey, 1> ConIntegerConfigKeys{
    ConfigKey::ColorMixingEmptyFallback,
};

constexpr std::string_view ConPluginEnabledPrefix =
    "STROKORA_PluginEnabled_";
constexpr std::string_view ConBrushSlotPrefix = "STROKORA_BrushSlot_";
constexpr std::string_view ConNativeLayerPositionX = "STROKORA_NativeLayerPanelPositionX";
constexpr std::string_view ConNativeLayerPositionY = "STROKORA_NativeLayerPanelPositionY";
constexpr std::string_view ConNativeLayerWidth = "STROKORA_NativeLayerPanelWidth";
constexpr std::string_view ConNativeLayerHeight = "STROKORA_NativeLayerPanelHeight";
constexpr std::string_view ConNativeRoomPrivacy = "saf_hidelobbycode";

constexpr int ConMaximumCoordinate =
    static_cast<int>(std::numeric_limits<std::uint16_t>::max());
constexpr std::size_t ConMaximumTextSettingBytes = 256;

static_assert(ConDefaultShortcutBindings.size() == ConShortcutCount);
static_assert(isValidShortcutBinding(
    ShortcutId::ToggleUi,
    ConDefaultShortcutBindings[0]));
static_assert(isValidShortcutBinding(
    ShortcutId::HostSkip,
    ConDefaultShortcutBindings[static_cast<std::size_t>(ShortcutId::HostSkip)]));
static_assert(isValidShortcutBinding(
    ShortcutId::HoldColorPicker,
    ConDefaultShortcutBindings[static_cast<std::size_t>(
        ShortcutId::HoldColorPicker)]));

int encodedShortcut(ShortcutBinding binding) noexcept {
    return (binding.key & 0xFF) |
        (static_cast<int>(binding.modifiers) << 8);
}

ShortcutBinding decodedShortcut(int encoded) noexcept {
    return {
        encoded & 0xFF,
        static_cast<ShortcutModifier>((encoded >> 8) & 0x07),
    };
}

std::size_t booleanConfigIndex(ConfigKey key) noexcept {
    const auto match = std::find(
        ConBooleanConfigKeys.begin(), ConBooleanConfigKeys.end(), key);
    return match == ConBooleanConfigKeys.end()
        ? ConBooleanConfigKeys.size()
        : static_cast<std::size_t>(match - ConBooleanConfigKeys.begin());
}

std::size_t integerConfigIndex(ConfigKey key) noexcept {
    const auto match = std::find(
        ConIntegerConfigKeys.begin(), ConIntegerConfigKeys.end(), key);
    return match == ConIntegerConfigKeys.end()
        ? ConIntegerConfigKeys.size()
        : static_cast<std::size_t>(match - ConIntegerConfigKeys.begin());
}

int normalizeIntegerConfig(ConfigKey key, int value) noexcept {
    switch (key) {
    case ConfigKey::ColorMixingEmptyFallback:
        return std::clamp(
            value,
            static_cast<int>(ColorPickFallback::Background),
            static_cast<int>(ColorPickFallback::White));
    default:
        return value;
    }
}

int defaultIntegerConfig(ConfigKey key) noexcept {
    switch (key) {
    case ConfigKey::ColorMixingEmptyFallback:
        return static_cast<int>(DefaultColorPickFallback);
    default:
        return 0;
    }
}

bool defaultBooleanConfig(ConfigKey key) noexcept {
    switch (key) {
    case ConfigKey::PenPressureOptimizeStart:
        return Strokora::SwitchDefaults::PenPressureOptimizeStart;
    case ConfigKey::PenPressureOptimizeEnd:
        return Strokora::SwitchDefaults::PenPressureOptimizeEnd;
    case ConfigKey::PenPressureFillEndGap:
        return Strokora::SwitchDefaults::PenPressureFillEndGap;
    case ConfigKey::PenPressureIgnoreSingleClick:
        return Strokora::SwitchDefaults::PenPressureIgnoreSingleClick;
    case ConfigKey::VirtualLayerNumberShortcuts:
        return Strokora::SwitchDefaults::VirtualLayerNumberShortcuts;
    case ConfigKey::VirtualLayerReverseNumberShortcuts:
        return Strokora::SwitchDefaults::VirtualLayerReverseNumberShortcuts;
    case ConfigKey::ColorMixingModifyDropper:
        return Strokora::SwitchDefaults::ColorMixingModifyDropper;
    case ConfigKey::ColorMixingOptimizeGameDropper:
        return Strokora::SwitchDefaults::ColorMixingOptimizeGameDropper;
    case ConfigKey::ColorMixingKeyboardPick:
        return Strokora::SwitchDefaults::ColorMixingKeyboardPick;
    default:
        return false;
    }
}

}

void PersistenceService::initialize(Backend backend) {
    std::lock_guard<std::mutex> lock(_mutex);
    _backend = std::move(backend);
    for (ConfigKey key : ConBooleanConfigKeys) {
        const std::size_t index = booleanConfigIndex(key);
        _booleanConfig[index] =
            loadIntLocked(
                configStorageKey(key),
                defaultBooleanConfig(key) ? 1 : 0) != 0;
    }
    for (ConfigKey key : ConIntegerConfigKeys) {
        const std::size_t index = integerConfigIndex(key);
        _integerConfig[index] = normalizeIntegerConfig(
            key,
            loadIntLocked(
                configStorageKey(key),
                defaultIntegerConfig(key)));
    }
    for (std::size_t index = 0; index < ConShortcutCount; ++index) {
        const auto id = static_cast<ShortcutId>(index);
        const ShortcutBinding fallback = ConDefaultShortcutBindings[index];
        const ShortcutBinding loaded = decodedShortcut(loadIntLocked(
            shortcutStorageKey(id),
            encodedShortcut(fallback)));
        _shortcuts[index] = isValidShortcutBinding(id, loaded)
            ? loaded
            : fallback;
    }
    _gameShortcuts.clear();
    _areGameShortcutsAvailable = false;
    _pending.clear();
    _forceFlush = false;
    _isShuttingDown = false;
}
}
