#pragma once

#include <glm/glm.hpp>

#include "chunk/chunk_data.h"

class ChunkGenerator {
public:
    static ChunkData generate(glm::ivec3 chunkPos);
};
