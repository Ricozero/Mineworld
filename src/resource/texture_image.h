#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>

struct TextureImage {
    uint16_t width = 0;
    uint16_t height = 0;
    std::vector<uint8_t> pixels;
};

TextureImage makeErrorTexture(uint16_t size);
std::optional<TextureImage> loadTextureImage(const std::filesystem::path& path);
std::vector<TextureImage> generateTextureMips(TextureImage image, bool srgb = true);
