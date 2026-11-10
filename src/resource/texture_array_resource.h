#pragma once

#include <bgfx/bgfx.h>

#include <filesystem>
#include <vector>

#include "resource/resource_manager.h"

struct TextureArrayDesc {
    uint16_t size = 32;
    std::vector<std::filesystem::path> paths;
    uint64_t flags = BGFX_TEXTURE_SRGB | BGFX_SAMPLER_MIN_POINT | BGFX_SAMPLER_MAG_POINT;

    bool operator==(const TextureArrayDesc&) const = default;
};

struct TextureArrayRes {
    using Description = TextureArrayDesc;

    TextureArrayRes(bgfx::TextureHandle texture, uint16_t size, uint16_t layers, uint8_t mips)
        : texture(texture), size(size), layers(layers), mips(mips) {}
    ~TextureArrayRes();
    TextureArrayRes(const TextureArrayRes&) = delete;
    TextureArrayRes& operator=(const TextureArrayRes&) = delete;

    const bgfx::TextureHandle texture;
    const uint16_t size;
    const uint16_t layers;
    const uint8_t mips;
};

bool registerTextureArrayLoader(ResourceManager& resources, const std::filesystem::path& baseDir);
