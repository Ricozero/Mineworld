#include <gtest/gtest.h>

#include <limits>

#include "server/server_actor_replication.h"

namespace {

TEST(ServerActorReplicationTest, VersionsCoverEveryReplicatedFieldAndIndependentConnections) {
    ActorManager actors;
    const auto entity = actors.createPlayer(actors.allocateId(), "player", 1, {}, PlayerMode::Survival);
    const auto robot = actors.createRobot(actors.allocateId(), "robot", {});
    ServerActorReplication replication(actors);
    ServerActorReplication::VisibleActors first, second;
    std::vector<const NetActorState*> upserts;
    std::vector<ActorId> removes;
    replication.collectStates();
    EXPECT_EQ(actors.registry().get<ActorComponent>(entity).version, 1u);
    const auto commit = [&](auto& visible) {
        replication.buildUpdates({}, 64.0f, visible, upserts, removes);
        for (const auto* state : upserts) visible[state->id] = state->version;
        for (const auto id : removes) visible.erase(id);
    };
    commit(first);
    EXPECT_EQ(upserts.size(), 2u);
    commit(second);
    EXPECT_EQ(upserts.size(), 2u);
    replication.collectStates();
    commit(first);
    EXPECT_TRUE(upserts.empty());
    auto& registry = actors.registry();
    const auto checkChanged = [&](auto mutate) {
        const auto previous = registry.get<ActorComponent>(entity).version;
        mutate();
        replication.collectStates();
        EXPECT_EQ(registry.get<ActorComponent>(entity).version, previous + 1);
        commit(first);
        ASSERT_EQ(upserts.size(), 1u);
        EXPECT_EQ(upserts[0]->id, registry.get<ActorComponent>(entity).id);
        commit(second);
        ASSERT_EQ(upserts.size(), 1u);
        replication.collectStates();
        commit(first);
        EXPECT_TRUE(upserts.empty());
    };
    checkChanged([&] { registry.get<TransformComponent>(entity).position.x += 1; });
    checkChanged([&] { registry.get<PhysicsComponent>(entity).velocity.y += 1; });
    checkChanged([&] { registry.get<TransformComponent>(entity).rotation.y += 1; });
    checkChanged([&] { registry.get<TransformComponent>(entity).rotation.x += 1; });
    checkChanged([&] { actors.setName(entity, "renamed"); });
    checkChanged([&] { actors.setPlayerMode(entity, PlayerMode::Creative); });
    checkChanged([&] { registry.remove<PlayerComponent>(entity); });
    const auto unchanged = registry.get<ActorComponent>(entity).version;
    registry.get<PhysicsComponent>(entity).drag = 0.125f;
    replication.collectStates();
    EXPECT_EQ(registry.get<ActorComponent>(entity).version, unchanged);
    const auto robotId = registry.get<ActorComponent>(robot).id;
    actors.destroyEntity(robot);
    const auto replacement = actors.createActor(actors.allocateId(), {});
    replication.collectStates();
    commit(first);
    ASSERT_EQ(upserts.size(), 1u);
    EXPECT_EQ(upserts[0]->id, registry.get<ActorComponent>(replacement).id);
    ASSERT_EQ(removes.size(), 1u);
    EXPECT_EQ(removes[0], robotId);
}

TEST(ServerActorReplicationTest, ObserverMovementRadiusAndReentryDoNotDependOnStateChanges) {
    ActorManager actors;
    const auto entity = actors.createActor(actors.allocateId(), {40.0f, 0, 0});
    ServerActorReplication replication(actors);
    replication.collectStates();
    ServerActorReplication::VisibleActors visible;
    std::vector<const NetActorState*> upserts;
    std::vector<ActorId> removes;
    replication.buildUpdates({}, 40.0f, visible, upserts, removes);
    ASSERT_EQ(upserts.size(), 1u);
    const auto id = upserts[0]->id, version = upserts[0]->version;
    visible[id] = version;
    replication.buildUpdates({-0.25f, 0, 0}, 40.0f, visible, upserts, removes);
    EXPECT_TRUE(upserts.empty());
    EXPECT_EQ(removes, std::vector<ActorId>{id});
    visible.clear();
    replication.buildUpdates({}, 40.0f, visible, upserts, removes);
    ASSERT_EQ(upserts.size(), 1u);
    EXPECT_EQ(upserts[0]->version, version);
    visible[id] = version;
    replication.buildUpdates({}, std::numeric_limits<float>::quiet_NaN(), visible, upserts, removes);
    EXPECT_EQ(removes, std::vector<ActorId>{id});
    EXPECT_EQ(actors.registry().get<ActorComponent>(entity).version, version);
}

}  // namespace
