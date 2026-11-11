#pragma once

#include <random>

#include "actor/system.h"

class PhysicsSystem : public System {
public:
    explicit PhysicsSystem(std::mt19937& randomEngine) : randomEngine_(randomEngine) {}

    void update(ChunkMap& chunkMap, ActorManager& actorManager, float deltaTime) override;

private:
    void updateMovement(ChunkMap& chunkMap, ActorManager& actorManager, float deltaTime);

    std::mt19937& randomEngine_;
};
