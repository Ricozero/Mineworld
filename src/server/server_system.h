#pragma once

#include <random>

#include "actor/system.h"

class PhysicsSystem : public System {
public:
    explicit PhysicsSystem(std::mt19937& randomEngine) : randomEngine_(randomEngine) {}

    void update(VoxelWorld& voxelWorld, ActorWorld& actorWorld, float deltaTime) override;

private:
    void updateMovement(VoxelWorld& voxelWorld, ActorWorld& actorWorld, float deltaTime);

    std::mt19937& randomEngine_;
};
