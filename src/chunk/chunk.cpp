#include "chunk/chunk.h"

#include <glm/gtx/string_cast.hpp>
#include <utility>

#include "common/log.h"

std::shared_ptr<const EncodedChunkData> Chunk::getEncodedData() const {
    if (!encodedData_) {
        encodedData_ = std::make_shared<const EncodedChunkData>(ChunkCodec::encode(data_));
    }
    return encodedData_;
}

BlockData Chunk::getBlock(glm::ivec3 localPos) const {
    if (ChunkLayout::isValidLocalPosition(localPos)) {
        return data_.get(ChunkLayout::blockIndex(localPos));
    } else {
        return BlockData{};
    }
}

bool Chunk::setBlock(glm::ivec3 localPos, BlockData blockData) {
    if (ChunkLayout::isValidLocalPosition(localPos)) {
        if (data_.set(ChunkLayout::blockIndex(localPos), blockData)) {
            encodedData_.reset();
            return true;
        }
    } else {
        logging::error("Attempted to set block at {}", glm::to_string(localToWorld(localPos)));
    }
    return false;
}

void Chunk::clearBlock(glm::ivec3 localPos) {
    if (ChunkLayout::isValidLocalPosition(localPos)) {
        setBlock(localPos, BlockData{});
    } else {
        logging::error("Attempted to clear block at {}", glm::to_string(localToWorld(localPos)));
    }
}

void Chunk::applyData(ChunkData&& data) {
    data_ = std::move(data);
    encodedData_.reset();
}
