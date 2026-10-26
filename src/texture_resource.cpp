#include "texture_resource.h"

#include <bimg/decode.h>
#include <bx/allocator.h>

#include <fstream>
#include <limits>
#include <memory>
#include <vector>

#include "log.h"

namespace {

std::unique_ptr<TextureRes> loadTexture(const std::filesystem::path& path, uint64_t flags) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) {
        logging::error("Failed to read texture {}", path.string());
        return nullptr;
    }
    const auto size = file.tellg();
    if (size <= 0 || size > std::numeric_limits<uint32_t>::max()) return nullptr;
    std::vector<uint8_t> bytes(static_cast<size_t>(size));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size))) return nullptr;

    bx::DefaultAllocator allocator;
    const std::unique_ptr<bimg::ImageContainer, decltype(&bimg::imageFree)> image(
        bimg::imageParse(&allocator, bytes.data(), static_cast<uint32_t>(bytes.size()), bimg::TextureFormat::RGBA8), bimg::imageFree);
    if (!image) {
        logging::error("Failed to decode texture {}", path.string());
        return nullptr;
    }
    const uint32_t maxSize = bgfx::getCaps()->limits.maxTextureSize;
    if (image->m_cubeMap || image->m_depth > 1 || image->m_numLayers != 1 || image->m_width == 0 || image->m_height == 0 ||
        image->m_width > maxSize || image->m_height > maxSize || image->m_width > UINT16_MAX || image->m_height > UINT16_MAX) {
        logging::error("Unsupported 2D texture dimensions: {}", path.string());
        return nullptr;
    }
    bimg::ImageMip mip;
    if (!bimg::imageGetRawData(*image, 0, 0, image->m_data, image->m_size, mip) || mip.m_format != bimg::TextureFormat::RGBA8 ||
        !bgfx::isTextureValid(0, false, 1, bgfx::TextureFormat::RGBA8, flags)) {
        logging::error("Unsupported 2D texture format: {}", path.string());
        return nullptr;
    }
    const auto width = static_cast<uint16_t>(image->m_width);
    const auto height = static_cast<uint16_t>(image->m_height);
    const auto texture = bgfx::createTexture2D(width, height, false, 1, bgfx::TextureFormat::RGBA8, flags, bgfx::copy(mip.m_data, mip.m_size));
    if (!bgfx::isValid(texture)) {
        logging::error("Failed to create texture {}", path.string());
        return nullptr;
    }
    try {
        bgfx::setName(texture, path.string().c_str());
        return std::make_unique<TextureRes>(texture, width, height);
    } catch (...) {
        bgfx::destroy(texture);
        throw;
    }
}

}  // namespace

TextureRes::~TextureRes() {
    if (bgfx::isValid(texture)) bgfx::destroy(texture);
}

bool registerTextureLoader(ResourceManager& resources, const std::filesystem::path& baseDir) {
    return resources.registerLoader<TextureRes>([baseDir](const TextureDesc& description) {
        return loadTexture((baseDir / description.path).lexically_normal(), description.flags);
    });
}
