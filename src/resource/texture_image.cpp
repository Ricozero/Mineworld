#include "resource/texture_image.h"

#include <bimg/decode.h>
#include <bx/allocator.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <limits>
#include <memory>

#include "common/log.h"

namespace {

const std::array<float, 256>& linearColors() {
    static const auto colors = [] {
        std::array<float, 256> result{};
        for (size_t i = 0; i < result.size(); ++i) {
            const float value = float(i) / 255.0f;
            result[i] = value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
        }
        return result;
    }();
    return colors;
}

uint8_t encodeSrgbByte(float value) {
    value = std::clamp(value, 0.0f, 1.0f);
    const float srgb = value <= 0.0031308f ? value * 12.92f : 1.055f * std::pow(value, 1.0f / 2.4f) - 0.055f;
    return static_cast<uint8_t>(std::clamp(std::lround(srgb * 255.0f), 0l, 255l));
}

}  // namespace

TextureImage makeErrorTexture(uint16_t size) {
    TextureImage image{size, size, std::vector<uint8_t>(size_t(size) * size * 4)};
    const int cell = std::max(1, int(size) / 2);
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const auto offset = (size_t(y) * size + x) * 4;
            const uint8_t color = ((x / cell + y / cell) & 1) == 0 ? 255 : 0;
            image.pixels[offset + 0] = color;
            image.pixels[offset + 1] = 0;
            image.pixels[offset + 2] = color;
            image.pixels[offset + 3] = 255;
        }
    }
    return image;
}

std::optional<TextureImage> loadTextureImage(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) {
        logging::error("Failed to read texture {}", path.string());
        return std::nullopt;
    }
    const auto size = file.tellg();
    if (size <= 0 || size > std::numeric_limits<uint32_t>::max()) return std::nullopt;
    std::vector<uint8_t> bytes(static_cast<size_t>(size));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size))) return std::nullopt;

    bx::DefaultAllocator allocator;
    const std::unique_ptr<bimg::ImageContainer, decltype(&bimg::imageFree)> image(bimg::imageParse(&allocator, bytes.data(), static_cast<uint32_t>(bytes.size()), bimg::TextureFormat::RGBA8), bimg::imageFree);
    if (!image) {
        logging::error("Failed to decode texture {}", path.string());
        return std::nullopt;
    }
    if (image->m_cubeMap || image->m_depth > 1 || image->m_numLayers != 1 || image->m_width == 0 || image->m_height == 0 || image->m_width > UINT16_MAX || image->m_height > UINT16_MAX) {
        logging::error("Unsupported 2D texture dimensions: {}", path.string());
        return std::nullopt;
    }
    bimg::ImageMip mip;
    if (!bimg::imageGetRawData(*image, 0, 0, image->m_data, image->m_size, mip) || mip.m_format != bimg::TextureFormat::RGBA8 || mip.m_size != uint64_t(image->m_width) * image->m_height * 4) {
        logging::error("Unsupported 2D texture format: {}", path.string());
        return std::nullopt;
    }
    return TextureImage{static_cast<uint16_t>(image->m_width), static_cast<uint16_t>(image->m_height), {mip.m_data, mip.m_data + mip.m_size}};
}

std::vector<TextureImage> generateTextureMips(TextureImage image, bool srgb) {
    if (image.width == 0 || image.height == 0 || image.pixels.size() != size_t(image.width) * image.height * 4) return {};
    std::vector<TextureImage> levels;
    levels.push_back(std::move(image));
    const auto& colors = linearColors();
    while (levels.back().width > 1 || levels.back().height > 1) {
        const auto& source = levels.back();
        TextureImage target;
        target.width = std::max<uint16_t>(1, source.width / 2);
        target.height = std::max<uint16_t>(1, source.height / 2);
        target.pixels.resize(size_t(target.width) * target.height * 4);
        for (uint16_t y = 0; y < target.height; ++y) {
            for (uint16_t x = 0; x < target.width; ++x) {
                std::array<float, 3> sum{};
                float alphaSum = 0.0f;
                for (int dy = 0; dy < 2; ++dy) {
                    for (int dx = 0; dx < 2; ++dx) {
                        const int sx = std::min(int(x) * 2 + dx, int(source.width) - 1);
                        const int sy = std::min(int(y) * 2 + dy, int(source.height) - 1);
                        const size_t offset = (size_t(sy) * source.width + sx) * 4;
                        const float alpha = float(source.pixels[offset + 3]) / 255.0f;
                        for (size_t channel = 0; channel < sum.size(); ++channel) {
                            const auto value = source.pixels[offset + channel];
                            sum[channel] += (srgb ? colors[value] : float(value) / 255.0f) * alpha;
                        }
                        alphaSum += alpha;
                    }
                }
                const size_t offset = (size_t(y) * target.width + x) * 4;
                for (size_t channel = 0; channel < sum.size(); ++channel) {
                    const float value = alphaSum > 0.0f ? sum[channel] / alphaSum : 0.0f;
                    target.pixels[offset + channel] = srgb ? encodeSrgbByte(value) : static_cast<uint8_t>(std::lround(value * 255.0f));
                }
                target.pixels[offset + 3] = static_cast<uint8_t>(std::lround(alphaSum * 255.0f / 4.0f));
            }
        }
        levels.push_back(std::move(target));
    }
    return levels;
}
