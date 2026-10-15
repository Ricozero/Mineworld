#pragma once

#include <glm/glm.hpp>

#include "chunk_data.h"

class ChunkGenerator {
public:
    static ChunkData generate(glm::ivec3 chunkPos);
};
