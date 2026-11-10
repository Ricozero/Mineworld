#pragma once

#include <glm/glm.hpp>

struct PlayerModelDefinition {
    glm::vec3 bodyCenter{0.0f, 0.65f, 0.0f};
    glm::vec3 bodyHalfSize{0.30f, 0.62f, 0.22f};
    glm::vec3 neckOffset{0.0f, 1.25f, 0.0f};
    glm::vec3 headCenter{0.0f, 0.30f, 0.0f};
    glm::vec3 headHalfSize{0.28f};
    float eyeHeightFraction = 0.625f;

    constexpr float eyeHeight() const {
        return neckOffset.y + headCenter.y + headHalfSize.y * (2.0f * eyeHeightFraction - 1.0f);
    }
};

inline constexpr PlayerModelDefinition kPlayerModel{};
