#pragma once

#include <cstdint>

namespace Strokora::Game {

enum class Capability : std::uint64_t {
    None = 0,
    Hooks = 1ull << 0,
    Input = 1ull << 1,
    Undo = 1ull << 2,
    Brush = 1ull << 3,
    Layers = 1ull << 5,
    Pressure = 1ull << 6,
    Palette = 1ull << 7,
    Scissors = 1ull << 9,
    Shapes = 1ull << 10,
    Immersive = 1ull << 11,
    Chain = 1ull << 13,
    Canvas = 1ull << 14,
    Privacy = 1ull << 15,
    Ui = 1ull << 16,
    Shortcuts = 1ull << 17,
};

constexpr Capability operator|(Capability left, Capability right) noexcept {
    return static_cast<Capability>(
        static_cast<std::uint64_t>(left) |
        static_cast<std::uint64_t>(right));
}

constexpr Capability operator&(Capability left, Capability right) noexcept {
    return static_cast<Capability>(
        static_cast<std::uint64_t>(left) &
        static_cast<std::uint64_t>(right));
}

constexpr Capability& operator|=(Capability& left, Capability right) noexcept {
    left = left | right;
    return left;
}

constexpr bool containsCapabilities(
    Capability available,
    Capability required) noexcept {
    return (available & required) == required;
}

}
