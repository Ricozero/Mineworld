#include <gtest/gtest.h>

#include "actor/actor_manager.h"
#include "actor/actor_simulation.h"
#include "chunk/chunk_map.h"
#include "common/config.h"
#include "gameplay/block_interaction.h"
#include "net/net_protocol.h"

namespace {

constexpr PlayerMode kModes[] = {PlayerMode::Survival, PlayerMode::Creative, PlayerMode::Spectator};

TEST(PlayerModeTest, CreationAndEveryTransitionApplyRulesWithoutChangingRequestedMode) {
    ActorManager actorManager;
    for (const auto initial : kModes) {
        const auto entity = actorManager.createPlayer(static_cast<ActorId>(initial) + 1, "player", 1, {2.5f, 2.0f, 2.5f}, initial);
        auto& registry = actorManager.registry();
        ASSERT_TRUE(registry.valid(entity));
        auto check = [&](PlayerMode mode) {
            ASSERT_TRUE(registry.all_of<PhysicsComponent>(entity));
            EXPECT_EQ(registry.get<PhysicsComponent>(entity).useGravity, mode == PlayerMode::Survival);
            EXPECT_EQ(registry.all_of<BoxColliderComponent>(entity), mode != PlayerMode::Spectator);
            EXPECT_TRUE(registry.all_of<MeshComponent>(entity));
            EXPECT_EQ(player_rules::modelVisible[registry.get<PlayerComponent>(entity).mode], mode != PlayerMode::Spectator);
            EXPECT_EQ(registry.get<PlayerComponent>(entity).mode, mode);
        };
        ASSERT_NO_FATAL_FAILURE(check(initial));
        for (const auto target : kModes) {
            actorManager.setPlayerMode(entity, initial);
            auto& physics = registry.get<PhysicsComponent>(entity);
            physics.velocity = {1, 2, 3};
            physics.acceleration = {4, 5, 6};
            physics.drag = 0.125f;
            physics.isGrounded = true;
            registry.get<ControllerInputComponent>(entity).jump = true;
            actorManager.setPlayerMode(entity, target);
            ASSERT_NO_FATAL_FAILURE(check(target));
            EXPECT_EQ(registry.get<ControllerInputComponent>(entity).playerMode, initial);
            EXPECT_FLOAT_EQ(physics.drag, 0.125f);
            EXPECT_EQ(registry.get<TransformComponent>(entity).position, glm::vec3(2.5f, 2, 2.5f));
            if (initial == target) {
                EXPECT_EQ(physics.velocity, glm::vec3(1, 2, 3));
                EXPECT_TRUE(physics.isGrounded);
                EXPECT_TRUE(registry.get<ControllerInputComponent>(entity).jump);
            } else {
                EXPECT_EQ(physics.velocity, glm::vec3(0));
                EXPECT_EQ(physics.acceleration, glm::vec3(0));
                EXPECT_FALSE(physics.isGrounded);
                EXPECT_FALSE(registry.get<ControllerInputComponent>(entity).jump);
            }
        }
    }
}

TEST(PlayerMovementTest, FlyingUsesVelocityAndCreativeStopsAtWallsWhileSpectatorPasses) {
    ChunkMap chunkMap;
    ASSERT_TRUE(chunkMap.loadChunk({0, 0, 0}, ChunkData{}));
    ASSERT_TRUE(chunkMap.setBlock({5, 2, 2}, BlockData{BlockType::Stone}));
    for (const auto mode : {PlayerMode::Creative, PlayerMode::Spectator}) {
        ActorManager actorManager;
        const auto entity = actorManager.createPlayer(1, "player", 1, {2.5f, 2, 2.5f}, mode);
        auto& registry = actorManager.registry();
        auto& transform = registry.get<TransformComponent>(entity);
        auto& physics = registry.get<PhysicsComponent>(entity);
        auto& input = registry.get<ControllerInputComponent>(entity);
        input.move = {1, 0, 0};
        actor_simulation::applyControllerInput(registry, entity, false);
        EXPECT_EQ(transform.position, glm::vec3(2.5f, 2, 2.5f));
        EXPECT_EQ(physics.velocity, glm::vec3(10, 0, 0));
        actor_simulation::simulatePhysics(chunkMap, registry, entity, 0.5f);
        EXPECT_FLOAT_EQ(transform.position.y, 2.0f);
        if (mode == PlayerMode::Creative) {
            EXPECT_NEAR(transform.position.x, 4.649f, 0.001f);
            EXPECT_FLOAT_EQ(physics.velocity.x, 0.0f);
        } else {
            EXPECT_FLOAT_EQ(transform.position.x, 7.5f);
        }
        input.move = {};
        actor_simulation::applyControllerInput(registry, entity, true);
        const auto stopped = transform.position;
        actor_simulation::simulatePhysics(chunkMap, registry, entity, 0.1f);
        EXPECT_EQ(transform.position, stopped);
    }
}

TEST(PlayerMovementTest, CreativeCollidesWithCeilingsAndFloorsAndCanLeaveContact) {
    ChunkMap chunkMap;
    ASSERT_TRUE(chunkMap.loadChunk({0, 0, 0}, ChunkData{}));
    ASSERT_TRUE(chunkMap.setBlock({2, 5, 2}, BlockData{BlockType::Stone}));
    ASSERT_TRUE(chunkMap.setBlock({2, 1, 2}, BlockData{BlockType::Stone}));
    ActorManager actorManager;
    const auto entity = actorManager.createPlayer(1, "player", 1, {2.5f, 2, 2.5f}, PlayerMode::Creative);
    auto& registry = actorManager.registry();
    auto& input = registry.get<ControllerInputComponent>(entity);
    auto& transform = registry.get<TransformComponent>(entity);
    input.move.y = 1.0f;
    actor_simulation::applyControllerInput(registry, entity, false);
    actor_simulation::simulatePhysics(chunkMap, registry, entity, 0.5f);
    EXPECT_NEAR(transform.position.y, 3.199f, 0.001f);
    input.move.y = -1.0f;
    actor_simulation::applyControllerInput(registry, entity, false);
    actor_simulation::simulatePhysics(chunkMap, registry, entity, 0.2f);
    EXPECT_NEAR(transform.position.y, 2.001f, 0.001f);
    input.move.y = 1.0f;
    actor_simulation::applyControllerInput(registry, entity, false);
    actor_simulation::simulatePhysics(chunkMap, registry, entity, 0.05f);
    EXPECT_NEAR(transform.position.y, 2.501f, 0.001f);
}

TEST(PlayerMovementTest, WalkingIgnoresVerticalAxisAndFlyingNormalizesAllAxes) {
    ActorManager actorManager;
    const auto entity = actorManager.createPlayer(1, "player", 1, {}, PlayerMode::Survival);
    auto& registry = actorManager.registry();
    auto& input = registry.get<ControllerInputComponent>(entity);
    auto& physics = registry.get<PhysicsComponent>(entity);
    physics.isGrounded = true;
    input.move = {1, 1, 0};
    input.jump = true;
    actor_simulation::applyControllerInput(registry, entity, true);
    EXPECT_FLOAT_EQ(physics.velocity.x, 5.0f);
    EXPECT_FLOAT_EQ(physics.velocity.y, AppConfig::instance().jumpSpeed);
    EXPECT_FALSE(input.jump);
    input.jump = true;
    physics.velocity.y = -1.0f;
    actor_simulation::applyControllerInput(registry, entity, true);
    EXPECT_FLOAT_EQ(physics.velocity.y, -1.0f);
    for (const auto mode : {PlayerMode::Creative, PlayerMode::Spectator}) {
        actorManager.setPlayerMode(entity, mode);
        registry.get<TransformComponent>(entity).rotation.x = 30.0f;
        input.move = {1, 1, 1};
        actor_simulation::applyControllerInput(registry, entity, true);
        EXPECT_NEAR(glm::length(physics.velocity), 10.0f, 0.0001f);
        EXPECT_GT(physics.velocity.y, 0.0f);
    }
}

TEST(PlayerMovementTest, UnknownTerrainStopsCreativeButNotSpectator) {
    ChunkMap chunkMap;
    ActorManager actorManager;
    const auto entity = actorManager.createPlayer(1, "player", 1, {}, PlayerMode::Creative);
    auto& registry = actorManager.registry();
    auto& transform = registry.get<TransformComponent>(entity);
    registry.get<ControllerInputComponent>(entity).move = {1, 0, 0};
    actor_simulation::applyControllerInput(registry, entity, false);
    actor_simulation::simulatePhysics(chunkMap, registry, entity, 0.1f);
    EXPECT_EQ(transform.position, glm::vec3(0));
    actorManager.setPlayerMode(entity, PlayerMode::Spectator);
    actor_simulation::applyControllerInput(registry, entity, false);
    actor_simulation::simulatePhysics(chunkMap, registry, entity, 0.1f);
    EXPECT_EQ(transform.position, glm::vec3(1, 0, 0));
}

TEST(PlayerModeTest, CreativeCanEditBlocksAndItsBodyStillPreventsPlacement) {
    ChunkMap chunkMap;
    ASSERT_TRUE(chunkMap.loadChunk({0, 0, 0}, ChunkData{}));
    ASSERT_TRUE(chunkMap.setBlock({5, 2, 2}, BlockData{BlockType::Stone}));
    ActorManager actorManager;
    const auto entity = actorManager.createPlayer(1, "player", 1, {2.5f, 1, 2.5f}, PlayerMode::Creative);
    EXPECT_EQ(blockEditTarget(chunkMap, actorManager.registry(), entity, BlockEditAction::Break), glm::ivec3(5, 2, 2));
    EXPECT_EQ(blockEditTarget(chunkMap, actorManager.registry(), entity, BlockEditAction::Place), glm::ivec3(4, 2, 2));
    actorManager.registry().get<TransformComponent>(entity).position.x = 4.5f;
    EXPECT_FALSE(blockEditTarget(chunkMap, actorManager.registry(), entity, BlockEditAction::Place));
    actorManager.setPlayerMode(entity, PlayerMode::Spectator);
    EXPECT_FALSE(blockEditTarget(chunkMap, actorManager.registry(), entity, BlockEditAction::Break));
}

TEST(PlayerModeProtocolTest, EveryModeRoundTripsInHelloInputAndActorUpsert) {
    EXPECT_EQ(static_cast<uint8_t>(PlayerMode::Survival), 0);
    EXPECT_EQ(static_cast<uint8_t>(PlayerMode::Creative), 1);
    EXPECT_EQ(static_cast<uint8_t>(PlayerMode::Spectator), 2);
    for (const auto mode : kModes) {
        NetServerHello hello;
        hello.actorId = 1;
        hello.playerMode = mode;
        NetServerHello decodedHello;
        ASSERT_TRUE(deserializeServerHello(serializeServerHello(hello), decodedHello));
        EXPECT_EQ(decodedHello.playerMode, mode);
        NetClientInput input;
        input.playerMode = mode;
        NetClientInput decodedInput;
        ASSERT_TRUE(deserializeClientInput(serializeClientInput(input), decodedInput));
        EXPECT_EQ(decodedInput.playerMode, mode);
        flatbuffers::FlatBufferBuilder builder;
        NetActorState actor;
        actor.id = 1;
        actor.actorType = ActorType::Player;
        actor.playerMode = mode;
        const NetActorState* actors[] = {&actor};
        NetActorUpsertBatch decodedSnapshot;
        ASSERT_TRUE(deserializeActorUpsertBatch(serializeActorUpsertBatch(actors, builder), decodedSnapshot));
        ASSERT_EQ(decodedSnapshot.actors.size(), 1u);
        EXPECT_EQ(decodedSnapshot.actors[0].playerMode, mode);
    }
}

}  // namespace
