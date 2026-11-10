#pragma once

template <typename T>
constexpr T cycleMode(T current) {
    return static_cast<T>((static_cast<int>(current) + 1) % static_cast<int>(T::Count));
}
