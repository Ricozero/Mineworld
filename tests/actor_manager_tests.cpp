#include <gtest/gtest.h>

#include "actor/actor_manager.h"
#include "common/text.h"
#include "server/server_actor_replication.h"
#include "test_support.h"

namespace {

using namespace test_support;

constexpr entt::entity kNullEntity = entt::null;

TEST(ActorManagerTest, IdentityOptionalNamesAndDestruction) {
    ActorManager actorManager;
    ServerActorReplication actorReplication(actorManager);
    EXPECT_EQ(actorManager.createActor(0, {}), kNullEntity);
    const auto firstId = actorReplication.allocateId();
    const auto first = actorManager.createRobot(firstId, "", {});
    const auto second = actorManager.createRobot(actorReplication.allocateId(), "same", {});
    const auto third = actorManager.createRobot(actorReplication.allocateId(), "same", {});
    ASSERT_NE(first, kNullEntity);
    EXPECT_NE(second, third);
    EXPECT_FALSE(actorManager.registry().all_of<NameComponent>(first));
    EXPECT_TRUE(actorManager.registry().all_of<RandomMovementComponent>(first));
    EXPECT_EQ(actorManager.createRobot(firstId, "duplicate ID", {}), kNullEntity);
    actorManager.setName(first, "same");
    EXPECT_EQ(actorManager.findActorsByName("same").size(), 3u);
    actorManager.setName(first, "");
    EXPECT_FALSE(actorManager.registry().all_of<NameComponent>(first));
    actorManager.destroyEntity(first);
    EXPECT_FALSE(actorManager.registry().valid(first));
    EXPECT_EQ(actorManager.getEntity(firstId), kNullEntity);
    EXPECT_FALSE(actorManager.destroyActor(firstId));
    const auto secondId = actorManager.registry().get<ActorComponent>(second).id;
    EXPECT_TRUE(actorManager.destroyActor(secondId));
    EXPECT_EQ(actorManager.getEntity(secondId), kNullEntity);
    EXPECT_GT(actorReplication.allocateId(), secondId);
}

TEST(ActorManagerTest, InvalidNamesPreserveExistingNamesAndDoNotCreateActors) {
    ActorManager actorManager;
    const auto name = repeated("\xe4\xb8\xad", kMaxNameCharacters);
    const auto actorEntity = actorManager.createRobot(1, name, {});
    ASSERT_NE(actorEntity, entt::entity(entt::null));
    EXPECT_EQ(actorManager.registry().get<NameComponent>(actorEntity).name, name);
    EXPECT_FALSE(actorManager.setName(actorEntity, std::string(kMaxNameCharacters + 1, 'a')));
    EXPECT_FALSE(actorManager.setName(actorEntity, "bad\nname"));
    EXPECT_EQ(actorManager.registry().get<NameComponent>(actorEntity).name, name);
    const auto renamed = repeated("\xf0\x9f\x98\x80", kMaxNameCharacters);
    EXPECT_TRUE(actorManager.setName(actorEntity, renamed));
    EXPECT_EQ(actorManager.registry().get<NameComponent>(actorEntity).name, renamed);
    EXPECT_TRUE(actorManager.setName(actorEntity, ""));
    EXPECT_FALSE(actorManager.registry().all_of<NameComponent>(actorEntity));
    EXPECT_EQ(actorManager.createRobot(2, name + "a", {}), entt::entity(entt::null));
    EXPECT_EQ(actorManager.createPlayer(2, name + "a", 7, {}, PlayerMode::Survival), entt::entity(entt::null));
    EXPECT_EQ(actorManager.getEntity(2), entt::entity(entt::null));
}

TEST(ActorManagerTest, MeshColorsAreLinearAtCreation) {
    ActorManager actorManager;
    const auto player = actorManager.createPlayer(1, "", std::nullopt, {}, PlayerMode::Survival);
    const auto robot = actorManager.createRobot(2, "", {});
    ASSERT_NE(player, kNullEntity);
    ASSERT_NE(robot, kNullEntity);
    const auto& playerColor = actorManager.registry().get<MeshComponent>(player).color;
    const auto& robotColor = actorManager.registry().get<MeshComponent>(robot).color;
    EXPECT_NEAR(playerColor.r, 0.02721178f, 0.000001f);
    EXPECT_NEAR(playerColor.g, 0.14731899f, 0.000001f);
    EXPECT_NEAR(playerColor.b, 0.69207106f, 0.000001f);
    EXPECT_EQ(playerColor.a, 1.0f);
    EXPECT_NEAR(robotColor.r, 0.69207106f, 0.000001f);
    EXPECT_NEAR(robotColor.g, 0.08353513f, 0.000001f);
    EXPECT_NEAR(robotColor.b, 0.03310477f, 0.000001f);
    EXPECT_EQ(robotColor.a, 1.0f);
}

}  // namespace
