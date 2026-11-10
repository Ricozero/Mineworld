#pragma once

#include <cstdint>

#include "actor/system.h"

class RenderContext;

class InputSystem : public System {
public:
    InputSystem(RenderContext* renderContext, uint32_t localSessionId);
    void update(VoxelWorld& voxelWorld, ActorWorld& actorWorld, float deltaTime) override;

private:
    RenderContext* renderContext_ = nullptr;
    uint32_t localSessionId_ = 0;
};
