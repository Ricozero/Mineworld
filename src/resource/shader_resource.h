#pragma once

#include <bgfx/bgfx.h>

#include <filesystem>

#include "resource/resource_manager.h"

struct ShaderProgramDesc {
    std::filesystem::path vertexBinary;
    std::filesystem::path fragmentBinary;

    bool operator==(const ShaderProgramDesc&) const = default;
};

struct ShaderProgramRes {
    using Description = ShaderProgramDesc;

    explicit ShaderProgramRes(bgfx::ProgramHandle program) : program(program) {}
    ~ShaderProgramRes();
    ShaderProgramRes(const ShaderProgramRes&) = delete;
    ShaderProgramRes& operator=(const ShaderProgramRes&) = delete;

    const bgfx::ProgramHandle program;
};

bool registerShaderLoader(ResourceManager& resources, const std::filesystem::path& binaryDir);
