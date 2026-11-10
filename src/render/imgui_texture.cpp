#include "render/imgui_texture.h"

#include <cstring>
#include <limits>

#include "common/log.h"

namespace imgui_texture {
namespace {

bgfx::TextureHandle rawTexture(ImTextureID id) {
    if (id == ImTextureID_Invalid || id > UINT16_MAX) return BGFX_INVALID_HANDLE;
    return {static_cast<uint16_t>(id - 1)};
}

bool validRect(const ImTextureData& texture, const ImTextureRect& rect) {
    return rect.w > 0 && rect.h > 0 && int(rect.x) + rect.w <= texture.Width && int(rect.y) + rect.h <= texture.Height;
}

const bgfx::Memory* copyRect(const ImTextureData& texture, const ImTextureRect& rect) {
    const uint32_t pitch = uint32_t(rect.w) * 4;
    const auto* memory = bgfx::alloc(pitch * rect.h);
    for (uint32_t row = 0; row < rect.h; ++row) {
        const auto* source = texture.Pixels + (size_t(rect.y + row) * texture.Width + rect.x) * texture.BytesPerPixel;
        auto* destination = memory->data + row * pitch;
        if (texture.Format == ImTextureFormat_RGBA32) {
            std::memcpy(destination, source, pitch);
        } else {
            for (uint32_t column = 0; column < rect.w; ++column) {
                destination[column * 4 + 0] = 255;
                destination[column * 4 + 1] = 255;
                destination[column * 4 + 2] = 255;
                destination[column * 4 + 3] = source[column];
            }
        }
    }
    return memory;
}

}  // namespace

ImTextureID textureId(Handle<TextureRes> texture) {
    return texture ? (uint64_t(texture.generation) << 32) | texture.index : ImTextureID_Invalid;
}

ImTextureID textureId(bgfx::TextureHandle texture) {
    return bgfx::isValid(texture) ? ImTextureID(texture.idx) + 1 : ImTextureID_Invalid;
}

bgfx::TextureHandle resolve(const ResourceManager& resources, ImTextureID id) {
    const auto generation = static_cast<uint32_t>(id >> 32);
    if (generation == 0) return rawTexture(id);
    const auto* texture = resources.get(Handle<TextureRes>{static_cast<uint32_t>(id), generation});
    if (!texture) return BGFX_INVALID_HANDLE;
    return texture->texture;
}

bool update(ImTextureData& texture) {
    if (texture.Status == ImTextureStatus_OK || texture.Status == ImTextureStatus_Destroyed) return true;
    if (texture.Status == ImTextureStatus_WantDestroy) {
        if (texture.UnusedFrames > 0) destroy(texture);
        return true;
    }
    const uint32_t maxSize = bgfx::getCaps()->limits.maxTextureSize;
    if (!texture.Pixels || texture.Width <= 0 || texture.Height <= 0 || uint32_t(texture.Width) > maxSize || uint32_t(texture.Height) > maxSize ||
        texture.Width > UINT16_MAX || texture.Height > UINT16_MAX || uint64_t(texture.Width) * texture.Height * 4 > std::numeric_limits<uint32_t>::max() ||
        (texture.Format != ImTextureFormat_RGBA32 && texture.Format != ImTextureFormat_Alpha8)) {
        logging::error("Unsupported ImGui texture dimensions or format");
        return false;
    }
    if (texture.Status == ImTextureStatus_WantCreate) {
        uint64_t kFlags = BGFX_TEXTURE_SRGB | BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP;
        const auto handle = bgfx::createTexture2D(static_cast<uint16_t>(texture.Width), static_cast<uint16_t>(texture.Height), false, 1, bgfx::TextureFormat::RGBA8, kFlags);
        if (!bgfx::isValid(handle)) {
            logging::error("Failed to create ImGui texture");
            return false;
        }
        const ImTextureRect rect{0, 0, static_cast<uint16_t>(texture.Width), static_cast<uint16_t>(texture.Height)};
        bgfx::updateTexture2D(handle, 0, 0, 0, 0, rect.w, rect.h, copyRect(texture, rect));
        texture.SetTexID(textureId(handle));
        texture.SetStatus(ImTextureStatus_OK);
    } else if (texture.Status == ImTextureStatus_WantUpdates) {
        const auto handle = rawTexture(texture.GetTexID());
        if (!bgfx::isValid(handle)) return false;
        for (const auto& rect : texture.Updates) {
            if (!validRect(texture, rect)) return false;
        }
        for (const auto& rect : texture.Updates) {
            bgfx::updateTexture2D(handle, 0, 0, rect.x, rect.y, rect.w, rect.h, copyRect(texture, rect));
        }
        texture.SetStatus(ImTextureStatus_OK);
    }
    return true;
}

void destroy(ImTextureData& texture) {
    const auto handle = rawTexture(texture.GetTexID());
    if (bgfx::isValid(handle)) bgfx::destroy(handle);
    texture.SetTexID(ImTextureID_Invalid);
    texture.BackendUserData = nullptr;
    texture.SetStatus(ImTextureStatus_Destroyed);
}

}  // namespace imgui_texture
