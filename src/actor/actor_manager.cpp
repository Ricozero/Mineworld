#include "actor/actor_manager.h"

#include <stdexcept>

#include "common/color_space.h"
#include "common/text.h"

namespace {

BoxColliderComponent createPlayerCollider() {
    BoxColliderComponent collider;
    collider.offset = glm::vec3(0.0f, 0.9f, 0.0f);
    collider.size = glm::vec3(0.7f, 1.8f, 0.7f);
    return collider;
}

void applyPlayerMode(entt::registry& registry, entt::entity entity, PlayerMode mode) {
    registry.get<PlayerComponent>(entity).mode = mode;
    auto& physics = registry.get_or_emplace<PhysicsComponent>(entity);
    physics.velocity = glm::vec3(0.0f);
    physics.acceleration = glm::vec3(0.0f);
    physics.isGrounded = false;
    physics.useGravity = player_rules::movement[mode] == PlayerMovement::Walking;
    if (!player_rules::collides[mode]) {
        registry.remove<BoxColliderComponent>(entity);
    } else if (!registry.all_of<BoxColliderComponent>(entity)) {
        registry.emplace<BoxColliderComponent>(entity, createPlayerCollider());
    }
    auto& input = registry.get<ControllerInputComponent>(entity);
    input.jump = false;
    input.breakBlock = false;
    input.placeBlock = false;
}

}  // namespace

ActorId ActorManager::allocateId() {
    while (nextId_ != 0) {
        const ActorId id = nextId_++;
        if (getEntity(id) == entt::null) return id;
    }
    throw std::overflow_error("Actor ID space exhausted");
}

entt::entity ActorManager::createActor(ActorId id, glm::vec3 position) {
    if (id == 0 || idToEntity_.contains(id)) {
        return entt::null;
    }
    const auto entity = registry_.create();
    registry_.emplace<ActorComponent>(entity, id);
    registry_.emplace<TransformComponent>(entity, position);
    idToEntity_.emplace(id, entity);
    return entity;
}

entt::entity ActorManager::createPlayer(ActorId id, std::string_view name, std::optional<uint32_t> sessionId, glm::vec3 position, PlayerMode mode) {
    if (!isValidName(name)) return entt::null;
    const auto entity = createActor(id, position);
    if (entity == entt::null) {
        return entity;
    }
    setName(entity, name);
    registry_.emplace<PlayerComponent>(entity);
    registry_.emplace<ControllerInputComponent>(entity).playerMode = mode;
    registry_.emplace<MeshComponent>(entity, srgbColor(0.18f, 0.42f, 0.85f, 1.0f));
    if (sessionId) {
        registry_.emplace<SessionComponent>(entity, *sessionId);
    }
    applyPlayerMode(registry_, entity, mode);
    return entity;
}

entt::entity ActorManager::createRobot(ActorId id, std::string_view name, glm::vec3 position) {
    if (!isValidName(name)) return entt::null;
    const auto entity = createActor(id, position);
    if (entity == entt::null) {
        return entity;
    }
    setName(entity, name);
    registry_.emplace<PhysicsComponent>(entity);
    registry_.emplace<BoxColliderComponent>(entity, createPlayerCollider());
    registry_.emplace<RobotComponent>(entity);
    registry_.emplace<RandomMovementComponent>(entity);
    registry_.emplace<ControllerInputComponent>(entity);
    registry_.emplace<MeshComponent>(entity, srgbColor(0.85f, 0.32f, 0.20f, 1.0f));
    return entity;
}

bool ActorManager::destroyActor(ActorId id) {
    const auto entity = getEntity(id);
    if (entity == entt::null) {
        return false;
    }
    destroyEntity(entity);
    return true;
}

void ActorManager::destroyEntity(entt::entity entity) {
    if (registry_.valid(entity)) {
        if (const auto* actor = registry_.try_get<ActorComponent>(entity)) {
            idToEntity_.erase(actor->id);
        }
        registry_.destroy(entity);
    }
}

entt::entity ActorManager::getEntity(ActorId id) const {
    const auto it = idToEntity_.find(id);
    return it != idToEntity_.end() ? it->second : entt::null;
}

std::vector<ActorId> ActorManager::findActorsByName(std::string_view name) const {
    std::vector<ActorId> ids;
    if (name.empty()) {
        return ids;
    }
    const auto view = registry_.view<ActorComponent, NameComponent>();
    for (const auto entity : view) {
        if (view.get<NameComponent>(entity).name == name) {
            ids.push_back(view.get<ActorComponent>(entity).id);
        }
    }
    return ids;
}

bool ActorManager::setName(entt::entity entity, std::string_view name) {
    if (!registry_.valid(entity) || !isValidName(name)) return false;
    if (name.empty()) {
        registry_.remove<NameComponent>(entity);
    } else if (const auto* current = registry_.try_get<NameComponent>(entity); !current || current->name != name) {
        registry_.emplace_or_replace<NameComponent>(entity, std::string(name));
    }
    return true;
}

void ActorManager::setPlayerMode(entt::entity entity, PlayerMode mode) {
    auto* player = registry_.try_get<PlayerComponent>(entity);
    if (!player || player->mode == mode) {
        return;
    }
    applyPlayerMode(registry_, entity, mode);
}
