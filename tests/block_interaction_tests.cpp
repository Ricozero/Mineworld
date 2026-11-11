#include <gtest/gtest.h>

#include <limits>

#include "actor/actor_manager.h"
#include "actor/player_model.h"
#include "chunk/chunk_map.h"
#include "gameplay/block_interaction.h"

namespace {

TEST(PlayerBlockSelectionTest, HitsFirstFaceAtReachAndStopsBeforeFartherBlocks) {
    ChunkMap chunkMap;
    ASSERT_TRUE(chunkMap.loadChunk({0, 0, 0}, ChunkData{}));
    ASSERT_TRUE(chunkMap.setBlock({5, 2, 2}, BlockData{BlockType::Stone}));
    ASSERT_TRUE(chunkMap.setBlock({7, 2, 2}, BlockData{BlockType::Dirt}));
    TransformComponent transform{{5.0f - kBlockReach, 2.5f - kPlayerModel.eyeHeight(), 2.5f}};
    const auto hit = selectPlayerBlock(chunkMap, transform);
    ASSERT_TRUE(hit);
    EXPECT_EQ(hit->blockPos, glm::ivec3(5, 2, 2));
    EXPECT_EQ(hit->faceNormal, glm::ivec3(-1, 0, 0));
    EXPECT_FLOAT_EQ(hit->distance, kBlockReach);
    transform.position.x -= 0.01f;
    ASSERT_TRUE(chunkMap.loadChunk({-1, 0, 0}, ChunkData{}));
    EXPECT_FALSE(selectPlayerBlock(chunkMap, transform));
    transform.position.x += 0.01f;
    ASSERT_TRUE(chunkMap.setBlock({5, 2, 2}, BlockData{}));
    EXPECT_FALSE(selectPlayerBlock(chunkMap, transform));
}

TEST(PlayerBlockSelectionTest, NegativeCoordinatesAndBoundaryOrigins) {
    ChunkMap chunkMap;
    ASSERT_TRUE(chunkMap.loadChunk({-1, 0, 0}, ChunkData{}));
    ASSERT_TRUE(chunkMap.loadChunk({0, 0, 0}, ChunkData{}));
    ASSERT_TRUE(chunkMap.setBlock({-2, 2, 2}, BlockData{BlockType::Stone}));
    TransformComponent transform{{0.0f, 2.5f - kPlayerModel.eyeHeight(), 2.5f}, {0.0f, 180.0f, 0.0f}};
    const auto hit = selectPlayerBlock(chunkMap, transform);
    ASSERT_TRUE(hit);
    EXPECT_EQ(hit->blockPos, glm::ivec3(-2, 2, 2));
    EXPECT_EQ(hit->faceNormal, glm::ivec3(1, 0, 0));
    EXPECT_FLOAT_EQ(hit->distance, 1.0f);
    ASSERT_TRUE(chunkMap.setBlock({-1, 2, 2}, BlockData{BlockType::Dirt}));
    const auto immediate = selectPlayerBlock(chunkMap, transform);
    ASSERT_TRUE(immediate);
    EXPECT_EQ(immediate->blockPos, glm::ivec3(-1, 2, 2));
    EXPECT_FLOAT_EQ(immediate->distance, 0.0f);
}

TEST(PlayerBlockSelectionTest, UnknownChunksBlockSelectionAndInvalidTransformsAreRejected) {
    ChunkMap chunkMap;
    ASSERT_TRUE(chunkMap.loadChunk({0, 0, 0}, ChunkData{}));
    ASSERT_TRUE(chunkMap.loadChunk({1, 0, 1}, ChunkData{BlockType::Stone}));
    TransformComponent transform{{15.5f, 2.5f - kPlayerModel.eyeHeight(), 15.25f}, {0.0f, 45.0f, 0.0f}};
    EXPECT_FALSE(selectPlayerBlock(chunkMap, transform));
    ASSERT_TRUE(chunkMap.loadChunk({1, 0, 0}, ChunkData{}));
    ASSERT_TRUE(selectPlayerBlock(chunkMap, transform));
    transform.rotation.y = std::numeric_limits<float>::infinity();
    EXPECT_FALSE(selectPlayerBlock(chunkMap, transform));
    transform.rotation.y = 45.0f;
    transform.rotation.x = std::numeric_limits<float>::quiet_NaN();
    EXPECT_FALSE(selectPlayerBlock(chunkMap, transform));
    transform.rotation.x = 0.0f;
    transform.position.x = std::numeric_limits<float>::quiet_NaN();
    EXPECT_FALSE(selectPlayerBlock(chunkMap, transform));
}

TEST(PlayerBlockSelectionTest, AxisAndDiagonalDirectionsUseDeterministicFaces) {
    ChunkMap chunkMap;
    ASSERT_TRUE(chunkMap.loadChunk({0, 0, 0}, ChunkData{}));
    ASSERT_TRUE(chunkMap.setBlock({2, 4, 2}, BlockData{BlockType::Stone}));
    TransformComponent transform{{2.5f, 1.5f - kPlayerModel.eyeHeight(), 2.5f}, {90.0f, 0.0f, 0.0f}};
    const auto vertical = selectPlayerBlock(chunkMap, transform);
    ASSERT_TRUE(vertical);
    EXPECT_EQ(vertical->blockPos, glm::ivec3(2, 4, 2));
    EXPECT_EQ(vertical->faceNormal, glm::ivec3(0, -1, 0));
    EXPECT_FLOAT_EQ(vertical->distance, 2.5f);
    ASSERT_TRUE(chunkMap.setBlock({3, 2, 3}, BlockData{BlockType::Stone}));
    transform.position = {1.5f, 2.5f - kPlayerModel.eyeHeight(), 1.25f};
    transform.rotation = {0.0f, 45.0f, 0.0f};
    const auto diagonal = selectPlayerBlock(chunkMap, transform);
    ASSERT_TRUE(diagonal);
    EXPECT_EQ(diagonal->blockPos, glm::ivec3(3, 2, 3));
    EXPECT_EQ(diagonal->faceNormal, glm::ivec3(0, 0, -1));
}

TEST(BlockInteractionTest, PlacementIncludesOwnColliderAndAllowsFaceContact) {
    ChunkMap chunkMap;
    ASSERT_TRUE(chunkMap.loadChunk({0, 0, 0}, ChunkData{}));
    ASSERT_TRUE(chunkMap.setBlock({5, 2, 2}, BlockData{BlockType::Stone}));
    ActorManager actorManager;
    const auto player = actorManager.createPlayer(1, "player", 1, {2.5f, 1.0f, 2.5f}, PlayerMode::Survival);
    auto& registry = actorManager.registry();
    const auto place = blockEditTarget(chunkMap, registry, player, BlockEditAction::Place);
    ASSERT_TRUE(place);
    EXPECT_EQ(*place, glm::ivec3(4, 2, 2));
    const auto robot = actorManager.createRobot(2, "robot", {4.5f, 1.0f, 2.5f});
    EXPECT_FALSE(blockEditTarget(chunkMap, registry, player, BlockEditAction::Place));
    registry.get<TransformComponent>(robot).position = {3.5f, 1.0f, 2.5f};
    registry.get<BoxColliderComponent>(robot).size.x = 1.0f;
    EXPECT_EQ(blockEditTarget(chunkMap, registry, player, BlockEditAction::Place), place);
    registry.get<TransformComponent>(player).position.x = 4.5f;
    EXPECT_FALSE(blockEditTarget(chunkMap, registry, player, BlockEditAction::Place));
    EXPECT_TRUE(blockEditTarget(chunkMap, registry, player, BlockEditAction::Break));
    actorManager.setPlayerMode(player, PlayerMode::Spectator);
    EXPECT_FALSE(blockEditTarget(chunkMap, registry, player, BlockEditAction::Break));
}

TEST(BlockInteractionTest, PlacementNeverCreatesUnknownChunkOrPlacesInsideStartingSolid) {
    ChunkMap chunkMap;
    ASSERT_TRUE(chunkMap.loadChunk({0, 0, 0}, ChunkData{BlockType::Stone}));
    ActorManager actorManager;
    const auto player = actorManager.createPlayer(1, "player", 1, {2.5f, 1.0f, 2.5f}, PlayerMode::Survival);
    EXPECT_FALSE(blockEditTarget(chunkMap, actorManager.registry(), player, BlockEditAction::Place));
    EXPECT_FALSE(chunkMap.setBlock({16, 2, 2}, BlockData{BlockType::Stone}));
    EXPECT_EQ(chunkMap.findChunk({1, 0, 0}), nullptr);
}

}  // namespace
