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

Core::SettingValue PersistenceService::loadSetting(const Core::SettingDefinition& setting) const {
    if (setting.storage == Core::SettingStorage::Session) return setting.defaultValue;
    std::lock_guard<std::mutex> lock(_mutex);
    if (setting.type == Core::SettingType::Boolean) {
        const int fallback = std::get<bool>(setting.defaultValue) ? 1 : 0;
        return loadIntLocked(setting.storageKey, fallback) != 0;
    }
    const int fallback = std::get<int>(setting.defaultValue);
    return std::clamp(loadIntLocked(setting.storageKey, fallback), setting.minimum, setting.maximum);
}

Core::Result PersistenceService::storeSetting(const Core::SettingDefinition& setting, const Core::SettingValue& value) {
    if (!setting.accepts(value)) return Core::Result::failure("invalid setting type or range");
    if (setting.storage == Core::SettingStorage::Session) return Core::Result::ok();
    std::lock_guard<std::mutex> lock(_mutex);
    if (_isShuttingDown) return Core::Result::failure("settings storage is shutting down");
    queueIntLocked(std::string(setting.storageKey), setting.type == Core::SettingType::Boolean
        ? (std::get<bool>(value) ? 1 : 0) : std::get<int>(value));
    return Core::Result::ok();
}

bool PersistenceService::initialEnabled(const Core::ModuleDescriptor& manifest) {
    if (manifest.activation == Core::ActivationPolicy::Automatic)
        return true;

    std::lock_guard<std::mutex> lock(_mutex);
    switch (manifest.persistence) {
    case Core::PersistencePolicy::Persistent:
        return loadIntLocked(
                   moduleStorageKey(manifest.id),
                   manifest.defaultEnabled ? 1 : 0) != 0;
    case Core::PersistencePolicy::NativeGameSetting:
        return manifest.id == Core::ModuleIds::ConRoomPrivacy
            ? loadIntLocked(
                  ConNativeRoomPrivacy,
                  manifest.defaultEnabled ? 1 : 0) != 0
            : manifest.defaultEnabled;
    case Core::PersistencePolicy::None:
    case Core::PersistencePolicy::SessionOnly:
        return manifest.defaultEnabled;
    }
    return manifest.defaultEnabled;
}

void PersistenceService::moduleStateChanged(
    const Core::ModuleDescriptor& manifest,
    bool enabled) {
    if (manifest.persistence != Core::PersistencePolicy::Persistent)
        return;
    std::lock_guard<std::mutex> lock(_mutex);
    queueIntLocked(moduleStorageKey(manifest.id), enabled ? 1 : 0);
}

std::optional<bool> PersistenceService::config(
    Core::ModuleId id,
    ConfigKey key) const {
    if (!booleanConfigBelongsTo(id, key))
        return std::nullopt;
    const std::size_t index = booleanConfigIndex(key);
    if (index >= _booleanConfig.size())
        return std::nullopt;
    std::lock_guard<std::mutex> lock(_mutex);
    return _booleanConfig[index];
}

Core::Result PersistenceService::setConfig(
    Core::ModuleId id,
    ConfigKey key,
    bool value) {
    if (!booleanConfigBelongsTo(id, key))
        return Core::Result::failure("config key does not belong to module");
    const std::size_t index = booleanConfigIndex(key);
    if (index >= _booleanConfig.size())
        return Core::Result::failure("unknown config key");

    std::lock_guard<std::mutex> lock(_mutex);
    _booleanConfig[index] = value;
    queueIntLocked(std::string(configStorageKey(key)), value ? 1 : 0);
    return Core::Result::ok();
}

std::optional<int> PersistenceService::integerConfig(
    Core::ModuleId id,
    ConfigKey key) const {
    if (!integerConfigBelongsTo(id, key))
        return std::nullopt;
    const std::size_t index = integerConfigIndex(key);
    if (index >= _integerConfig.size())
        return std::nullopt;
    std::lock_guard<std::mutex> lock(_mutex);
    return _integerConfig[index];
}

Core::Result PersistenceService::setIntegerConfig(
    Core::ModuleId id,
    ConfigKey key,
    int value) {
    if (!integerConfigBelongsTo(id, key))
        return Core::Result::failure("config key does not belong to module");
    const std::size_t index = integerConfigIndex(key);
    if (index >= _integerConfig.size())
        return Core::Result::failure("unknown config key");

    const int normalized = normalizeIntegerConfig(key, value);
    std::lock_guard<std::mutex> lock(_mutex);
    _integerConfig[index] = normalized;
    queueIntLocked(std::string(configStorageKey(key)), normalized);
    return Core::Result::ok();
}

ShortcutBinding PersistenceService::binding(
    ShortcutId id) const noexcept {
    const auto index = static_cast<std::size_t>(id);
    if (index >= ConShortcutCount)
        return {};
    try {
        std::lock_guard<std::mutex> lock(_mutex);
        return _shortcuts[index];
    } catch (...) {
        return ConDefaultShortcutBindings[index];
    }
}

ShortcutSnapshot PersistenceService::shortcutSnapshot() const {
    std::lock_guard<std::mutex> lock(_mutex);
    ShortcutSnapshot result;
    result.bindings = _shortcuts;
    result.gameBindings = _gameShortcuts;
    result.areGameBindingsAvailable = _areGameShortcutsAvailable;
    return result;
}

Core::Result PersistenceService::setShortcut(
    ShortcutId id,
    ShortcutBinding value) {
    if (!isValidShortcutBinding(id, value)) {
        return Core::Result::failure(
            "快捷键无效，1–9 为固定图层快捷键，且该操作不支持组合键");
    }
    const auto index = static_cast<std::size_t>(id);
    std::lock_guard<std::mutex> lock(_mutex);
    _shortcuts[index] = value;
    queueIntLocked(shortcutStorageKey(id), encodedShortcut(value));
    return Core::Result::ok();
}

Core::Result PersistenceService::resetShortcuts() {
    std::lock_guard<std::mutex> lock(_mutex);
    _shortcuts = ConDefaultShortcutBindings;
    for (std::size_t index = 0; index < ConShortcutCount; ++index) {
        const auto id = static_cast<ShortcutId>(index);
        queueIntLocked(
            shortcutStorageKey(id),
            encodedShortcut(_shortcuts[index]));
    }
    return Core::Result::ok();
}

void PersistenceService::updateGameShortcuts(ShortcutSnapshot snapshot) {
    std::lock_guard<std::mutex> lock(_mutex);
    _gameShortcuts = std::move(snapshot.gameBindings);
    _areGameShortcutsAvailable = snapshot.areGameBindingsAvailable;
}

bool PersistenceService::gameShortcutMatches(
    std::uint8_t action,
    ShortcutBinding pluginBinding) const noexcept {
    try {
        std::lock_guard<std::mutex> lock(_mutex);
        if (!_areGameShortcutsAvailable)
            return false;
        return std::any_of(
            _gameShortcuts.begin(),
            _gameShortcuts.end(),
            [action, pluginBinding](const GameShortcutBinding& game) {
                return game.action == action &&
                    gameShortcutKeysEquivalent(
                        pluginBinding.key,
                        game.binding.key);
            });
    } catch (...) {
        return false;
    }
}

int PersistenceService::loadBrushSlot(int slot, int defaultValue) {
    defaultValue = std::clamp(defaultValue, 1, 99);
    if (slot < 0 || slot > 2)
        return defaultValue;
    std::lock_guard<std::mutex> lock(_mutex);
    return std::clamp(
        loadIntLocked(brushSlotStorageKey(slot), defaultValue),
        1,
        99);
}

void PersistenceService::saveBrushSlot(int slot, int value) {
    if (slot < 0 || slot > 2)
        return;
    std::lock_guard<std::mutex> lock(_mutex);
    queueIntLocked(
        brushSlotStorageKey(slot),
        std::clamp(value, 1, 99));
}

bool PersistenceService::loadNativeLayerPanelGeometry(std::uint16_t& x,
    std::uint16_t& y,
    std::uint16_t& width,
    std::uint16_t& height, bool virtualBoard) {
    x = 0;
    y = 0;
    width = 0;
    height = 0;

    const auto positionXKey = ConNativeLayerPositionX;
    const auto positionYKey = ConNativeLayerPositionY;
    const auto widthKey = virtualBoard ? "STROKORA_VirtualLayerPanelWidth" : ConNativeLayerWidth;
    const auto heightKey = virtualBoard ? "STROKORA_VirtualLayerPanelHeight" : ConNativeLayerHeight;
    std::lock_guard<std::mutex> lock(_mutex);
    if (!hasKeyLocked(positionXKey) ||
        !hasKeyLocked(positionYKey) ||
        !hasKeyLocked(widthKey) ||
        !hasKeyLocked(heightKey)) {
        return false;
    }

    const int storedX = loadIntLocked(positionXKey, 0);
    const int storedY = loadIntLocked(positionYKey, 0);
    const int storedWidth = loadIntLocked(widthKey, 0);
    const int storedHeight = loadIntLocked(heightKey, 0);

    if (storedX < 0 || storedX > ConMaximumCoordinate ||
        storedY < 0 || storedY > ConMaximumCoordinate ||
        storedWidth <= 0 || storedWidth > ConMaximumCoordinate ||
        storedHeight <= 0 || storedHeight > ConMaximumCoordinate) {
        return false;
    }

    x = static_cast<std::uint16_t>(storedX);
    y = static_cast<std::uint16_t>(storedY);
    width = static_cast<std::uint16_t>(storedWidth);
    height = static_cast<std::uint16_t>(storedHeight);
    return true;
}

void PersistenceService::saveNativeLayerPanelGeometry(std::uint16_t x,
    std::uint16_t y,
    std::uint16_t width,
    std::uint16_t height, bool virtualBoard) {
    const auto positionXKey = ConNativeLayerPositionX;
    const auto positionYKey = ConNativeLayerPositionY;
    const auto widthKey = virtualBoard ? "STROKORA_VirtualLayerPanelWidth" : ConNativeLayerWidth;
    const auto heightKey = virtualBoard ? "STROKORA_VirtualLayerPanelHeight" : ConNativeLayerHeight;
    std::lock_guard<std::mutex> lock(_mutex);
    queueIntLocked(std::string(positionXKey), x);
    queueIntLocked(std::string(positionYKey), y);
    queueIntLocked(
        std::string(widthKey),
        std::max(1, static_cast<int>(width)));
    queueIntLocked(
        std::string(heightKey),
        std::max(1, static_cast<int>(height)));
}

Core::Result PersistenceService::setRoomPrivacy(bool isHidden) {
    std::function<bool(bool)> apply;
    {
        std::lock_guard<std::mutex> lock(_mutex);
        if (_isShuttingDown)
            return Core::Result::ok();
        apply = _backend.applyRoomPrivacy;
    }
    if (!apply)
        return Core::Result::failure("native room privacy is unavailable");

    bool isApplied = false;
    try {
        isApplied = apply(isHidden);
    } catch (...) {
        isApplied = false;
    }
    if (!isApplied)
        return Core::Result::failure("native room privacy update failed");

    std::lock_guard<std::mutex> lock(_mutex);
    queueIntLocked(
        std::string(ConNativeRoomPrivacy),
        isHidden ? 1 : 0);
    _forceFlush = true;
    return Core::Result::ok();
}

PersistenceService::DrainResult PersistenceService::drain() {
    Backend backend;
    std::map<std::string, PendingWrite> pending;
    std::map<std::string, PendingWrite> retry;
    DrainResult result;
    bool forceFlush = false;
    {
        std::lock_guard<std::mutex> lock(_mutex);
        if (_pending.empty() && !_forceFlush)
            return {};
        backend = _backend;
        pending.swap(_pending);
        forceFlush = _forceFlush;
        _forceFlush = false;
    }

    bool hasSuccessfulMutation = false;
    for (auto item = pending.begin(); item != pending.end();) {
        const auto current = item++;
        const auto& [key, write] = *current;
        bool succeeded = false;
        try {
            switch (write.kind) {
            case PendingKind::StoreInt:
                succeeded = backend.storeInt &&
                    backend.storeInt(key, write.intValue);
                break;
            case PendingKind::StoreString:
                succeeded = backend.storeString &&
                    backend.storeString(key, write.stringValue);
                break;
            }
        } catch (...) {
            succeeded = false;
        }
        hasSuccessfulMutation = hasSuccessfulMutation || succeeded;
        if (!succeeded)
            retry.insert(pending.extract(current));
    }

    bool didFlush = false;
    const bool needsFlush = forceFlush || hasSuccessfulMutation;
    if (needsFlush && backend.flush) {
        try {
            didFlush = backend.flush();
        } catch (...) {
            didFlush = false;
        }
    }
    if (needsFlush && !didFlush) {
        retry.merge(pending);
    }

    {
        std::lock_guard<std::mutex> lock(_mutex);
        _pending.merge(retry);
        _forceFlush = _forceFlush || (forceFlush && !didFlush);
        result.hasPending = !_pending.empty() || _forceFlush;
    }
    return result;
}

void PersistenceService::prepareShutdown() noexcept {
    try {
        std::lock_guard<std::mutex> lock(_mutex);
        _isShuttingDown = true;
    } catch (...) {}
}

void PersistenceService::reset() noexcept {
    try {
        std::lock_guard<std::mutex> lock(_mutex);
        _backend = {};
        for (ConfigKey key : ConBooleanConfigKeys) {
            _booleanConfig[booleanConfigIndex(key)] =
                defaultBooleanConfig(key);
        }
        _integerConfig = {
                static_cast<int>(DefaultColorPickFallback)};
        _shortcuts = ConDefaultShortcutBindings;
        _gameShortcuts.clear();
        _areGameShortcutsAvailable = false;
        _pending.clear();
        _forceFlush = false;
        _isShuttingDown = false;
    } catch (...) {}
}

std::string_view PersistenceService::configStorageKey(
    ConfigKey key) noexcept {
    switch (key) {
    case ConfigKey::PenPressureOptimizeStart:
        return "STROKORA_PluginConfig_pen_pressure.optimize_start";
    case ConfigKey::PenPressureOptimizeEnd:
        return "STROKORA_PluginConfig_pen_pressure.optimize_end";
    case ConfigKey::PenPressureFillEndGap:
        return "STROKORA_PluginConfig_pen_pressure.fill_end_gap";
    case ConfigKey::PenPressureIgnoreSingleClick:
        return "STROKORA_PluginConfig_pen_pressure.ignore_single_click";
    case ConfigKey::VirtualLayerNumberShortcuts:
        return "STROKORA_PluginConfig_virtual_layers.number_shortcuts";
    case ConfigKey::VirtualLayerReverseNumberShortcuts:
        return "STROKORA_PluginConfig_virtual_layers.reverse_number_shortcuts";
    case ConfigKey::ColorMixingEmptyFallback:
        return "STROKORA_PluginConfig_color_mixing.empty_fallback";
    case ConfigKey::ColorMixingModifyDropper:
        return "STROKORA_PluginConfig_color_mixing.modify_dropper";
    case ConfigKey::ColorMixingOptimizeGameDropper:
        return "STROKORA_PluginConfig_color_mixing.optimize_game_dropper";
    case ConfigKey::ColorMixingKeyboardPick:
        return "STROKORA_PluginConfig_color_mixing.keyboard_pick";
    }
    return {};
}

bool PersistenceService::booleanConfigBelongsTo(
    Core::ModuleId id,
    ConfigKey key) noexcept {
    if (id == Core::ModuleIds::ConPenPressure) {
        return key == ConfigKey::PenPressureOptimizeStart ||
            key == ConfigKey::PenPressureOptimizeEnd ||
            key == ConfigKey::PenPressureFillEndGap ||
            key == ConfigKey::PenPressureIgnoreSingleClick;
    }
    if (id == Core::ModuleIds::ConNativeLayers) {
        return key == ConfigKey::VirtualLayerNumberShortcuts ||
            key == ConfigKey::VirtualLayerReverseNumberShortcuts;
    }
    return id == Core::ModuleIds::ConColorMixing &&
        (key == ConfigKey::ColorMixingModifyDropper ||
         key == ConfigKey::ColorMixingOptimizeGameDropper ||
         key == ConfigKey::ColorMixingKeyboardPick);
}

bool PersistenceService::integerConfigBelongsTo(
    Core::ModuleId id,
    ConfigKey key) noexcept {
    return (id == Core::ModuleIds::ConColorMixing &&
            key == ConfigKey::ColorMixingEmptyFallback);
}

std::string PersistenceService::moduleStorageKey(Core::ModuleId id) {
    std::string key(ConPluginEnabledPrefix);
    key.append(Core::moduleIdName(id));
    return key;
}

std::string PersistenceService::brushSlotStorageKey(int slot) {
    std::string key(ConBrushSlotPrefix);
    key += static_cast<char>('0' + std::clamp(slot, 0, 2));
    return key;
}

std::string PersistenceService::shortcutStorageKey(ShortcutId id) {
    constexpr std::array<std::string_view, ConShortcutCount> ConNames{
        "toggle_ui",
        "straight_line",
        "toggle_pressure",
        "toggle_layer_panel",
        "load_brush_slot_1",
        "load_brush_slot_2",
        "load_brush_slot_3",
        "save_brush_slot_1",
        "save_brush_slot_2",
        "save_brush_slot_3",
        "toggle_immersive",
        "host_skip",
        "toggle_quick_palette",
        "hold_color_picker",
        "toggle_canvas_mask",
    };
    const auto index = static_cast<std::size_t>(id);
    if (index >= ConNames.size())
        return {};
    std::string key = "STROKORA_Shortcut_";
    key.append(ConNames[index]);
    return key;
}

bool PersistenceService::hasKeyLocked(std::string_view key) const {
    try {
        return !key.empty() && _backend.hasKey && _backend.hasKey(key);
    } catch (...) {
        return false;
    }
}

int PersistenceService::loadIntLocked(
    std::string_view key,
    int fallback) const {
    try {
        return !key.empty() && _backend.loadInt
            ? _backend.loadInt(key, fallback)
            : fallback;
    } catch (...) {
        return fallback;
    }
}

std::string PersistenceService::loadStringLocked(
    std::string_view key) const {
    try {
        return !key.empty() && _backend.loadString
            ? _backend.loadString(key)
            : std::string{};
    } catch (...) {
        return {};
    }
}

void PersistenceService::queueIntLocked(std::string key, int value) {
    PendingWrite write;
    write.kind = PendingKind::StoreInt;
    write.intValue = value;
    _pending[std::move(key)] = std::move(write);
}

void PersistenceService::queueStringLocked(
    std::string key,
    std::string value) {
    PendingWrite write;
    write.kind = PendingKind::StoreString;
    write.stringValue = std::move(value);
    _pending[std::move(key)] = std::move(write);
}

}
