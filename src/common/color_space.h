#pragma once

#include <cstdint>
#include <glm/glm.hpp>
#include <glm/gtc/color_space.hpp>

inline glm::vec3 srgbColor(float r, float g, float b) {
    return glm::convertSRGBToLinear(glm::vec3(r, g, b));
}

inline glm::vec4 srgbColor(float r, float g, float b, float a) {
    return glm::vec4(srgbColor(r, g, b), a);
}

inline glm::vec4 srgbColor(uint32_t rgba) {
    return srgbColor(float((rgba >> 24) & 0xff) / 255.0f,
                     float((rgba >> 16) & 0xff) / 255.0f,
                     float((rgba >> 8) & 0xff) / 255.0f,
                     float(rgba & 0xff) / 255.0f);
}
