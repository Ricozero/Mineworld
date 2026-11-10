#pragma once

#include <bgfx/bgfx.h>

#include <filesystem>

#include "resource/resource_manager.h"

struct TextureDesc {
    std::filesystem::path path;
    uint64_t flags = BGFX_TEXTURE_SRGB | BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP;

    bool operator==(const TextureDesc&) const = default;
};

struct TextureRes {
    using Description = TextureDesc;

    TextureRes(bgfx::TextureHandle texture, uint16_t width, uint16_t height) : texture(texture), width(width), height(height) {}
    ~TextureRes();
    TextureRes(const TextureRes&) = delete;
    TextureRes& operator=(const TextureRes&) = delete;

    const bgfx::TextureHandle texture;
    const uint16_t width;
    const uint16_t height;
};

bool registerTextureLoader(ResourceManager& resources, const std::filesystem::path& baseDir);
