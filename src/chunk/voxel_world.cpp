#include "chunk/voxel_world.h"

#include <utility>

const Chunk* VoxelWorld::findChunk(glm::ivec3 chunkPos) const {
    auto it = chunks_.find(chunkPos);
    return it == chunks_.end() ? nullptr : it->second.get();
}

bool VoxelWorld::loadChunk(glm::ivec3 chunkPos, ChunkData&& data) {
    if (!ChunkLayout::isChunkInWorld(chunkPos)) return false;
    auto it = chunks_.find(chunkPos);
    if (it != chunks_.end()) {
        it->second->applyData(std::move(data));
        return true;
    }

    auto chunk = std::make_unique<Chunk>(chunkPos);
    chunk->applyData(std::move(data));
    chunks_.emplace(chunkPos, std::move(chunk));
    return true;
}

bool VoxelWorld::unloadChunk(glm::ivec3 chunkPos) {
    auto it = chunks_.find(chunkPos);
    if (it == chunks_.end()) {
        return false;
    }
    chunks_.erase(it);
    return true;
}

bool VoxelWorld::setBlock(glm::ivec3 worldPos, BlockData block) {
    if (!isValidBlock(block)) return false;
    auto it = chunks_.find(ChunkLayout::blockToChunk(worldPos));
    return it != chunks_.end() && it->second->setBlock(ChunkLayout::worldToLocal(worldPos), block);
}

BlockData VoxelWorld::getBlock(glm::ivec3 worldPos) const {
    const Chunk* chunk = findChunk(ChunkLayout::blockToChunk(worldPos));
    if (chunk == nullptr) {
        return BlockData{};
    }
    return chunk->getBlock(ChunkLayout::worldToLocal(worldPos));
}

BlockQueryResult VoxelWorld::queryBlock(glm::ivec3 worldPos) const {
    const Chunk* chunk = findChunk(ChunkLayout::blockToChunk(worldPos));
    if (chunk == nullptr) {
        return BlockQueryResult::Unknown;
    }
    return chunk->getBlock(ChunkLayout::worldToLocal(worldPos)).type == BlockType::Air
               ? BlockQueryResult::Empty
               : BlockQueryResult::Solid;
}
