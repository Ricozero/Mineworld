#pragma once

#include <unordered_map>
#include <vector>

#include "actor/actor_manager.h"
#include "net/net_protocol.h"

class ServerActorReplication {
public:
    using VisibleActors = std::unordered_map<ActorId, uint64_t>;

    explicit ServerActorReplication(ActorManager& actorManager);
    ServerActorReplication(const ServerActorReplication&) = delete;
    ServerActorReplication& operator=(const ServerActorReplication&) = delete;

    void collectStates();
    void buildUpdates(glm::vec3 center, float radius, const VisibleActors& visibleActors, std::vector<const NetActorState*>& upserts, std::vector<ActorId>& removes) const;

private:
    ActorManager& actorManager_;
    std::unordered_map<ActorId, NetActorState> states_;
};
