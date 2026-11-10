#include "resource/texture_resource.h"

#include <memory>

#include "common/log.h"
#include "resource/texture_image.h"

namespace {

std::unique_ptr<TextureRes> loadTexture(const std::filesystem::path& path, uint64_t flags) {
    const auto image = loadTextureImage(path);
    if (!image) return nullptr;
    const uint32_t maxSize = bgfx::getCaps()->limits.maxTextureSize;
    if (image->width > maxSize || image->height > maxSize) {
        logging::error("Unsupported 2D texture dimensions: {}", path.string());
        return nullptr;
    }
    if (!bgfx::isTextureValid(0, false, 1, bgfx::TextureFormat::RGBA8, flags)) {
        logging::error("Unsupported 2D texture format: {}", path.string());
        return nullptr;
    }
    const auto width = image->width;
    const auto height = image->height;
    const auto texture = bgfx::createTexture2D(width, height, false, 1, bgfx::TextureFormat::RGBA8, flags,
                                               bgfx::copy(image->pixels.data(), static_cast<uint32_t>(image->pixels.size())));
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
