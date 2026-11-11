#pragma once

#include <entt/entt.hpp>
#include <glm/glm.hpp>
#include <optional>

#include "actor/entity.h"

class ChunkMap;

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

std::optional<BlockHit> selectPlayerBlock(const ChunkMap& chunkMap, const TransformComponent& transform);
std::optional<glm::ivec3> blockEditTarget(const ChunkMap& chunkMap, const entt::registry& registry, entt::entity player, BlockEditAction action);
