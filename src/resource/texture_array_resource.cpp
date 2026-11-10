#include "resource/texture_array_resource.h"

#include <bit>
#include <limits>

#include "common/log.h"
#include "resource/texture_image.h"

namespace {

std::unique_ptr<TextureArrayRes> loadTextureArray(const std::filesystem::path& baseDir, const TextureArrayDesc& description) {
    const auto* caps = bgfx::getCaps();
    const uint16_t size = description.size;
    const size_t layerCount = description.paths.size() + 1;
    if (!(caps->supported & BGFX_CAPS_TEXTURE_2D_ARRAY) || size == 0 || !std::has_single_bit(size) || size > caps->limits.maxTextureSize ||
        layerCount > caps->limits.maxTextureLayers || layerCount > uint32_t(INT16_MAX) + 1) {
        logging::error("Unsupported texture array size {} or layer count {}", size, layerCount);
        return nullptr;
    }
    const auto layers = static_cast<uint16_t>(layerCount);
    if (!bgfx::isTextureValid(0, false, layers, bgfx::TextureFormat::RGBA8, description.flags)) return nullptr;
    const auto mips = static_cast<uint8_t>(std::bit_width(size));
    const bool srgb = (description.flags & BGFX_TEXTURE_SRGB) != 0;
    uint64_t bytesPerLayer = 0;
    for (uint32_t mipSize = size; mipSize > 0; mipSize >>= 1) bytesPerLayer += uint64_t(mipSize) * mipSize * 4;
    if (bytesPerLayer * layerCount > std::numeric_limits<uint32_t>::max()) return nullptr;
    std::vector<uint8_t> pixels;
    pixels.reserve(static_cast<size_t>(bytesPerLayer * layerCount));
    for (size_t layer = 0; layer < layerCount; ++layer) {
        std::optional<TextureImage> image;
        if (layer > 0) {
            const auto path = (baseDir / description.paths[layer - 1]).lexically_normal();
            image = loadTextureImage(path);
            if (!image || image->width != size || image->height != size) {
                logging::warn("Using error texture for array layer {}: {} (expected {}x{})", layer, path.string(), size, size);
                image.reset();
            }
        }
        if (!image) image = makeErrorTexture(size);
        for (const auto& mip : generateTextureMips(std::move(*image), srgb)) pixels.insert(pixels.end(), mip.pixels.begin(), mip.pixels.end());
    }
    const auto texture = bgfx::createTexture2D(size, size, true, layers, bgfx::TextureFormat::RGBA8, description.flags,
                                               bgfx::copy(pixels.data(), static_cast<uint32_t>(pixels.size())));
    if (!bgfx::isValid(texture)) return nullptr;
    try {
        bgfx::setName(texture, "TextureArray");
        return std::make_unique<TextureArrayRes>(texture, size, layers, mips);
    } catch (...) {
        bgfx::destroy(texture);
        throw;
    }
}

}  // namespace

TextureArrayRes::~TextureArrayRes() {
    if (bgfx::isValid(texture)) bgfx::destroy(texture);
}

bool registerTextureArrayLoader(ResourceManager& resources, const std::filesystem::path& baseDir) {
    return resources.registerLoader<TextureArrayRes>([baseDir](const TextureArrayDesc& description) { return loadTextureArray(baseDir, description); });
}
