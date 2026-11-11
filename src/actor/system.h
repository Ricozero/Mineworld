#pragma once

class ActorManager;
class ChunkMap;

class System {
public:
    virtual ~System() = default;
    virtual void update(ChunkMap& chunkMap, ActorManager& actorManager, float deltaTime) = 0;
};
