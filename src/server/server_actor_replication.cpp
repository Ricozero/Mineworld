#include "server/server_actor_replication.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

#include "common/profiler.h"

ServerActorReplication::ServerActorReplication(ActorManager& actorManager) : actorManager_(actorManager) {}

void ServerActorReplication::collectStates() {
    auto& registry = actorManager_.registry();
    const auto view = registry.view<ActorComponent, TransformComponent>();
    size_t changedCount = 0;
    for (auto entity : view) {
        auto& actor = view.get<ActorComponent>(entity);
        const auto& transform = view.get<TransformComponent>(entity);
        const auto* name = registry.try_get<NameComponent>(entity);
        const std::string_view actorName = name ? name->name : std::string_view{};
        const auto* physics = registry.try_get<PhysicsComponent>(entity);
        const glm::vec3 velocity = physics ? physics->velocity : glm::vec3(0.0f);
        const auto* player = registry.try_get<PlayerComponent>(entity);
        const auto* robot = registry.try_get<RobotComponent>(entity);
        ActorType type = ActorType::Actor;
        if (player) type = ActorType::Player;
        else if (robot) type = ActorType::Robot;
        const PlayerMode mode = player ? player->mode : PlayerMode::Survival;
        auto [it, inserted] = states_.try_emplace(actor.id);
        auto& state = it->second;
        if (inserted || state.name != actorName || state.position != transform.position || state.velocity != velocity ||
            state.yaw != transform.rotation.y || state.pitch != transform.rotation.x || state.actorType != type || state.playerMode != mode) {
            if (!inserted) actor.version = std::max(actor.version, state.version);
            if (actor.version == std::numeric_limits<uint64_t>::max()) throw std::overflow_error("Actor version exhausted");
            ++actor.version;
            state = {actor.id, std::string(actorName), transform.position, velocity,
                     transform.rotation.y, transform.rotation.x, type, mode, actor.version};
            ++changedCount;
        }
    }
    std::erase_if(states_, [&](const auto& entry) {
        const auto entity = actorManager_.getEntity(entry.first);
        return entity == entt::null || !registry.all_of<ActorComponent, TransformComponent>(entity);
    });
    MW_PROFILE_GAUGE("Server.ReplicatedActors", static_cast<double>(states_.size()));
    MW_PROFILE_COUNTER("Server.ActorStateChanges", static_cast<int64_t>(changedCount));
}

void ServerActorReplication::buildUpdates(glm::vec3 center, float radius, const VisibleActors& visibleActors, std::vector<const NetActorState*>& upserts, std::vector<ActorId>& removes) const {
    upserts.clear();
    removes.clear();
    const bool validRadius = std::isfinite(radius) && radius >= 0.0f;
    const double radiusSq = static_cast<double>(radius) * radius;
    const glm::dvec3 origin(center);
    const auto isVisible = [&](const NetActorState& state) {
        const glm::dvec3 offset = glm::dvec3(state.position) - origin;
        return validRadius && glm::dot(offset, offset) <= radiusSq;
    };
    for (const auto& [id, state] : states_) {
        if (!isVisible(state)) continue;
        const auto known = visibleActors.find(id);
        if (known == visibleActors.end() || known->second != state.version) upserts.push_back(&state);
    }
    for (const auto& [id, version] : visibleActors) {
        const auto state = states_.find(id);
        if (state == states_.end() || !isVisible(state->second)) removes.push_back(id);
    }
}
