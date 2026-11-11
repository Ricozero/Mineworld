#include "client/client_chunk_manager.h"

#include <cassert>
#include <iterator>
#include <utility>

#include "chunk/chunk_map.h"
#include "common/log.h"

namespace {

constexpr auto kMeshRebuildDelay = std::chrono::milliseconds(50);

}  // namespace

ClientChunkManager::ClientChunkManager(ChunkMap& chunkMap, bool meshingEnabled) : chunkMap_(chunkMap), meshingEnabled_(meshingEnabled) {
    if (meshingEnabled_ && !meshPool_.initialize()) {
        logging::error("Chunk mesh pool failed to initialize");
    }
}

void ClientChunkManager::setCoreChunks(std::vector<glm::ivec3> coreChunks) {
    coreChunks_.clear();
    coreChunks_.insert(coreChunks.begin(), coreChunks.end());
}

void ClientChunkManager::clearCoreChunks() {
    coreChunks_.clear();
}

bool ClientChunkManager::areCoreChunksReady() const {
    for (const glm::ivec3& chunkPos : coreChunks_) {
        if (!meshingEnabled_) {
            if (chunkMap_.findChunk(chunkPos) == nullptr) {
                return false;
            }
            continue;
        }
        auto it = entries_.find(chunkPos);
        if (it == entries_.end() || it->second.meshState != MeshState::Ready) {
            return false;
        }
    }
    return true;
}

bool ClientChunkManager::upsert(glm::ivec3 chunkPos, ChunkData&& data) {
    if (!chunkMap_.loadChunk(chunkPos, std::move(data))) {
        return false;
    }
    if (!meshingEnabled_) {
        return true;
    }

    const auto [entryIt, inserted] = entries_.try_emplace(chunkPos);
    if (inserted) {
        assert(renderChunks_.size() < std::numeric_limits<uint32_t>::max());
        entryIt->second.renderIndex = static_cast<uint32_t>(renderChunks_.size());
        renderChunks_.push_back(DrawableChunk{chunkPos});
        ++layoutRevision_;
    }
    scheduleMeshRebuild(chunkPos, MeshPriority::ChunkUpdate);
    for (const glm::ivec3& offset : kChunkFaceOffsets) {
        scheduleMeshRebuild(chunkPos + offset, MeshPriority::ChunkUpdate);
    }
    return true;
}

bool ClientChunkManager::unload(glm::ivec3 chunkPos) {
    auto entryIt = entries_.find(chunkPos);
    if (entryIt != entries_.end()) {
        if (entryIt->second.meshState == MeshState::Dirty) {
            removeFromMeshQueue(entryIt->second);
        }
        if (entryIt->second.hasMesh) {
            --meshCount_;
        }
        meshPool_.release(entryIt->second.slot);
        const uint32_t renderIndex = entryIt->second.renderIndex;
        if (renderIndex != renderChunks_.size() - 1) {
            renderChunks_[renderIndex] = renderChunks_.back();
            entries_.find(renderChunks_[renderIndex].chunkPos)->second.renderIndex = renderIndex;
        }
        renderChunks_.pop_back();
        ++layoutRevision_;
        entries_.erase(entryIt);
    }

    chunkMap_.unloadChunk(chunkPos);
    coreChunks_.erase(chunkPos);

    for (const glm::ivec3& offset : kChunkFaceOffsets) {
        scheduleMeshRebuild(chunkPos + offset, MeshPriority::ChunkUpdate);
    }
    return true;
}

bool ClientChunkManager::updateBlock(glm::ivec3 blockPos, BlockData block) {
    if (!chunkMap_.setBlock(blockPos, block)) return false;
    if (!meshingEnabled_) return true;
    const glm::ivec3 chunkPos = ChunkLayout::blockToChunk(blockPos);
    const glm::ivec3 localPos = ChunkLayout::worldToLocal(blockPos);
    scheduleMeshRebuild(chunkPos, MeshPriority::BlockUpdate);
    for (int axis = 0; axis < 3; ++axis) {
        glm::ivec3 offset{0};
        if (localPos[axis] == 0) offset[axis] = -1;
        else if (localPos[axis] == ChunkLayout::kSize - 1) offset[axis] = 1;
        else continue;
        scheduleMeshRebuild(chunkPos + offset, MeshPriority::BlockUpdate);
    }
    return true;
}

std::optional<ClientChunkManager::MeshTask> ClientChunkManager::takeNextMeshTask() {
    for (MeshQueue& queue : meshQueues_) {
        if (queue.empty()) continue;

        const glm::ivec3 chunkPos = queue.front();
        Entry& entry = entries_.find(chunkPos)->second;
        if (entry.priority == MeshPriority::ChunkUpdate && Clock::now() - entry.dirtyTime < kMeshRebuildDelay) {
            return std::nullopt;
        }

        removeFromMeshQueue(entry);
        entry.meshState = MeshState::Building;
        return MeshTask{chunkPos, entry.meshGeneration};
    }
    return std::nullopt;
}

ClientChunkManager::MeshTaskResult ClientChunkManager::completeMeshTask(const MeshTask& task, const ChunkMesh& mesh) {
    auto it = entries_.find(task.chunkPos);
    if (it == entries_.end()) {
        return MeshTaskResult::Discarded;
    }

    Entry& entry = it->second;
    if (entry.meshState != MeshState::Building || task.generation != entry.meshGeneration) {
        return MeshTaskResult::Discarded;
    }
    if (chunkMap_.findChunk(task.chunkPos) == nullptr) {
        markDirty(task.chunkPos, entry, MeshPriority::ChunkUpdate);
        return MeshTaskResult::Discarded;
    }

    ChunkMeshSlot newSlot;
    if (!meshPool_.upload(mesh.vertices, newSlot)) {
        markDirty(task.chunkPos, entry, MeshPriority::ChunkUpdate);
        return MeshTaskResult::Exhausted;
    }

    meshPool_.release(entry.slot);
    entry.slot = newSlot;
    DrawableChunk& renderChunk = renderChunks_[entry.renderIndex];
    const ChunkMeshBinding binding = meshPool_.binding(newSlot);
    if (renderChunk.binding.isValid() != binding.isValid()) {
        ++drawableRevision_;
    }
    renderChunk.binding = binding;
    if (binding.isValid() && renderChunk.fadeStartTime == TimePoint{}) {
        renderChunk.fadeStartTime = Clock::now();
    }
    if (renderChunk.connectivity != mesh.connectivity) {
        renderChunk.connectivity = mesh.connectivity;
        ++topologyRevision_;
    }
    if (!entry.hasMesh) {
        ++meshCount_;
    }
    entry.hasMesh = true;
    entry.meshState = MeshState::Ready;
    return MeshTaskResult::Accepted;
}

void ClientChunkManager::scheduleMeshRebuild(glm::ivec3 chunkPos, MeshPriority priority) {
    auto it = entries_.find(chunkPos);
    if (it == entries_.end() || chunkMap_.findChunk(chunkPos) == nullptr) {
        return;
    }

    Entry& entry = it->second;
    entry.meshGeneration = nextMeshGeneration_++;
    markDirty(chunkPos, entry, priority);
}

void ClientChunkManager::markDirty(glm::ivec3 chunkPos, Entry& entry, MeshPriority priority) {
    assert(!entry.inMeshQueue || entry.meshState == MeshState::Dirty);
    if (!entry.inMeshQueue) {
        entry.priority = priority;
    } else if (priority < entry.priority) {
        removeFromMeshQueue(entry);
        entry.priority = priority;
    }
    entry.dirtyTime = Clock::now();
    entry.meshState = MeshState::Dirty;
    MeshQueue& queue = meshQueues_[static_cast<size_t>(entry.priority)];
    if (entry.inMeshQueue) {
        if (entry.priority == MeshPriority::ChunkUpdate) queue.splice(queue.end(), queue, entry.meshQueueIt);
    } else {
        queue.push_back(chunkPos);
        entry.meshQueueIt = std::prev(queue.end());
        entry.inMeshQueue = true;
    }
}

void ClientChunkManager::removeFromMeshQueue(Entry& entry) {
    assert(entry.inMeshQueue);
    meshQueues_[static_cast<size_t>(entry.priority)].erase(entry.meshQueueIt);
    entry.inMeshQueue = false;
}
