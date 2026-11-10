#include "resource/shader_resource.h"

#include <fstream>
#include <limits>
#include <memory>
#include <vector>

#include "common/log.h"

namespace {

std::vector<uint8_t> readShaderBinary(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) return {};
    const auto size = file.tellg();
    if (size <= 0 || size > std::numeric_limits<uint32_t>::max()) return {};
    std::vector<uint8_t> bytes(static_cast<size_t>(size));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size))) return {};
    return bytes;
}

struct ShaderOwner {
    bgfx::ShaderHandle handle = BGFX_INVALID_HANDLE;
    ~ShaderOwner() {
        if (bgfx::isValid(handle)) bgfx::destroy(handle);
    }
};

std::unique_ptr<ShaderProgramRes> loadShaderProgram(const std::filesystem::path& binaryDir, const ShaderProgramDesc& description) {
    const auto vertexData = readShaderBinary(binaryDir / description.vertexBinary);
    const auto fragmentData = readShaderBinary(binaryDir / description.fragmentBinary);
    if (vertexData.empty() || fragmentData.empty()) {
        logging::error("Failed to read shader program {}/{} from {}", description.vertexBinary.string(), description.fragmentBinary.string(), binaryDir.string());
        return nullptr;
    }
    const ShaderOwner vertex{bgfx::createShader(bgfx::copy(vertexData.data(), static_cast<uint32_t>(vertexData.size())))};
    const ShaderOwner fragment{bgfx::createShader(bgfx::copy(fragmentData.data(), static_cast<uint32_t>(fragmentData.size())))};
    if (!bgfx::isValid(vertex.handle) || !bgfx::isValid(fragment.handle)) {
        logging::error("Failed to create shader program {}/{}", description.vertexBinary.string(), description.fragmentBinary.string());
        return nullptr;
    }
    const auto program = bgfx::createProgram(vertex.handle, fragment.handle);
    if (!bgfx::isValid(program)) {
        logging::error("Failed to link shader program {}/{}", description.vertexBinary.string(), description.fragmentBinary.string());
        return nullptr;
    }
    try {
        return std::make_unique<ShaderProgramRes>(program);
    } catch (...) {
        bgfx::destroy(program);
        throw;
    }
}

}  // namespace

ShaderProgramRes::~ShaderProgramRes() {
    if (bgfx::isValid(program)) bgfx::destroy(program);
}

bool registerShaderLoader(ResourceManager& resources, const std::filesystem::path& binaryDir) {
    return resources.registerLoader<ShaderProgramRes>([binaryDir](const ShaderProgramDesc& description) {
        return loadShaderProgram(binaryDir, description);
    });
}
