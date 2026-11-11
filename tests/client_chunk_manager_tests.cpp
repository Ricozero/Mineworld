#include <bgfx/bgfx.h>
#include <gtest/gtest.h>

#include "chunk/chunk_map.h"
#include "client/client_chunk_manager.h"
#include "test_support.h"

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

    void completeNextMesh(ClientChunkManager& manager, const ChunkMap& chunkMap) {
        std::optional<ClientChunkManager::MeshTask> task;
        ASSERT_NO_FATAL_FAILURE(pumpUntil([&] { task = manager.takeNextMeshTask(); }, [&] { return task.has_value(); }));
        ChunkMesh mesh;
        buildChunkMesh(chunkMap, task->chunkPos, mesh);
        ASSERT_EQ(manager.completeMeshTask(*task, mesh), ClientChunkManager::MeshTaskResult::Accepted);
    }

private:
    bool initialized_ = false;
};

TEST_F(ChunkFadeTest, StartsOnlyAfterFirstNonemptyMeshUpload) {
    using Clock = std::chrono::steady_clock;
    ChunkMap chunkMap;
    ClientChunkManager manager(chunkMap);
    ASSERT_TRUE(manager.upsert({0, 0, 0}, ChunkData{}));
    EXPECT_EQ(manager.renderData().chunks[0].fadeStartTime, Clock::time_point{});
    ASSERT_NO_FATAL_FAILURE(completeNextMesh(manager, chunkMap));
    EXPECT_FALSE(manager.renderData().chunks[0].binding.isValid());
    EXPECT_EQ(manager.renderData().chunks[0].fadeStartTime, Clock::time_point{});

    ASSERT_TRUE(manager.upsert({0, 0, 0}, ChunkData{BlockType::Stone}));
    EXPECT_EQ(manager.renderData().chunks[0].fadeStartTime, Clock::time_point{});
    const auto beforeUpload = Clock::now();
    ASSERT_NO_FATAL_FAILURE(completeNextMesh(manager, chunkMap));
    const auto& chunk = manager.renderData().chunks[0];
    EXPECT_TRUE(chunk.binding.isValid());
    EXPECT_GE(chunk.fadeStartTime, beforeUpload);
    EXPECT_LE(chunk.fadeStartTime, Clock::now());
}

TEST_F(ChunkFadeTest, RebuildsPreserveFadeEvenWhenMeshBecomesEmpty) {
    ChunkMap chunkMap;
    ClientChunkManager manager(chunkMap);
    ASSERT_TRUE(manager.upsert({0, 0, 0}, ChunkData{BlockType::Stone}));
    ASSERT_NO_FATAL_FAILURE(completeNextMesh(manager, chunkMap));
    const auto initialView = manager.renderData();
    const auto fadeStartTime = initialView.chunks[0].fadeStartTime;

    ASSERT_TRUE(manager.upsert({0, 0, 0}, ChunkData{BlockType::Sand}));
    EXPECT_EQ(manager.renderData().chunks[0].fadeStartTime, fadeStartTime);
    ASSERT_NO_FATAL_FAILURE(completeNextMesh(manager, chunkMap));
    const auto rebuiltView = manager.renderData();
    EXPECT_EQ(rebuiltView.chunks[0].fadeStartTime, fadeStartTime);
    EXPECT_EQ(rebuiltView.layoutRevision, initialView.layoutRevision);
    EXPECT_EQ(rebuiltView.topologyRevision, initialView.topologyRevision);
    EXPECT_EQ(rebuiltView.drawableRevision, initialView.drawableRevision);

    ASSERT_TRUE(manager.upsert({0, 0, 0}, ChunkData{}));
    ASSERT_NO_FATAL_FAILURE(completeNextMesh(manager, chunkMap));
    EXPECT_FALSE(manager.renderData().chunks[0].binding.isValid());
    EXPECT_EQ(manager.renderData().chunks[0].fadeStartTime, fadeStartTime);
    ASSERT_TRUE(manager.upsert({0, 0, 0}, ChunkData{BlockType::Stone}));
    ASSERT_NO_FATAL_FAILURE(completeNextMesh(manager, chunkMap));
    EXPECT_TRUE(manager.renderData().chunks[0].binding.isValid());
    EXPECT_EQ(manager.renderData().chunks[0].fadeStartTime, fadeStartTime);
}

TEST_F(ChunkFadeTest, NeighborArrivalPreservesFadeDuringBoundaryRebuild) {
    ChunkMap chunkMap;
    ClientChunkManager manager(chunkMap);
    ASSERT_TRUE(manager.upsert({0, 0, 0}, ChunkData{BlockType::Stone}));
    ASSERT_NO_FATAL_FAILURE(completeNextMesh(manager, chunkMap));
    const auto initialView = manager.renderData();
    const auto fadeStartTime = initialView.chunks[0].fadeStartTime;
    const auto vertexCount = initialView.chunks[0].binding.vertexCount;

    ASSERT_TRUE(manager.upsert({1, 0, 0}, ChunkData{BlockType::Stone}));
    EXPECT_EQ(manager.renderData().chunks[0].fadeStartTime, fadeStartTime);
    ASSERT_NO_FATAL_FAILURE(completeNextMesh(manager, chunkMap));
    ASSERT_NO_FATAL_FAILURE(completeNextMesh(manager, chunkMap));
    EXPECT_LT(manager.renderData().chunks[0].binding.vertexCount, vertexCount);
    EXPECT_EQ(manager.renderData().chunks[0].fadeStartTime, fadeStartTime);
}

TEST_F(ChunkFadeTest, ReloadRestartsFadeAndUnloadPreservesMovedChunk) {
    using Clock = std::chrono::steady_clock;
    ChunkMap chunkMap;
    ClientChunkManager manager(chunkMap);
    ASSERT_TRUE(manager.upsert({0, 0, 0}, ChunkData{BlockType::Stone}));
    ASSERT_TRUE(manager.upsert({2, 0, 0}, ChunkData{BlockType::Stone}));
    ASSERT_NO_FATAL_FAILURE(completeNextMesh(manager, chunkMap));
    ASSERT_NO_FATAL_FAILURE(completeNextMesh(manager, chunkMap));
    const auto originalFade = manager.renderData().chunks[0].fadeStartTime;
    const auto movedFade = manager.renderData().chunks[1].fadeStartTime;
    ASSERT_TRUE(manager.unload({0, 0, 0}));
    ASSERT_EQ(manager.renderData().chunks.size(), 1u);
    EXPECT_EQ(manager.renderData().chunks[0].chunkPos, glm::ivec3(2, 0, 0));
    EXPECT_EQ(manager.renderData().chunks[0].fadeStartTime, movedFade);

    ASSERT_TRUE(manager.upsert({0, 0, 0}, ChunkData{BlockType::Stone}));
    EXPECT_EQ(manager.renderData().chunks[1].fadeStartTime, Clock::time_point{});
    ASSERT_NO_FATAL_FAILURE(completeNextMesh(manager, chunkMap));
    EXPECT_GT(manager.renderData().chunks[1].fadeStartTime, originalFade);
    EXPECT_EQ(manager.renderData().chunks[0].fadeStartTime, movedFade);
}

TEST(ClientChunkManagerTest, HeadlessAppliesOrderedTerrainWithoutMeshes) {
    ChunkMap chunkMap;
    ClientChunkManager manager(chunkMap, false);
    manager.setCoreChunks({{0, 0, 0}, {1, 0, 0}});
    EXPECT_FALSE(manager.areCoreChunksReady());
    EXPECT_TRUE(manager.upsert({0, 0, 0}, ChunkData{BlockType::Stone}));
    EXPECT_FALSE(manager.areCoreChunksReady());
    EXPECT_TRUE(manager.upsert({1, 0, 0}, ChunkData{}));
    EXPECT_TRUE(manager.areCoreChunksReady());
    EXPECT_TRUE(manager.upsert({0, 0, 0}, ChunkData{}));
    EXPECT_EQ(chunkMap.getBlock({0, 0, 0}).type, BlockType::Air);
    EXPECT_TRUE(manager.updateBlock({0, 0, 0}, BlockData{BlockType::Stone}));
    EXPECT_EQ(chunkMap.getBlock({0, 0, 0}).type, BlockType::Stone);
    EXPECT_TRUE(manager.unload({0, 0, 0}));
    EXPECT_EQ(chunkMap.findChunk({0, 0, 0}), nullptr);
    EXPECT_FALSE(manager.updateBlock({0, 0, 0}, BlockData{BlockType::Stone}));
    EXPECT_EQ(chunkMap.findChunk({0, 0, 0}), nullptr);
    EXPECT_TRUE(manager.upsert({0, 0, 0}, ChunkData{BlockType::Sand}));
    EXPECT_EQ(chunkMap.getBlock({0, 0, 0}).type, BlockType::Sand);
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
    ChunkMap chunkMap;
    ClientChunkManager manager(chunkMap);
    manager.setCoreChunks({{0, 0, 0}});
    ASSERT_TRUE(manager.upsert({0, 0, 0}, ChunkData{BlockType::Stone}));
    EXPECT_FALSE(manager.areCoreChunksReady());
    std::optional<ClientChunkManager::MeshTask> task;
    ASSERT_NO_FATAL_FAILURE(pumpUntil([&] { task = manager.takeNextMeshTask(); }, [&] { return task.has_value(); }));
    ChunkMesh mesh;
    buildChunkMesh(chunkMap, task->chunkPos, mesh);
    ASSERT_FALSE(mesh.vertices.empty());
    EXPECT_EQ(manager.completeMeshTask(*task, mesh), ClientChunkManager::MeshTaskResult::Accepted);
    EXPECT_TRUE(manager.areCoreChunksReady());
}

TEST_F(ChunkFadeTest, BlockUpdatesPromoteDeduplicateAndInvalidateRunningMesh) {
    ChunkMap chunkMap;
    ClientChunkManager manager(chunkMap);
    ASSERT_TRUE(manager.upsert({0, 0, 0}, ChunkData{}));
    ASSERT_TRUE(manager.upsert({3, 0, 0}, ChunkData{}));
    EXPECT_FALSE(manager.takeNextMeshTask());
    ASSERT_TRUE(manager.updateBlock({50, 2, 2}, BlockData{BlockType::Stone}));
    EXPECT_FALSE(manager.updateBlock({50, 2, 2}, BlockData{BlockType::Stone}));
    EXPECT_EQ(manager.dirtyMeshCount(), 2u);
    const auto stale = manager.takeNextMeshTask();
    ASSERT_TRUE(stale);
    EXPECT_EQ(stale->chunkPos, glm::ivec3(3, 0, 0));
    ChunkMesh staleMesh;
    buildChunkMesh(chunkMap, stale->chunkPos, staleMesh);
    ASSERT_TRUE(manager.updateBlock({50, 2, 2}, BlockData{}));
    ASSERT_TRUE(manager.upsert({3, 0, 0}, ChunkData{BlockType::Sand}));
    EXPECT_EQ(manager.completeMeshTask(*stale, staleMesh), ClientChunkManager::MeshTaskResult::Discarded);
    const auto latest = manager.takeNextMeshTask();
    ASSERT_TRUE(latest);
    EXPECT_EQ(latest->chunkPos, glm::ivec3(3, 0, 0));
    EXPECT_NE(latest->generation, stale->generation);
    ChunkMesh latestMesh;
    buildChunkMesh(chunkMap, latest->chunkPos, latestMesh);
    EXPECT_EQ(manager.completeMeshTask(*latest, latestMesh), ClientChunkManager::MeshTaskResult::Accepted);
    EXPECT_EQ(manager.dirtyMeshCount(), 1u);
}

TEST_F(ChunkFadeTest, NewDirtyWorkDoesNotInheritBuildingOrReadyPriority) {
    for (bool finishFirst : {false, true}) {
        SCOPED_TRACE(finishFirst);
        ChunkMap chunkMap;
        ClientChunkManager manager(chunkMap);
        ASSERT_TRUE(manager.upsert({0, 0, 0}, ChunkData{}));
        ASSERT_TRUE(manager.upsert({3, 0, 0}, ChunkData{}));
        ASSERT_TRUE(manager.updateBlock({2, 2, 2}, BlockData{BlockType::Stone}));
        const auto urgent = manager.takeNextMeshTask();
        ASSERT_TRUE(urgent);
        ASSERT_EQ(urgent->chunkPos, glm::ivec3(0, 0, 0));
        ChunkMesh mesh;
        buildChunkMesh(chunkMap, urgent->chunkPos, mesh);
        if (finishFirst) EXPECT_EQ(manager.completeMeshTask(*urgent, mesh), ClientChunkManager::MeshTaskResult::Accepted);
        ASSERT_TRUE(manager.upsert({0, 0, 0}, ChunkData{BlockType::Sand}));
        if (!finishFirst) EXPECT_EQ(manager.completeMeshTask(*urgent, mesh), ClientChunkManager::MeshTaskResult::Discarded);

        std::optional<ClientChunkManager::MeshTask> next;
        ASSERT_NO_FATAL_FAILURE(pumpUntil([&] { next = manager.takeNextMeshTask(); }, [&] { return next.has_value(); }));
        EXPECT_EQ(next->chunkPos, glm::ivec3(3, 0, 0));
        buildChunkMesh(chunkMap, next->chunkPos, mesh);
        EXPECT_EQ(manager.completeMeshTask(*next, mesh), ClientChunkManager::MeshTaskResult::Accepted);
        ASSERT_NO_FATAL_FAILURE(completeNextMesh(manager, chunkMap));
        EXPECT_EQ(manager.dirtyMeshCount(), 0u);
    }
}

TEST_F(ChunkFadeTest, FailedUrgentUploadRetriesBehindOrdinaryWork) {
    ChunkMap chunkMap;
    ClientChunkManager manager(chunkMap);
    ASSERT_TRUE(manager.upsert({0, 0, 0}, ChunkData{}));
    ASSERT_TRUE(manager.upsert({3, 0, 0}, ChunkData{}));
    ASSERT_TRUE(manager.updateBlock({2, 2, 2}, BlockData{BlockType::Stone}));
    const auto urgent = manager.takeNextMeshTask();
    ASSERT_TRUE(urgent);
    ASSERT_EQ(urgent->chunkPos, glm::ivec3(0, 0, 0));
    ChunkMesh rejected;
    rejected.vertices.resize(kMaxChunkMeshVertices + 4);
    EXPECT_EQ(manager.completeMeshTask(*urgent, rejected), ClientChunkManager::MeshTaskResult::Exhausted);
    EXPECT_EQ(manager.dirtyMeshCount(), 2u);
    std::optional<ClientChunkManager::MeshTask> next;
    ASSERT_NO_FATAL_FAILURE(pumpUntil([&] { next = manager.takeNextMeshTask(); }, [&] { return next.has_value(); }));
    EXPECT_EQ(next->chunkPos, glm::ivec3(3, 0, 0));
    ChunkMesh mesh;
    buildChunkMesh(chunkMap, next->chunkPos, mesh);
    EXPECT_EQ(manager.completeMeshTask(*next, mesh), ClientChunkManager::MeshTaskResult::Accepted);
    next.reset();
    ASSERT_NO_FATAL_FAILURE(pumpUntil([&] { next = manager.takeNextMeshTask(); }, [&] { return next.has_value(); }));
    EXPECT_EQ(next->chunkPos, urgent->chunkPos);
    buildChunkMesh(chunkMap, next->chunkPos, mesh);
    EXPECT_EQ(manager.completeMeshTask(*next, mesh), ClientChunkManager::MeshTaskResult::Accepted);
    EXPECT_EQ(manager.dirtyMeshCount(), 0u);
}

TEST_F(ChunkFadeTest, CornerEditUrgentlyRebuildsOnlyFaceNeighborsAndUnloadDiscardsTask) {
    ChunkMap chunkMap;
    ClientChunkManager manager(chunkMap);
    const std::vector<glm::ivec3> positions{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 1, 1}};
    for (auto pos : positions) ASSERT_TRUE(manager.upsert(pos, ChunkData{}));
    ASSERT_TRUE(manager.updateBlock({15, 15, 15}, BlockData{BlockType::Stone}));
    for (size_t i = 0; i < 4; ++i) {
        const auto task = manager.takeNextMeshTask();
        ASSERT_TRUE(task);
        EXPECT_EQ(task->chunkPos, positions[i]);
        ChunkMesh mesh;
        buildChunkMesh(chunkMap, task->chunkPos, mesh);
        if (i == 3) {
            ASSERT_TRUE(manager.unload(task->chunkPos));
            EXPECT_EQ(manager.completeMeshTask(*task, mesh), ClientChunkManager::MeshTaskResult::Discarded);
        } else {
            EXPECT_EQ(manager.completeMeshTask(*task, mesh), ClientChunkManager::MeshTaskResult::Accepted);
        }
    }
    EXPECT_FALSE(manager.updateBlock({15, 15, 16}, BlockData{BlockType::Stone}));
    EXPECT_EQ(chunkMap.findChunk({0, 0, 1}), nullptr);
}

}  // namespace
