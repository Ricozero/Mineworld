#pragma once

#include <entt/entt.hpp>
#include <glm/glm.hpp>
#include <optional>

#include "entity.h"

class VoxelWorld;

inline constexpr float kPlayerEyeHeight = 1.62f;
inline constexpr float kBlockReach = 5.0f;

enum class BlockEditAction : uint8_t {
    Break,
    Place,
    Count,
};

struct BlockHit {
    glm::ivec3 blockPos{0};
    glm::ivec3 faceNormal{0};
    float distance = 0.0f;
};

std::optional<BlockHit> selectPlayerBlock(const VoxelWorld& world, const TransformComponent& transform);
std::optional<glm::ivec3> blockEditTarget(const VoxelWorld& world, const entt::registry& registry, entt::entity player, BlockEditAction action);
