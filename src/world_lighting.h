#pragma once

#include <glm/glm.hpp>

namespace world_lighting {

inline const glm::vec3 kLightDirection = glm::normalize(glm::vec3(0.4f, 1.0f, 0.55f));
inline constexpr float kAmbient = 0.3f;

inline float shade(glm::vec3 worldNormal) {
    const float wrapped = glm::dot(worldNormal, kLightDirection) * 0.5f + 0.5f;
    return kAmbient + (1.0f - kAmbient) * wrapped;
}

}  // namespace world_lighting
