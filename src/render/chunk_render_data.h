#pragma once

#include <chrono>
#include <cstdint>
#include <span>

#include "render/chunk_mesh_pool.h"

struct DrawableChunk {
    glm::ivec3 chunkPos{0};
    ChunkFaceConnectivity connectivity = kOpenChunkFaceConnectivity;
    ChunkMeshBinding binding;
    std::chrono::steady_clock::time_point fadeStartTime{};
};

struct ChunkRenderView {
    std::span<const DrawableChunk> chunks;
    uint64_t layoutRevision = 0;
    uint64_t topologyRevision = 0;
    uint64_t drawableRevision = 0;
};
