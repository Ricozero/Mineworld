#pragma once

#include <entt/entt.hpp>

class ChunkMap;

namespace actor_simulation {

void applyControllerInput(entt::registry& registry, entt::entity entity, bool consumeJump);
void refreshGrounded(const ChunkMap& chunkMap, entt::registry& registry, entt::entity entity);
void simulatePhysics(const ChunkMap& chunkMap, entt::registry& registry, entt::entity entity, float deltaTime);

}  // namespace actor_simulation
