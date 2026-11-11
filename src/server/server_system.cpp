#include "server/server_system.h"

#include <cmath>
#include <glm/glm.hpp>
#include <numbers>
#include <random>

#include "actor/actor_manager.h"
#include "actor/actor_simulation.h"
#include "actor/entity.h"
#include "common/profiler.h"

void PhysicsSystem::update(ChunkMap& chunkMap, ActorManager& actorManager, float deltaTime) {
    MW_PROFILE_SCOPE("Server.Physics");

    updateMovement(chunkMap, actorManager, deltaTime);
}

void PhysicsSystem::updateMovement(ChunkMap& chunkMap, ActorManager& actorManager, float deltaTime) {
    auto& registry = actorManager.registry();

    // Update robot AI inputs
    auto robotView = registry.view<RobotComponent, RandomMovementComponent, TransformComponent, ControllerInputComponent>();
    for (auto entity : robotView) {
        auto& random = robotView.get<RandomMovementComponent>(entity);
        auto& input = robotView.get<ControllerInputComponent>(entity);
        auto& transform = robotView.get<TransformComponent>(entity);

        random.changeDirectionTimer -= deltaTime;
        if (random.changeDirectionTimer <= 0.0f) {
            random.changeDirectionTimer = random.changeDirectionInterval;
            std::uniform_real_distribution<float> angleDistribution(0.0f, 2.0f * std::numbers::pi_v<float>);
            const float angle = angleDistribution(randomEngine_);
            random.targetDirection = glm::vec3(std::cos(angle), 0.0f, std::sin(angle));
            const bool willJump = std::bernoulli_distribution(1.0 / 3.0)(randomEngine_);
            random.jumpInterval = willJump ? std::uniform_real_distribution<float>(1.0f, 3.0f)(randomEngine_) : 0.0f;
            random.jumpTimer = random.jumpInterval;
        }

        random.jumpTimer -= deltaTime;
        input.move = glm::vec3(1.0f, 0.0f, 0.0f);
        input.jump = random.jumpTimer > 0.0f;
        input.sprint = false;
        if (glm::dot(random.targetDirection, random.targetDirection) > 0.0f) {
            transform.rotation.y = glm::degrees(std::atan2(random.targetDirection.z, random.targetDirection.x));
        }
    }

    // Apply input and step physics for non-player actors
    auto actorView = registry.view<TransformComponent, PhysicsComponent, ControllerInputComponent>(entt::exclude<SessionComponent>);
    for (auto entity : actorView) {
        auto& input = actorView.get<ControllerInputComponent>(entity);
        if (input.jump) {
            actor_simulation::refreshGrounded(chunkMap, registry, entity);
        }
        actor_simulation::applyControllerInput(registry, entity, false);
        actor_simulation::simulatePhysics(chunkMap, registry, entity, deltaTime);
        input.jump = false;
    }
}
