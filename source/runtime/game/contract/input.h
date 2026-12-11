#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace Strokora::Game {

bool gameShortcutKeysEquivalent(int left, int right) noexcept;

enum class ShortcutId : std::uint8_t {
    ToggleUi,
    StraightLine,
    TogglePressure,
    ToggleLayerPanel,
    LoadBrushSlot1,
    LoadBrushSlot2,
    LoadBrushSlot3,
    SaveBrushSlot1,
    SaveBrushSlot2,
    SaveBrushSlot3,
    ToggleImmersive,
    HostSkip,
    ToggleQuickPalette,
    HoldColorPicker,
    ToggleCanvasMask,
    Count,
};

inline constexpr std::size_t ConShortcutCount =
    static_cast<std::size_t>(ShortcutId::Count);

enum class ShortcutModifier : std::uint8_t {
    None = 0,
    Control = 1u << 0,
    Shift = 1u << 1,
    Alt = 1u << 2,
};

constexpr ShortcutModifier operator|(
    ShortcutModifier left,
    ShortcutModifier right) noexcept {
    return static_cast<ShortcutModifier>(
        static_cast<std::uint8_t>(left) |
        static_cast<std::uint8_t>(right));
}

constexpr bool hasShortcutModifier(
    ShortcutModifier value,
    ShortcutModifier expected) noexcept {
    return (static_cast<std::uint8_t>(value) &
            static_cast<std::uint8_t>(expected)) != 0;
}

struct ShortcutBinding {
    int key = 0;
    ShortcutModifier modifiers = ShortcutModifier::None;

    constexpr bool operator==(const ShortcutBinding& other) const noexcept {
        return key == other.key && modifiers == other.modifiers;
    }
    constexpr bool operator!=(const ShortcutBinding& other) const noexcept {
        return !(*this == other);
    }
};

struct GameShortcutBinding {
    ShortcutBinding binding;
    std::uint8_t action = 0;
};

struct ShortcutSnapshot {
    std::array<ShortcutBinding, ConShortcutCount> bindings{};
    std::vector<GameShortcutBinding> gameBindings;
    bool areGameBindingsAvailable = false;
};

namespace ShortcutKeys {
inline constexpr int ConSpace = 0x20;
inline constexpr int ConRightArrow = 0x27;
inline constexpr int ConLeftShift = 0xA0;
inline constexpr int ConRightShift = 0xA1;
inline constexpr int ConSemicolon = 0xBA;
inline constexpr int ConGrave = 0xC0;
}

constexpr bool shortcutAllowsModifiers(ShortcutId id) noexcept {
    return id == ShortcutId::SaveBrushSlot1 ||
        id == ShortcutId::SaveBrushSlot2 ||
        id == ShortcutId::SaveBrushSlot3 ||
        id == ShortcutId::HostSkip;
}

inline constexpr std::array<ShortcutBinding, ConShortcutCount>
    ConDefaultShortcutBindings{{
        {ShortcutKeys::ConRightShift, ShortcutModifier::None},
        {ShortcutKeys::ConLeftShift, ShortcutModifier::None},
        {ShortcutKeys::ConSemicolon, ShortcutModifier::None},
        {ShortcutKeys::ConGrave, ShortcutModifier::None},
        {'J', ShortcutModifier::None},
        {'K', ShortcutModifier::None},
        {'L', ShortcutModifier::None},
        {'J', ShortcutModifier::Control},
        {'K', ShortcutModifier::Control},
        {'L', ShortcutModifier::Control},
        {ShortcutKeys::ConSpace, ShortcutModifier::None},
        {ShortcutKeys::ConRightArrow, ShortcutModifier::Shift},
        {'I', ShortcutModifier::None},
        {'G', ShortcutModifier::None},
        {0x77, ShortcutModifier::None},
    }};

constexpr bool isReservedLayerShortcutKey(int key) noexcept {
    return key >= '1' && key <= '9';
}

constexpr bool isValidShortcutBinding(
    ShortcutId id,
    ShortcutBinding binding) noexcept {
    const auto index = static_cast<std::size_t>(id);
    const auto modifiers = static_cast<std::uint8_t>(binding.modifiers);
    constexpr auto ConKnownModifiers = static_cast<std::uint8_t>(
        ShortcutModifier::Control) |
        static_cast<std::uint8_t>(ShortcutModifier::Shift) |
        static_cast<std::uint8_t>(ShortcutModifier::Alt);
    return index < ConShortcutCount &&
        binding.key > 0 && binding.key < 256 &&
        !isReservedLayerShortcutKey(binding.key) &&
        (modifiers & ~ConKnownModifiers) == 0 &&
        (shortcutAllowsModifiers(id) ||
         binding.modifiers == ShortcutModifier::None);
}

std::string shortcutBindingText(ShortcutBinding binding);
bool gameShortcutConflicts(
    ShortcutBinding pluginBinding,
    ShortcutBinding gameBinding) noexcept;

}

namespace Strokora::Game::Capabilities {

namespace InputKeys {
inline constexpr int ConMouseLeft = 0x01;
inline constexpr int ConMouseRight = 0x02;
inline constexpr int ConControl = 0x11;
inline constexpr int ConShift = 0x10;
inline constexpr int ConAlt = 0x12;
inline constexpr int ConLeftShift = 0xA0;
inline constexpr int ConRightShift = 0xA1;
inline constexpr int ConLeftControl = 0xA2;
inline constexpr int ConRightControl = 0xA3;
inline constexpr int ConLeftAlt = 0xA4;
inline constexpr int ConRightAlt = 0xA5;
inline constexpr int ConWheelDelta = 120;
}

struct InputFrame {
    static constexpr std::size_t ConKeyCount = 256;
    std::array<std::uint8_t, ConKeyCount> isKeyDown{};
    std::array<std::uint8_t, ConKeyCount> isPressed{};
    int wheelDelta = 0;
    std::uint64_t sequence = 0;

    bool isDown(int key) const noexcept {
        return key >= 0 && key < static_cast<int>(ConKeyCount) &&
               isKeyDown[static_cast<std::size_t>(key)] != 0;
    }

    bool isPressedThisFrame(int key) const noexcept {
        return key >= 0 && key < static_cast<int>(ConKeyCount) &&
               isPressed[static_cast<std::size_t>(key)] != 0;
    }
};

inline ShortcutModifier shortcutModifiersDown(
    const InputFrame& frame) noexcept {
    ShortcutModifier result = ShortcutModifier::None;
    if (frame.isDown(InputKeys::ConControl) ||
        frame.isDown(InputKeys::ConLeftControl) ||
        frame.isDown(InputKeys::ConRightControl)) {
        result = result | ShortcutModifier::Control;
    }
    if (frame.isDown(InputKeys::ConShift) ||
        frame.isDown(InputKeys::ConLeftShift) ||
        frame.isDown(InputKeys::ConRightShift)) {
        result = result | ShortcutModifier::Shift;
    }
    if (frame.isDown(InputKeys::ConAlt) ||
        frame.isDown(InputKeys::ConLeftAlt) ||
        frame.isDown(InputKeys::ConRightAlt)) {
        result = result | ShortcutModifier::Alt;
    }
    return result;
}

inline ShortcutModifier shortcutEffectiveModifiers(
    ShortcutBinding binding) noexcept {
    ShortcutModifier result = binding.modifiers;
    if (binding.key == InputKeys::ConControl ||
        binding.key == InputKeys::ConLeftControl ||
        binding.key == InputKeys::ConRightControl) {
        result = result | ShortcutModifier::Control;
    }
    if (binding.key == InputKeys::ConShift ||
        binding.key == InputKeys::ConLeftShift ||
        binding.key == InputKeys::ConRightShift) {
        result = result | ShortcutModifier::Shift;
    }
    if (binding.key == InputKeys::ConAlt ||
        binding.key == InputKeys::ConLeftAlt ||
        binding.key == InputKeys::ConRightAlt) {
        result = result | ShortcutModifier::Alt;
    }
    return result;
}

inline bool shortcutModifiersMatch(
    const InputFrame& frame,
    ShortcutBinding binding) noexcept {
    return shortcutModifiersDown(frame) ==
        shortcutEffectiveModifiers(binding);
}

inline bool isShortcutPressed(
    const InputFrame& frame,
    ShortcutBinding binding) noexcept {
    return frame.isPressedThisFrame(binding.key) &&
        shortcutModifiersMatch(frame, binding);
}

class Input {
public:
    virtual ~Input() = default;
    virtual InputFrame snapshot() const noexcept = 0;
    virtual bool isLiveDown(int key) const noexcept = 0;
    virtual std::uint64_t frameSequence() const noexcept = 0;
};

inline bool isShortcutLiveDown(
    const Input& input,
    ShortcutBinding binding) noexcept {
    ShortcutModifier active = ShortcutModifier::None;
    if (input.isLiveDown(InputKeys::ConControl) ||
        input.isLiveDown(InputKeys::ConLeftControl) ||
        input.isLiveDown(InputKeys::ConRightControl)) {
        active = active | ShortcutModifier::Control;
    }
    if (input.isLiveDown(InputKeys::ConShift) ||
        input.isLiveDown(InputKeys::ConLeftShift) ||
        input.isLiveDown(InputKeys::ConRightShift)) {
        active = active | ShortcutModifier::Shift;
    }
    if (input.isLiveDown(InputKeys::ConAlt) ||
        input.isLiveDown(InputKeys::ConLeftAlt) ||
        input.isLiveDown(InputKeys::ConRightAlt)) {
        active = active | ShortcutModifier::Alt;
    }
    return input.isLiveDown(binding.key) &&
        active == shortcutEffectiveModifiers(binding);
}

class Shortcuts {
public:
    virtual ~Shortcuts() = default;
    virtual ShortcutBinding binding(ShortcutId id) const noexcept = 0;
};

class InputCursor final {
public:
    std::optional<InputFrame> consume(const Input& input) noexcept {
        InputFrame frame = input.snapshot();
        if (frame.sequence == _lastSequence)
            return std::nullopt;
        _lastSequence = frame.sequence;
        return frame;
    }

    void synchronize(const Input& input) noexcept {
        _lastSequence = input.frameSequence();
    }

private:
    std::uint64_t _lastSequence = 0;
};

}
