#pragma once

#include "runtime/contract/settings.h"
#include "runtime/contract/lifecycle.h"
#include "runtime/config.h"
#include "runtime/game/contract/input.h"
#include <array>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace Strokora::Game::Internal {

class PersistenceService final : public Capabilities::Shortcuts {
public:
    struct Backend {
        std::function<bool(std::string_view)> hasKey;
        std::function<int(std::string_view, int)> loadInt;
        std::function<std::string(std::string_view)> loadString;
        std::function<bool(std::string_view, int)> storeInt;
        std::function<bool(std::string_view, std::string_view)> storeString;
        std::function<bool()> flush;
        std::function<bool(bool)> applyRoomPrivacy;
    };

    struct DrainResult {
        bool hasPending = false;
    };

    void initialize(Backend backend);
    bool initialEnabled(const Core::ModuleDescriptor& manifest);
    Core::SettingValue loadSetting(const Core::SettingDefinition& setting) const;
    Core::Result storeSetting(const Core::SettingDefinition& setting, const Core::SettingValue& value);
    void moduleStateChanged(const Core::ModuleDescriptor& manifest, bool enabled);
    std::optional<bool> config(Core::ModuleId id, ConfigKey key) const;
    Core::Result setConfig(Core::ModuleId id, ConfigKey key, bool value);
    std::optional<int> integerConfig(Core::ModuleId id, ConfigKey key) const;
    Core::Result setIntegerConfig(Core::ModuleId id, ConfigKey key, int value);
    ShortcutBinding binding(ShortcutId id) const noexcept override;
    ShortcutSnapshot shortcutSnapshot() const;
    Core::Result setShortcut(ShortcutId id, ShortcutBinding binding);
    Core::Result resetShortcuts();
    void updateGameShortcuts(ShortcutSnapshot snapshot);
    bool gameShortcutMatches(
        std::uint8_t action,
        ShortcutBinding pluginBinding) const noexcept;
    int loadBrushSlot(int slot, int defaultValue);
    void saveBrushSlot(int slot, int value);
    bool loadNativeLayerPanelGeometry(std::uint16_t& x,
        std::uint16_t& y,
        std::uint16_t& width,
        std::uint16_t& height, bool virtualBoard = false);
    void saveNativeLayerPanelGeometry(std::uint16_t x,
        std::uint16_t y,
        std::uint16_t width,
        std::uint16_t height, bool virtualBoard = false);
    Core::Result setRoomPrivacy(bool isHidden);
    DrainResult drain();
    void prepareShutdown() noexcept;
    void reset() noexcept;

private:
    enum class PendingKind : std::uint8_t {
        StoreInt,
        StoreString,
    };

    struct PendingWrite {
        PendingKind kind = PendingKind::StoreInt;
        int intValue = 0;
        std::string stringValue;
    };

    static std::string_view configStorageKey(ConfigKey key) noexcept;
    static bool booleanConfigBelongsTo(
        Core::ModuleId id, ConfigKey key) noexcept;
    static bool integerConfigBelongsTo(
        Core::ModuleId id, ConfigKey key) noexcept;
    static std::string moduleStorageKey(Core::ModuleId id);
    static std::string brushSlotStorageKey(int slot);
    static std::string shortcutStorageKey(ShortcutId id);
    bool hasKeyLocked(std::string_view key) const;
    int loadIntLocked(std::string_view key, int fallback) const;
    std::string loadStringLocked(std::string_view key) const;
    void queueIntLocked(std::string key, int value);
    void queueStringLocked(std::string key, std::string value);

    mutable std::mutex _mutex;
    Backend _backend;
    std::array<bool, 9> _booleanConfig{
        Strokora::SwitchDefaults::PenPressureOptimizeStart,
        Strokora::SwitchDefaults::PenPressureOptimizeEnd,
        Strokora::SwitchDefaults::PenPressureFillEndGap,
        Strokora::SwitchDefaults::PenPressureIgnoreSingleClick,
        Strokora::SwitchDefaults::VirtualLayerNumberShortcuts,
        Strokora::SwitchDefaults::VirtualLayerReverseNumberShortcuts,
        Strokora::SwitchDefaults::ColorMixingModifyDropper,
        Strokora::SwitchDefaults::ColorMixingOptimizeGameDropper,
        Strokora::SwitchDefaults::ColorMixingKeyboardPick};
    std::array<int, 1> _integerConfig{
        static_cast<int>(DefaultColorPickFallback)};
    std::array<ShortcutBinding, ConShortcutCount> _shortcuts =
        ConDefaultShortcutBindings;
    std::vector<GameShortcutBinding> _gameShortcuts;
    bool _areGameShortcutsAvailable = false;
    std::map<std::string, PendingWrite> _pending;
    bool _forceFlush = false;
    bool _isShuttingDown = false;
};

}
