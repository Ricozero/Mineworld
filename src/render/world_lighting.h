#pragma once

#include <cmath>
#include <cstdint>
#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/packing.hpp>

#include "common/color_space.h"

namespace world_lighting {

inline uint32_t packNormal(glm::vec3 normal) {
    return glm::packUnorm4x8(glm::vec4((normal * 127.0f + 128.0f) / 255.0f, 1.0f));
}

struct Lighting {
    glm::vec3 sunDirection;
    glm::vec3 sunColor;
    glm::vec3 moonColor;
    glm::vec3 ambientColor;
    glm::vec3 skyColor;
    glm::vec3 sunDiskColor;
    glm::vec3 moonDiskColor;
};

inline Lighting evaluate(double phase) {
    Lighting lighting;
    const float angle = static_cast<float>((phase - 0.25) * glm::two_pi<double>());
    lighting.sunDirection = glm::vec3(std::cos(angle), std::sin(angle), 0.0f);

    const float height = lighting.sunDirection.y;
    const float daylight = glm::smoothstep(-0.16f, 0.20f, height);
    const float sunlight = glm::smoothstep(-0.02f, 0.12f, height);
    const float moonlight = glm::smoothstep(-0.02f, 0.12f, -height);
    const float warm = 1.0f - glm::smoothstep(0.0f, 0.4f, std::abs(height));

    const glm::vec3 sunTint = glm::mix(srgbColor(1.0f, 0.97f, 0.88f), srgbColor(1.0f, 0.48f, 0.20f), warm);
    lighting.sunColor = sunTint * (0.65f * sunlight);
    lighting.moonColor = srgbColor(0.62f, 0.72f, 1.0f) * (0.12f * moonlight);
    lighting.ambientColor = glm::mix(glm::vec3(0.035f, 0.045f, 0.075f), glm::vec3(0.30f, 0.32f, 0.35f), daylight);

    const glm::vec3 daySky = srgbColor(0.53f, 0.74f, 0.95f);
    const glm::vec3 nightSky = srgbColor(0.035f, 0.05f, 0.10f);
    const glm::vec3 twilightSky = srgbColor(0.68f, 0.34f, 0.28f);
    lighting.skyColor = glm::mix(nightSky, daySky, daylight);
    lighting.skyColor = glm::mix(lighting.skyColor, twilightSky, warm * 0.65f);

    lighting.sunDiskColor = glm::mix(srgbColor(1.0f, 0.95f, 0.75f), srgbColor(1.0f, 0.50f, 0.20f), warm);
    lighting.moonDiskColor = srgbColor(0.80f, 0.86f, 1.0f);
    return lighting;
}

}  // namespace world_lighting
