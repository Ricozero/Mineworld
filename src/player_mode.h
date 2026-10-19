#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

enum class PlayerMode : uint8_t {
    Survival,
    Creative,
    Spectator,
    Count,
};

enum class PlayerMovement : uint8_t {
    Walking,
    Flying,
};

namespace player_rules {

template <typename T>
struct ModeRule {
    std::array<T, static_cast<size_t>(PlayerMode::Count)> values;

    constexpr T operator[](PlayerMode mode) const {
        const auto index = static_cast<size_t>(mode);
        return values[index < values.size() ? index : static_cast<size_t>(PlayerMode::Survival)];
    }
};

template <typename T, typename... Rest>
constexpr ModeRule<T> makeModeRule(T first, Rest... rest) {
    static_assert(sizeof...(rest) + 1 == static_cast<size_t>(PlayerMode::Count), "Each rule must specify a value for every player mode.");
    return {std::array{first, rest...}};
}

inline constexpr auto movement = makeModeRule(PlayerMovement::Walking, PlayerMovement::Flying, PlayerMovement::Flying);
inline constexpr auto collides = makeModeRule(true, true, false);
inline constexpr auto canInteractBlocks = makeModeRule(true, true, false);
inline constexpr auto modelVisible = makeModeRule(true, true, false);

}  // namespace player_rules
