#include <bgfx/bgfx.h>
#include <gtest/gtest.h>

#include "client_chunk_manager.h"
#include "test_support.h"
#include "voxel_world.h"

namespace {

using namespace test_support;

class ChunkFadeTest : public testing::Test {
protected:
    void SetUp() override {
        ensureLogger();
        bgfx::Init init;
        init.type = bgfx::RendererType::Noop;
        init.resolution.width = 1;
        init.resolution.height = 1;
        initialized_ = bgfx::init(init);
        ASSERT_TRUE(initialized_);
    }

    void TearDown() override {
        if (initialized_) bgfx::shutdown();
    }

    void completeNextMesh(ClientChunkManager& manager, const VoxelWorld& world) {
        std::optional<ClientChunkManager::MeshTask> task;
        ASSERT_NO_FATAL_FAILURE(pumpUntil([&] { task = manager.takeNextMeshTask(); }, [&] { return task.has_value(); }));
        ChunkMesh mesh;
        buildChunkMesh(world, task->chunkPos, mesh);
        ASSERT_EQ(manager.completeMeshTask(*task, mesh), ClientChunkManager::MeshTaskResult::Accepted);
    }

private:
    bool initialized_ = false;
};

TEST_F(ChunkFadeTest, StartsOnlyAfterFirstNonemptyMeshUpload) {
    using Clock = std::chrono::steady_clock;
    VoxelWorld world;
    ClientChunkManager manager(world);
    ASSERT_TRUE(manager.upsert({0, 0, 0}, 1, ChunkData{}));
    EXPECT_EQ(manager.renderData().chunks[0].fadeStartTime, Clock::time_point{});
    ASSERT_NO_FATAL_FAILURE(completeNextMesh(manager, world));
    EXPECT_FALSE(manager.renderData().chunks[0].binding.isValid());
    EXPECT_EQ(manager.renderData().chunks[0].fadeStartTime, Clock::time_point{});

    ASSERT_TRUE(manager.upsert({0, 0, 0}, 2, ChunkData{BlockType::Stone}));
    EXPECT_EQ(manager.renderData().chunks[0].fadeStartTime, Clock::time_point{});
    const auto beforeUpload = Clock::now();
    ASSERT_NO_FATAL_FAILURE(completeNextMesh(manager, world));
    const auto& chunk = manager.renderData().chunks[0];
    EXPECT_TRUE(chunk.binding.isValid());
    EXPECT_GE(chunk.fadeStartTime, beforeUpload);
    EXPECT_LE(chunk.fadeStartTime, Clock::now());
}

TEST_F(ChunkFadeTest, RebuildsPreserveFadeEvenWhenMeshBecomesEmpty) {
    VoxelWorld world;
    ClientChunkManager manager(world);
    ASSERT_TRUE(manager.upsert({0, 0, 0}, 1, ChunkData{BlockType::Stone}));
    ASSERT_NO_FATAL_FAILURE(completeNextMesh(manager, world));
    const auto initialView = manager.renderData();
    const auto fadeStartTime = initialView.chunks[0].fadeStartTime;

    ASSERT_TRUE(manager.upsert({0, 0, 0}, 2, ChunkData{BlockType::Sand}));
    EXPECT_EQ(manager.renderData().chunks[0].fadeStartTime, fadeStartTime);
    ASSERT_NO_FATAL_FAILURE(completeNextMesh(manager, world));
    const auto rebuiltView = manager.renderData();
    EXPECT_EQ(rebuiltView.chunks[0].fadeStartTime, fadeStartTime);
    EXPECT_EQ(rebuiltView.layoutRevision, initialView.layoutRevision);
    EXPECT_EQ(rebuiltView.topologyRevision, initialView.topologyRevision);
    EXPECT_EQ(rebuiltView.drawableRevision, initialView.drawableRevision);

    ASSERT_TRUE(manager.upsert({0, 0, 0}, 3, ChunkData{}));
    ASSERT_NO_FATAL_FAILURE(completeNextMesh(manager, world));
    EXPECT_FALSE(manager.renderData().chunks[0].binding.isValid());
    EXPECT_EQ(manager.renderData().chunks[0].fadeStartTime, fadeStartTime);
    ASSERT_TRUE(manager.upsert({0, 0, 0}, 4, ChunkData{BlockType::Stone}));
    ASSERT_NO_FATAL_FAILURE(completeNextMesh(manager, world));
    EXPECT_TRUE(manager.renderData().chunks[0].binding.isValid());
    EXPECT_EQ(manager.renderData().chunks[0].fadeStartTime, fadeStartTime);
}

TEST_F(ChunkFadeTest, NeighborArrivalPreservesFadeDuringBoundaryRebuild) {
    VoxelWorld world;
    ClientChunkManager manager(world);
    ASSERT_TRUE(manager.upsert({0, 0, 0}, 1, ChunkData{BlockType::Stone}));
    ASSERT_NO_FATAL_FAILURE(completeNextMesh(manager, world));
    const auto initialView = manager.renderData();
    const auto fadeStartTime = initialView.chunks[0].fadeStartTime;
    const auto vertexCount = initialView.chunks[0].binding.vertexCount;

    ASSERT_TRUE(manager.upsert({1, 0, 0}, 1, ChunkData{BlockType::Stone}));
    EXPECT_EQ(manager.renderData().chunks[0].fadeStartTime, fadeStartTime);
    ASSERT_NO_FATAL_FAILURE(completeNextMesh(manager, world));
    ASSERT_NO_FATAL_FAILURE(completeNextMesh(manager, world));
    EXPECT_LT(manager.renderData().chunks[0].binding.vertexCount, vertexCount);
    EXPECT_EQ(manager.renderData().chunks[0].fadeStartTime, fadeStartTime);
}

TEST_F(ChunkFadeTest, ReloadRestartsFadeAndUnloadPreservesMovedChunk) {
    using Clock = std::chrono::steady_clock;
    VoxelWorld world;
    ClientChunkManager manager(world);
    ASSERT_TRUE(manager.upsert({0, 0, 0}, 1, ChunkData{BlockType::Stone}));
    ASSERT_TRUE(manager.upsert({2, 0, 0}, 1, ChunkData{BlockType::Stone}));
    ASSERT_NO_FATAL_FAILURE(completeNextMesh(manager, world));
    ASSERT_NO_FATAL_FAILURE(completeNextMesh(manager, world));
    const auto originalFade = manager.renderData().chunks[0].fadeStartTime;
    const auto movedFade = manager.renderData().chunks[1].fadeStartTime;
    ASSERT_TRUE(manager.unload({0, 0, 0}, 1));
    ASSERT_EQ(manager.renderData().chunks.size(), 1u);
    EXPECT_EQ(manager.renderData().chunks[0].chunkPos, glm::ivec3(2, 0, 0));
    EXPECT_EQ(manager.renderData().chunks[0].fadeStartTime, movedFade);

    ASSERT_TRUE(manager.upsert({0, 0, 0}, 2, ChunkData{BlockType::Stone}));
    EXPECT_EQ(manager.renderData().chunks[1].fadeStartTime, Clock::time_point{});
    ASSERT_NO_FATAL_FAILURE(completeNextMesh(manager, world));
    EXPECT_GT(manager.renderData().chunks[1].fadeStartTime, originalFade);
    EXPECT_EQ(manager.renderData().chunks[0].fadeStartTime, movedFade);
}

TEST(ClientChunkManagerTest, HeadlessKeepsTerrainRevisionsWithoutMeshes) {
    VoxelWorld world;
    ClientChunkManager manager(world, false);
    manager.setCoreChunks({{0, 0, 0}, {1, 0, 0}});
    EXPECT_FALSE(manager.areCoreChunksReady());
    EXPECT_TRUE(manager.upsert({0, 0, 0}, 2, ChunkData{BlockType::Stone}));
    EXPECT_FALSE(manager.areCoreChunksReady());
    EXPECT_TRUE(manager.upsert({1, 0, 0}, 1, ChunkData{}));
    EXPECT_TRUE(manager.areCoreChunksReady());
    EXPECT_FALSE(manager.upsert({0, 0, 0}, 1, ChunkData{}));
    EXPECT_EQ(world.getBlock({0, 0, 0}).type, BlockType::Stone);
    EXPECT_FALSE(manager.unload({0, 0, 0}, 1));
    EXPECT_NE(world.findChunk({0, 0, 0}), nullptr);
    EXPECT_TRUE(manager.unload({0, 0, 0}, 2));
    EXPECT_EQ(world.findChunk({0, 0, 0}), nullptr);
    EXPECT_TRUE(manager.upsert({0, 0, 0}, 3, ChunkData{BlockType::Sand}));
    EXPECT_EQ(world.getBlock({0, 0, 0}).type, BlockType::Sand);
    EXPECT_FALSE(manager.takeNextMeshTask());
    EXPECT_EQ(manager.dirtyMeshCount(), 0u);
    EXPECT_EQ(manager.meshCount(), 0u);
    EXPECT_EQ(manager.meshBytesReserved(), 0u);
    EXPECT_TRUE(manager.renderData().chunks.empty());
    EXPECT_EQ(manager.quadIndexBuffer(), UINT16_MAX);
}

TEST(ClientChunkManagerTest, RenderedCoreChunksStillWaitForMeshes) {
    ensureLogger();
    bgfx::Init init;
    init.type = bgfx::RendererType::Noop;
    init.resolution.width = 1;
    init.resolution.height = 1;
    ASSERT_TRUE(bgfx::init(init));
    struct ShutdownRenderer {
        ~ShutdownRenderer() { bgfx::shutdown(); }
    } shutdownRenderer;
    VoxelWorld world;
    ClientChunkManager manager(world);
    manager.setCoreChunks({{0, 0, 0}});
    ASSERT_TRUE(manager.upsert({0, 0, 0}, 1, ChunkData{BlockType::Stone}));
    EXPECT_FALSE(manager.areCoreChunksReady());
    std::optional<ClientChunkManager::MeshTask> task;
    ASSERT_NO_FATAL_FAILURE(pumpUntil([&] { task = manager.takeNextMeshTask(); }, [&] { return task.has_value(); }));
    ChunkMesh mesh;
    buildChunkMesh(world, task->chunkPos, mesh);
    ASSERT_FALSE(mesh.vertices.empty());
    EXPECT_EQ(manager.completeMeshTask(*task, mesh), ClientChunkManager::MeshTaskResult::Accepted);
    EXPECT_TRUE(manager.areCoreChunksReady());
}

}  // namespace
