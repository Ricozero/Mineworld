#pragma once

#include <entt/entt.hpp>
#include <glm/glm.hpp>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "actor/entity.h"

class ActorManager {
public:
    entt::registry& registry() { return registry_; }
    const entt::registry& registry() const { return registry_; }

    ActorId allocateId();

    entt::entity createActor(ActorId id, glm::vec3 position);
    entt::entity createPlayer(ActorId id, std::string_view name, std::optional<uint32_t> sessionId, glm::vec3 position, PlayerMode mode);
    entt::entity createRobot(ActorId id, std::string_view name, glm::vec3 position);
    bool destroyActor(ActorId id);
    void destroyEntity(entt::entity entity);
    entt::entity getEntity(ActorId id) const;
    std::vector<ActorId> findActorsByName(std::string_view name) const;
    bool setName(entt::entity entity, std::string_view name);
    void setPlayerMode(entt::entity entity, PlayerMode mode);

private:
    entt::registry registry_;
    ActorId nextId_ = 1;
    std::unordered_map<ActorId, entt::entity> idToEntity_;
};
