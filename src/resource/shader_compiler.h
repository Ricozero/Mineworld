#pragma once

#include <bgfx/bgfx.h>

#include <filesystem>

bool prepareShaderBinaries(const std::filesystem::path& exeDir, bgfx::RendererType::Enum renderer, std::filesystem::path& binaryDir);
