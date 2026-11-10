#pragma once

#include <cstddef>
#include <glm/glm.hpp>
#include <memory>

#include "chunk/block.h"
#include "chunk/chunk_codec.h"
#include "chunk/chunk_data.h"
#include "chunk/chunk_layout.h"

class Chunk {
public:
    explicit Chunk(glm::ivec3 chunkPos) : chunkPos_(chunkPos) {}
    ~Chunk() = default;

    glm::ivec3 localToWorld(glm::ivec3 localPos) const { return ChunkLayout::localToWorld(chunkPos_, localPos); }

    glm::ivec3 getPosition() const { return chunkPos_; }
    const ChunkData& getData() const { return data_; }
    std::shared_ptr<const EncodedChunkData> getEncodedData() const;
    BlockData getBlock(size_t index) const { return data_.get(index); }
    BlockData getBlock(glm::ivec3 localPos) const;
    bool setBlock(glm::ivec3 localPos, BlockData blockData);
    void clearBlock(glm::ivec3 localPos);
    void applyData(ChunkData&& data);

    bool isUniform() const { return data_.isUniform(); }
    BlockData uniformBlock() const { return data_.uniformBlock(); }
    size_t blockCount() const { return data_.blockCount(); }
    bool isEmpty() const { return blockCount() == 0; }

private:
    glm::ivec3 chunkPos_{0};
    ChunkData data_;
    mutable std::shared_ptr<const EncodedChunkData> encodedData_;
};
