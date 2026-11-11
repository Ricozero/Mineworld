#pragma once

#include <vector>

#include "actor/actor_manager.h"
#include "net/net_protocol.h"

class ServerActorReplication {
public:
    explicit ServerActorReplication(ActorManager& actorManager);

    ServerActorReplication(const ServerActorReplication&) = delete;
    ServerActorReplication& operator=(const ServerActorReplication&) = delete;

    ActorId allocateId();

    void collectSnapshot();
    void selectSnapshot(glm::vec3 center, float radius, std::vector<const NetActorState*>& selected) const;

private:
    ActorManager& actorManager_;
    ActorId nextId_ = 1;
    std::vector<NetActorState> snapshotStates_;
};
