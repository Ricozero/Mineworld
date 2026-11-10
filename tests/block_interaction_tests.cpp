#include <gtest/gtest.h>

#include <limits>

#include "actor/actor_world.h"
#include "actor/player_model.h"
#include "chunk/voxel_world.h"
#include "gameplay/block_interaction.h"

namespace {

TEST(PlayerBlockSelectionTest, HitsFirstFaceAtReachAndStopsBeforeFartherBlocks) {
    VoxelWorld world;
    ASSERT_TRUE(world.loadChunk({0, 0, 0}, ChunkData{}));
    ASSERT_TRUE(world.setBlock({5, 2, 2}, BlockData{BlockType::Stone}));
    ASSERT_TRUE(world.setBlock({7, 2, 2}, BlockData{BlockType::Dirt}));
    TransformComponent transform{{5.0f - kBlockReach, 2.5f - kPlayerModel.eyeHeight(), 2.5f}};
    const auto hit = selectPlayerBlock(world, transform);
    ASSERT_TRUE(hit);
    EXPECT_EQ(hit->blockPos, glm::ivec3(5, 2, 2));
    EXPECT_EQ(hit->faceNormal, glm::ivec3(-1, 0, 0));
    EXPECT_FLOAT_EQ(hit->distance, kBlockReach);
    transform.position.x -= 0.01f;
    ASSERT_TRUE(world.loadChunk({-1, 0, 0}, ChunkData{}));
    EXPECT_FALSE(selectPlayerBlock(world, transform));
    transform.position.x += 0.01f;
    ASSERT_TRUE(world.setBlock({5, 2, 2}, BlockData{}));
    EXPECT_FALSE(selectPlayerBlock(world, transform));
}

TEST(PlayerBlockSelectionTest, NegativeCoordinatesAndBoundaryOrigins) {
    VoxelWorld world;
    ASSERT_TRUE(world.loadChunk({-1, 0, 0}, ChunkData{}));
    ASSERT_TRUE(world.loadChunk({0, 0, 0}, ChunkData{}));
    ASSERT_TRUE(world.setBlock({-2, 2, 2}, BlockData{BlockType::Stone}));
    TransformComponent transform{{0.0f, 2.5f - kPlayerModel.eyeHeight(), 2.5f}, {0.0f, 180.0f, 0.0f}};
    const auto hit = selectPlayerBlock(world, transform);
    ASSERT_TRUE(hit);
    EXPECT_EQ(hit->blockPos, glm::ivec3(-2, 2, 2));
    EXPECT_EQ(hit->faceNormal, glm::ivec3(1, 0, 0));
    EXPECT_FLOAT_EQ(hit->distance, 1.0f);
    ASSERT_TRUE(world.setBlock({-1, 2, 2}, BlockData{BlockType::Dirt}));
    const auto immediate = selectPlayerBlock(world, transform);
    ASSERT_TRUE(immediate);
    EXPECT_EQ(immediate->blockPos, glm::ivec3(-1, 2, 2));
    EXPECT_FLOAT_EQ(immediate->distance, 0.0f);
}

TEST(PlayerBlockSelectionTest, UnknownChunksBlockSelectionAndInvalidTransformsAreRejected) {
    VoxelWorld world;
    ASSERT_TRUE(world.loadChunk({0, 0, 0}, ChunkData{}));
    ASSERT_TRUE(world.loadChunk({1, 0, 1}, ChunkData{BlockType::Stone}));
    TransformComponent transform{{15.5f, 2.5f - kPlayerModel.eyeHeight(), 15.25f}, {0.0f, 45.0f, 0.0f}};
    EXPECT_FALSE(selectPlayerBlock(world, transform));
    ASSERT_TRUE(world.loadChunk({1, 0, 0}, ChunkData{}));
    ASSERT_TRUE(selectPlayerBlock(world, transform));
    transform.rotation.y = std::numeric_limits<float>::infinity();
    EXPECT_FALSE(selectPlayerBlock(world, transform));
    transform.rotation.y = 45.0f;
    transform.rotation.x = std::numeric_limits<float>::quiet_NaN();
    EXPECT_FALSE(selectPlayerBlock(world, transform));
    transform.rotation.x = 0.0f;
    transform.position.x = std::numeric_limits<float>::quiet_NaN();
    EXPECT_FALSE(selectPlayerBlock(world, transform));
}

TEST(PlayerBlockSelectionTest, AxisAndDiagonalDirectionsUseDeterministicFaces) {
    VoxelWorld world;
    ASSERT_TRUE(world.loadChunk({0, 0, 0}, ChunkData{}));
    ASSERT_TRUE(world.setBlock({2, 4, 2}, BlockData{BlockType::Stone}));
    TransformComponent transform{{2.5f, 1.5f - kPlayerModel.eyeHeight(), 2.5f}, {90.0f, 0.0f, 0.0f}};
    const auto vertical = selectPlayerBlock(world, transform);
    ASSERT_TRUE(vertical);
    EXPECT_EQ(vertical->blockPos, glm::ivec3(2, 4, 2));
    EXPECT_EQ(vertical->faceNormal, glm::ivec3(0, -1, 0));
    EXPECT_FLOAT_EQ(vertical->distance, 2.5f);
    ASSERT_TRUE(world.setBlock({3, 2, 3}, BlockData{BlockType::Stone}));
    transform.position = {1.5f, 2.5f - kPlayerModel.eyeHeight(), 1.25f};
    transform.rotation = {0.0f, 45.0f, 0.0f};
    const auto diagonal = selectPlayerBlock(world, transform);
    ASSERT_TRUE(diagonal);
    EXPECT_EQ(diagonal->blockPos, glm::ivec3(3, 2, 3));
    EXPECT_EQ(diagonal->faceNormal, glm::ivec3(0, 0, -1));
}

TEST(BlockInteractionTest, PlacementIncludesOwnColliderAndAllowsFaceContact) {
    VoxelWorld world;
    ASSERT_TRUE(world.loadChunk({0, 0, 0}, ChunkData{}));
    ASSERT_TRUE(world.setBlock({5, 2, 2}, BlockData{BlockType::Stone}));
    ActorWorld actors;
    const auto player = actors.createPlayer(1, "player", 1, {2.5f, 1.0f, 2.5f}, PlayerMode::Survival);
    auto& registry = actors.registry();
    const auto place = blockEditTarget(world, registry, player, BlockEditAction::Place);
    ASSERT_TRUE(place);
    EXPECT_EQ(*place, glm::ivec3(4, 2, 2));
    const auto robot = actors.createRobot(2, "robot", {4.5f, 1.0f, 2.5f});
    EXPECT_FALSE(blockEditTarget(world, registry, player, BlockEditAction::Place));
    registry.get<TransformComponent>(robot).position = {3.5f, 1.0f, 2.5f};
    registry.get<BoxColliderComponent>(robot).size.x = 1.0f;
    EXPECT_EQ(blockEditTarget(world, registry, player, BlockEditAction::Place), place);
    registry.get<TransformComponent>(player).position.x = 4.5f;
    EXPECT_FALSE(blockEditTarget(world, registry, player, BlockEditAction::Place));
    EXPECT_TRUE(blockEditTarget(world, registry, player, BlockEditAction::Break));
    actors.setPlayerMode(player, PlayerMode::Spectator);
    EXPECT_FALSE(blockEditTarget(world, registry, player, BlockEditAction::Break));
}

TEST(BlockInteractionTest, PlacementNeverCreatesUnknownChunkOrPlacesInsideStartingSolid) {
    VoxelWorld world;
    ASSERT_TRUE(world.loadChunk({0, 0, 0}, ChunkData{BlockType::Stone}));
    ActorWorld actors;
    const auto player = actors.createPlayer(1, "player", 1, {2.5f, 1.0f, 2.5f}, PlayerMode::Survival);
    EXPECT_FALSE(blockEditTarget(world, actors.registry(), player, BlockEditAction::Place));
    EXPECT_FALSE(world.setBlock({16, 2, 2}, BlockData{BlockType::Stone}));
    EXPECT_EQ(world.findChunk({1, 0, 0}), nullptr);
}

}  // namespace
