#include "gameplay/block_interaction.h"

#include <cmath>
#include <limits>

#include "actor/player_model.h"
#include "chunk/chunk_layout.h"
#include "chunk/chunk_map.h"
#include "common/orientation.h"

std::optional<BlockHit> selectPlayerBlock(const ChunkMap& chunkMap, const TransformComponent& transform) {
    const glm::vec3 origin = transform.position + glm::vec3(0.0f, kPlayerModel.eyeHeight(), 0.0f);
    const glm::dvec3 ray{orientation::fromYawPitchDegrees(transform.rotation.y, transform.rotation.x).forward};
    for (int axis = 0; axis < 3; ++axis) {
        if (!std::isfinite(origin[axis]) || !std::isfinite(ray[axis]) ||
            origin[axis] < ChunkLayout::kWorldMin[axis] || origin[axis] >= ChunkLayout::kWorldMax[axis]) return std::nullopt;
    }
    glm::ivec3 cell = ChunkLayout::worldToBlock(origin);
    glm::ivec3 step{0};
    glm::dvec3 next{std::numeric_limits<double>::infinity()};
    glm::dvec3 delta{std::numeric_limits<double>::infinity()};
    for (int axis = 0; axis < 3; ++axis) {
        if (ray[axis] == 0.0) continue;
        step[axis] = ray[axis] > 0.0 ? 1 : -1;
        const double boundary = static_cast<double>(cell[axis]) + (step[axis] > 0 ? 1.0 : 0.0);
        next[axis] = (boundary - origin[axis]) / ray[axis];
        delta[axis] = std::abs(1.0 / ray[axis]);
    }

    glm::ivec3 normal{0};
    double distance = 0.0;
    while (distance <= kBlockReach) {
        const BlockQueryResult result = chunkMap.queryBlock(cell);
        if (result == BlockQueryResult::Unknown) return std::nullopt;
        if (result == BlockQueryResult::Solid) return BlockHit{cell, normal, static_cast<float>(distance)};
        int axis = 0;
        if (next.y < next[axis]) axis = 1;
        if (next.z < next[axis]) axis = 2;
        distance = next[axis];
        cell[axis] += step[axis];
        normal = glm::ivec3(0);
        normal[axis] = -step[axis];
        next[axis] += delta[axis];
    }
    return std::nullopt;
}

std::optional<glm::ivec3> blockEditTarget(const ChunkMap& chunkMap, const entt::registry& registry, entt::entity player, BlockEditAction action) {
    if (!registry.valid(player) || !registry.all_of<TransformComponent, PlayerComponent>(player) ||
        !player_rules::canInteractBlocks[registry.get<PlayerComponent>(player).mode]) return std::nullopt;
    const auto hit = selectPlayerBlock(chunkMap, registry.get<TransformComponent>(player));
    if (!hit) return std::nullopt;
    if (action == BlockEditAction::Break) return hit->blockPos;
    if (hit->faceNormal == glm::ivec3(0)) return std::nullopt;
    const glm::ivec3 target = hit->blockPos + hit->faceNormal;
    if (!ChunkLayout::isChunkInWorld(ChunkLayout::blockToChunk(target)) ||
        chunkMap.queryBlock(target) != BlockQueryResult::Empty) return std::nullopt;

    const glm::vec3 blockMin(target);
    const glm::vec3 blockMax = blockMin + glm::vec3(1.0f);
    for (auto entity : registry.view<TransformComponent, BoxColliderComponent>()) {
        const auto& transform = registry.get<TransformComponent>(entity);
        const auto& collider = registry.get<BoxColliderComponent>(entity);
        const glm::vec3 center = transform.position + collider.offset;
        const glm::vec3 halfSize = collider.size * 0.5f;
        if (glm::all(glm::lessThan(blockMin, center + halfSize)) &&
            glm::all(glm::greaterThan(blockMax, center - halfSize))) return std::nullopt;
    }
    return target;
}
