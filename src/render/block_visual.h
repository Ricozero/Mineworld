#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "chunk/block.h"

inline constexpr uint16_t kBlockTextureSize = 32;

enum class BlockTexture : int16_t {
    Missing,
    Stone,
    Dirt,
    GrassTop,
    GrassSide,
    WoodTop,
    WoodSide,
    Leaves,
    Water,
    Sand,
    Count,
};

inline constexpr std::array<const char*, static_cast<size_t>(BlockTexture::Count)> kBlockTextureFiles = {
    "",
    "stone.png",
    "dirt.png",
    "grass_top.png",
    "grass_side.png",
    "wood_top.png",
    "wood_side.png",
    "leaves.png",
    "water.png",
    "sand.png",
};

inline constexpr auto kBlockFaceTextures = [] {
    using enum BlockTexture;
    return std::array<std::array<BlockTexture, 6>, static_cast<size_t>(BlockType::Count)>{{
        {Missing, Missing, Missing, Missing, Missing, Missing},
        {Stone, Stone, Stone, Stone, Stone, Stone},
        {Dirt, Dirt, Dirt, Dirt, Dirt, Dirt},
        {GrassSide, GrassSide, GrassTop, Dirt, GrassSide, GrassSide},
        {WoodSide, WoodSide, WoodTop, WoodTop, WoodSide, WoodSide},
        {Leaves, Leaves, Leaves, Leaves, Leaves, Leaves},
        {Water, Water, Water, Water, Water, Water},
        {Sand, Sand, Sand, Sand, Sand, Sand},
    }};
}();

constexpr int16_t blockTextureLayer(BlockType type, size_t face) {
    if (type >= BlockType::Count || face >= 6) return static_cast<int16_t>(BlockTexture::Missing);
    return static_cast<int16_t>(kBlockFaceTextures[static_cast<size_t>(type)][face]);
}
