#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>
#include <thread>

#include "resource/shader_compiler.h"
#include "resource/shader_resource.h"
#include "test_support.h"

namespace {

namespace fs = std::filesystem;
constexpr std::array<const char*, 8> kSources = {"vs_color.sc", "fs_color.sc", "vs_entity.sc", "fs_entity.sc", "vs_chunk.sc", "fs_chunk.sc", "vs_imgui.sc", "fs_imgui.sc"};

std::string contents(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

class ShaderCompilerTest : public testing::Test {
protected:
    void SetUp() override {
        test_support::ensureLogger();
        root_ = fs::path(MINEWORLD_TEST_ROOT) / ".cache/shader compiler tests" / testing::UnitTest::GetInstance()->current_test_info()->name();
        ASSERT_NO_THROW(removeTestDirectory());
        exeDir_ = root_ / "bin";
        fs::create_directories(exeDir_ / "tools");
        fs::create_directories(exeDir_ / "shaders");
        fs::copy(fs::path(MINEWORLD_TEST_ROOT) / "shaders", root_ / "shaders", fs::copy_options::recursive);
        fs::copy(fs::path(MINEWORLD_SHADER_TOOL_DIR) / "tools/bgfx", exeDir_ / "tools/bgfx", fs::copy_options::recursive);
        ASSERT_TRUE(fs::is_regular_file(root_ / "shaders/include/color_space.sh"));
        ASSERT_TRUE(fs::is_regular_file(root_ / "shaders/include/bgfx/bgfx_shader.sh"));
        ASSERT_TRUE(fs::is_regular_file(root_ / "shaders/include/bgfx/bgfx_compute.sh"));
        ASSERT_FALSE(fs::exists(root_ / "shaders/include/bgfx_shader.sh"));
        ASSERT_FALSE(fs::exists(root_ / "shaders/include/bgfx_compute.sh"));
        oldTime_ = fs::file_time_type::clock::now() - std::chrono::hours(24);
        for (const auto& entry : fs::recursive_directory_iterator(root_)) {
            if (entry.is_regular_file()) fs::last_write_time(entry.path(), oldTime_);
        }
    }

    void TearDown() override { ASSERT_NO_THROW(removeTestDirectory()); }

    void removeTestDirectory() { removeDirectory(root_); }

    void removeDirectory(const fs::path& directory) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        for (;;) {
            std::error_code error;
            fs::remove_all(directory, error);
            if (!error) return;
            bool retry = false;
#if defined(_WIN32)
            retry = error == std::errc::permission_denied || error == std::errc::device_or_resource_busy ||
                    (error.category() == std::system_category() && (error.value() == 32 || error.value() == 33));
#endif
            if (!retry || std::chrono::steady_clock::now() >= deadline) throw fs::filesystem_error("remove shader test directory", directory, error);
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    }

    void ageBinaries(const fs::path& directory) {
        for (const auto name : kSources) fs::last_write_time(directory / (std::string(name) + ".bin"), oldTime_ + std::chrono::hours(1));
    }

    void expectAllRecompiled(const fs::path& directory) {
        for (const auto name : kSources) {
            const auto binary = directory / (std::string(name) + ".bin");
            EXPECT_GT(fs::file_size(binary), 0u);
            EXPECT_GT(fs::last_write_time(binary), oldTime_ + std::chrono::hours(1));
        }
    }

    fs::path root_;
    fs::path exeDir_;
    fs::file_time_type oldTime_;
};

TEST_F(ShaderCompilerTest, CompilesOnlySelectedBackendAndReusesFreshCacheWithoutCompiler) {
    fs::path binaryDir;
    ASSERT_TRUE(prepareShaderBinaries(exeDir_, bgfx::RendererType::Direct3D11, binaryDir));
    EXPECT_EQ(binaryDir, exeDir_ / "shaders/dx11");
    EXPECT_EQ(std::distance(fs::directory_iterator(binaryDir), fs::directory_iterator()), kSources.size());
    EXPECT_EQ(std::distance(fs::directory_iterator(exeDir_ / "shaders"), fs::directory_iterator()), 1);
    EXPECT_FALSE(fs::exists(exeDir_ / "shaders/include"));
    removeDirectory(exeDir_ / "tools");
    EXPECT_TRUE(prepareShaderBinaries(exeDir_, bgfx::RendererType::Direct3D12, binaryDir));
}

TEST_F(ShaderCompilerTest, ResourceLoaderOwnsProgramsReusesHandlesAndCleansUpBeforeBgfxShutdown) {
    fs::path binaryDir;
    ASSERT_TRUE(prepareShaderBinaries(exeDir_, bgfx::RendererType::OpenGL, binaryDir));
    bgfx::Init init;
    init.type = bgfx::RendererType::Noop;
    init.resolution.width = 1;
    init.resolution.height = 1;
    ASSERT_TRUE(bgfx::init(init));
    struct Shutdown {
        ~Shutdown() { bgfx::shutdown(); }
    } shutdown;
    ResourceManager resources;
    bgfx::frame();
    bgfx::frame();
    const uint16_t initialPrograms = bgfx::getStats()->numPrograms;
    const uint16_t initialShaders = bgfx::getStats()->numShaders;
    const uint16_t initialUniforms = bgfx::getStats()->numUniforms;
    ASSERT_TRUE(registerShaderLoader(resources, binaryDir));
    const ShaderProgramDesc description{"vs_color.sc.bin", "fs_color.sc.bin"};
    const auto shader = resources.load<ShaderProgramRes>("color", description);
    ASSERT_NE(resources.get(shader), nullptr);
    EXPECT_TRUE(bgfx::isValid(resources.get(shader)->program));
    EXPECT_EQ(resources.load<ShaderProgramRes>("color", description), shader);
    EXPECT_FALSE(resources.load<ShaderProgramRes>("color", {"vs_chunk.sc.bin", "fs_chunk.sc.bin"}));
    EXPECT_FALSE(resources.load<ShaderProgramRes>("missing", {"missing.sc.bin", "fs_color.sc.bin"}));
    EXPECT_FALSE(resources.load<ShaderProgramRes>("mismatched", {"vs_color.sc.bin", "fs_imgui.sc.bin"}));
    ASSERT_TRUE(resources.load<ShaderProgramRes>("mismatched", description));
    ASSERT_TRUE(resources.load<ShaderProgramRes>("missing", description));
    ASSERT_TRUE(resources.load<ShaderProgramRes>("entity", {"vs_entity.sc.bin", "fs_entity.sc.bin"}));
    ASSERT_TRUE(resources.load<ShaderProgramRes>("chunk", {"vs_chunk.sc.bin", "fs_chunk.sc.bin"}));
    ASSERT_TRUE(resources.load<ShaderProgramRes>("imgui", {"vs_imgui.sc.bin", "fs_imgui.sc.bin"}));
    bgfx::frame();
    bgfx::frame();
    EXPECT_EQ(bgfx::getStats()->numPrograms, initialPrograms + 4);
    ASSERT_TRUE(resources.unload(shader));
    EXPECT_EQ(resources.get(shader), nullptr);
    const auto replacement = resources.load<ShaderProgramRes>("color", description);
    ASSERT_NE(resources.get(replacement), nullptr);
    EXPECT_NE(replacement, shader);
    resources.unregisterLoader<ShaderProgramRes>();
    EXPECT_EQ(resources.get(replacement), nullptr);
    EXPECT_FALSE(resources.load<ShaderProgramRes>("color", description));
    bgfx::frame();
    bgfx::frame();
    EXPECT_EQ(bgfx::getStats()->numPrograms, initialPrograms);
    EXPECT_EQ(bgfx::getStats()->numShaders, initialShaders);
    EXPECT_EQ(bgfx::getStats()->numUniforms, initialUniforms);
}

TEST_F(ShaderCompilerTest, ReloadReplacesProgramsPreservesUniformsAndKeepsOldProgramsOnFailure) {
    fs::path binaryDir;
    ASSERT_TRUE(prepareShaderBinaries(exeDir_, bgfx::RendererType::OpenGL, binaryDir));
    bgfx::Init init;
    init.type = bgfx::RendererType::Noop;
    init.resolution.width = 1;
    init.resolution.height = 1;
    ASSERT_TRUE(bgfx::init(init));
    struct Shutdown {
        ~Shutdown() { bgfx::shutdown(); }
    } shutdown;
    ResourceManager resources;
    bgfx::frame();
    bgfx::frame();
    const uint16_t initialPrograms = bgfx::getStats()->numPrograms;
    const uint16_t initialShaders = bgfx::getStats()->numShaders;
    const uint16_t initialUniforms = bgfx::getStats()->numUniforms;
    const auto fadeUniform = bgfx::createUniform("u_chunkFade", bgfx::UniformType::Vec4);
    const auto textureUniform = bgfx::createUniform("s_tex", bgfx::UniformType::Sampler);
    const auto blockUniform = bgfx::createUniform("s_blockTextures", bgfx::UniformType::Sampler);
    constexpr std::array<const char*, 4> lightingNames = {"u_sunDirection", "u_sunColor", "u_moonColor", "u_ambientColor"};
    std::array<bgfx::UniformHandle, 4> lightingUniforms;
    for (size_t i = 0; i < lightingUniforms.size(); ++i) lightingUniforms[i] = bgfx::createUniform(lightingNames[i], bgfx::UniformType::Vec4);
    struct Uniforms {
        bgfx::UniformHandle fade;
        bgfx::UniformHandle texture;
        bgfx::UniformHandle blocks;
        std::array<bgfx::UniformHandle, 4> lighting;
        ~Uniforms() {
            bgfx::destroy(fade);
            bgfx::destroy(texture);
            bgfx::destroy(blocks);
            for (const auto uniform : lighting) bgfx::destroy(uniform);
        }
    } uniforms{fadeUniform, textureUniform, blockUniform, lightingUniforms};
    ASSERT_TRUE(registerShaderLoader(resources, binaryDir));
    const auto color = resources.load<ShaderProgramRes>("color", {"vs_color.sc.bin", "fs_color.sc.bin"});
    const auto entity = resources.load<ShaderProgramRes>("entity", {"vs_entity.sc.bin", "fs_entity.sc.bin"});
    const auto chunk = resources.load<ShaderProgramRes>("chunk", {"vs_chunk.sc.bin", "fs_chunk.sc.bin"});
    const auto imgui = resources.load<ShaderProgramRes>("imgui", {"vs_imgui.sc.bin", "fs_imgui.sc.bin"});
    ASSERT_NE(resources.get(color), nullptr);
    ASSERT_NE(resources.get(entity), nullptr);
    ASSERT_NE(resources.get(chunk), nullptr);
    ASSERT_NE(resources.get(imgui), nullptr);
    const auto* oldColor = resources.get(color);
    const auto* oldEntity = resources.get(entity);
    const auto* oldChunk = resources.get(chunk);
    const auto* oldImgui = resources.get(imgui);
    const auto oldProgram = oldColor->program;
    const auto colorSource = root_ / "shaders/fs_color.sc";
    auto changedSource = contents(colorSource);
    const auto colorOffset = changedSource.find("gl_FragColor = v_color0;");
    ASSERT_NE(colorOffset, std::string::npos);
    changedSource.replace(colorOffset, std::string("gl_FragColor = v_color0;").size(), "gl_FragColor = v_color0 * vec4(0.5, 1.0, 1.0, 1.0);");
    std::ofstream(colorSource, std::ios::trunc) << changedSource;
    ASSERT_TRUE(prepareShaderBinaries(exeDir_, bgfx::RendererType::OpenGL, binaryDir));

    fs::copy_file(binaryDir / "fs_imgui.sc.bin", binaryDir / "fs_chunk.sc.bin", fs::copy_options::overwrite_existing);
    EXPECT_FALSE(resources.reloadAll());
    EXPECT_EQ(resources.get(color), oldColor);
    EXPECT_EQ(resources.get(entity), oldEntity);
    EXPECT_EQ(resources.get(chunk), oldChunk);
    EXPECT_EQ(resources.get(imgui), oldImgui);
    bgfx::frame();
    bgfx::frame();
    EXPECT_EQ(bgfx::getStats()->numPrograms, initialPrograms + 4);
    fs::remove(binaryDir / "fs_chunk.sc.bin");
    ASSERT_TRUE(prepareShaderBinaries(exeDir_, bgfx::RendererType::OpenGL, binaryDir));
    ASSERT_TRUE(resources.reloadAll());
    EXPECT_NE(resources.get(color)->program.idx, oldProgram.idx);
    EXPECT_EQ(resources.load<ShaderProgramRes>("color", {"vs_color.sc.bin", "fs_color.sc.bin"}), color);
    for (int attempt = 0; attempt < 2; ++attempt) ASSERT_TRUE(resources.reloadAll());
    bgfx::frame();
    bgfx::frame();
    EXPECT_EQ(bgfx::getStats()->numPrograms, initialPrograms + 4);
    EXPECT_EQ(bgfx::getStats()->numUniforms, initialUniforms + 3 + lightingUniforms.size());
    bgfx::UniformInfo fadeInfo;
    bgfx::UniformInfo textureInfo;
    bgfx::getUniformInfo(fadeUniform, fadeInfo);
    bgfx::getUniformInfo(textureUniform, textureInfo);
    EXPECT_STREQ(fadeInfo.name, "u_chunkFade");
    EXPECT_EQ(fadeInfo.type, bgfx::UniformType::Vec4);
    EXPECT_EQ(fadeInfo.num, 1);
    EXPECT_STREQ(textureInfo.name, "s_tex");
    EXPECT_EQ(textureInfo.type, bgfx::UniformType::Sampler);
    for (size_t i = 0; i < lightingUniforms.size(); ++i) {
        bgfx::UniformInfo info;
        bgfx::getUniformInfo(lightingUniforms[i], info);
        EXPECT_STREQ(info.name, lightingNames[i]);
        EXPECT_EQ(info.type, bgfx::UniformType::Vec4);
        EXPECT_EQ(info.num, 1);
    }

    const auto* currentColor = resources.get(color);
    const auto* currentEntity = resources.get(entity);
    const auto* currentChunk = resources.get(chunk);
    const auto* currentImgui = resources.get(imgui);
    std::ofstream(root_ / "shaders/fs_chunk.sc", std::ios::app) << "\n#error deliberate reload compile failure\n";
    EXPECT_FALSE(prepareShaderBinaries(exeDir_, bgfx::RendererType::OpenGL, binaryDir));
    EXPECT_EQ(resources.get(color), currentColor);
    EXPECT_EQ(resources.get(entity), currentEntity);
    EXPECT_EQ(resources.get(chunk), currentChunk);
    EXPECT_EQ(resources.get(imgui), currentImgui);
    resources.unregisterLoader<ShaderProgramRes>();
    bgfx::frame();
    bgfx::frame();
    EXPECT_EQ(bgfx::getStats()->numPrograms, initialPrograms);
    EXPECT_EQ(bgfx::getStats()->numShaders, initialShaders);
    EXPECT_EQ(bgfx::getStats()->numUniforms, initialUniforms + 3 + lightingUniforms.size());
}

TEST_F(ShaderCompilerTest, OneNewerSourceRebuildsAllAndLeavesOtherBackendUntouched) {
    fs::path binaryDir;
    ASSERT_TRUE(prepareShaderBinaries(exeDir_, bgfx::RendererType::Direct3D11, binaryDir));
    for (const auto name : kSources) fs::last_write_time(binaryDir / (std::string(name) + ".bin"), oldTime_ + std::chrono::hours(3));
    fs::last_write_time(binaryDir / "vs_color.sc.bin", oldTime_ + std::chrono::hours(1));
    fs::create_directories(exeDir_ / "shaders/spirv");
    const auto other = exeDir_ / "shaders/spirv/sentinel.bin";
    std::ofstream(other) << "other backend";
    fs::last_write_time(other, oldTime_);
    fs::last_write_time(root_ / "shaders/fs_chunk.sc", oldTime_ + std::chrono::hours(2));
    ASSERT_TRUE(prepareShaderBinaries(exeDir_, bgfx::RendererType::Direct3D11, binaryDir));
    expectAllRecompiled(binaryDir);
    for (const auto name : kSources) EXPECT_GT(fs::last_write_time(binaryDir / (std::string(name) + ".bin")), oldTime_ + std::chrono::hours(3));
    EXPECT_EQ(contents(other), "other backend");
    EXPECT_EQ(fs::last_write_time(other), oldTime_);
}

TEST_F(ShaderCompilerTest, MissingAndEmptyBinaryAndSharedInputsRebuildAll) {
    fs::path binaryDir;
    ASSERT_TRUE(prepareShaderBinaries(exeDir_, bgfx::RendererType::Direct3D11, binaryDir));
    for (const bool empty : {false, true}) {
        ageBinaries(binaryDir);
        const auto binary = binaryDir / "vs_color.sc.bin";
        if (empty) std::ofstream(binary, std::ios::trunc).close();
        else fs::remove(binary);
        ASSERT_TRUE(prepareShaderBinaries(exeDir_, bgfx::RendererType::Direct3D11, binaryDir));
        expectAllRecompiled(binaryDir);
    }
    std::ofstream(root_ / "shaders/common.sc") << "// shared shader input\n";
    std::ofstream(root_ / "shaders/common.sh") << "// shared shader header\n";
    for (const auto& shared : {root_ / "shaders/varying.def.sc", root_ / "shaders/common.sc", root_ / "shaders/common.sh",
                               root_ / "shaders/include/color_space.sh", root_ / "shaders/include/bgfx/bgfx_shader.sh", root_ / "shaders/include/bgfx/bgfx_compute.sh"}) {
        ageBinaries(binaryDir);
        fs::last_write_time(shared, fs::file_time_type::clock::now());
        ASSERT_TRUE(prepareShaderBinaries(exeDir_, bgfx::RendererType::Direct3D11, binaryDir));
        expectAllRecompiled(binaryDir);
    }
}

TEST_F(ShaderCompilerTest, CompileFailureStopsStartupAndMissingOutputForcesFullRetry) {
    fs::path binaryDir;
    ASSERT_TRUE(prepareShaderBinaries(exeDir_, bgfx::RendererType::Direct3D11, binaryDir));
    ageBinaries(binaryDir);
    const auto cache = binaryDir;
    const auto source = root_ / "shaders/fs_chunk.sc";
    const auto validSource = contents(source);
    std::ofstream(source, std::ios::app) << "\n#error deliberate compile failure\n";
    EXPECT_FALSE(prepareShaderBinaries(exeDir_, bgfx::RendererType::Direct3D11, binaryDir));
    EXPECT_TRUE(binaryDir.empty());
    EXPECT_FALSE(fs::exists(cache / "fs_chunk.sc.bin"));
    std::ofstream(source, std::ios::trunc) << validSource;
    fs::last_write_time(source, oldTime_);
    for (const auto name : kSources) {
        const auto binary = cache / (std::string(name) + ".bin");
        if (fs::exists(binary)) fs::last_write_time(binary, oldTime_ + std::chrono::hours(1));
    }
    ASSERT_TRUE(prepareShaderBinaries(exeDir_, bgfx::RendererType::Direct3D11, binaryDir));
    expectAllRecompiled(binaryDir);
}

TEST_F(ShaderCompilerTest, CompilesOpenGLGLESAndVulkanWithMatchingProfiles) {
    for (const auto renderer : {bgfx::RendererType::OpenGL, bgfx::RendererType::OpenGLES, bgfx::RendererType::Vulkan}) {
        SCOPED_TRACE(static_cast<int>(renderer));
        fs::path binaryDir;
        ASSERT_TRUE(prepareShaderBinaries(exeDir_, renderer, binaryDir));
        for (const auto name : kSources) {
            const auto data = contents(binaryDir / (std::string(name) + ".bin"));
            ASSERT_GT(data.size(), 3u);
            EXPECT_EQ(data.substr(0, 3), std::string(name).starts_with("vs_") ? "VSH" : "FSH");
        }
    }
}

TEST_F(ShaderCompilerTest, RejectsMissingSourceCompilerAndUnsupportedBackend) {
    fs::path binaryDir;
    EXPECT_FALSE(prepareShaderBinaries(exeDir_, bgfx::RendererType::Noop, binaryDir));
    removeDirectory(exeDir_ / "tools");
    EXPECT_FALSE(prepareShaderBinaries(exeDir_, bgfx::RendererType::Direct3D11, binaryDir));
    fs::remove(root_ / "shaders/varying.def.sc");
    EXPECT_FALSE(prepareShaderBinaries(exeDir_, bgfx::RendererType::Direct3D11, binaryDir));
    EXPECT_TRUE(binaryDir.empty());
}

TEST_F(ShaderCompilerTest, DiscoversAddedShadersAndPreservesSubdirectories) {
    fs::path binaryDir;
    ASSERT_TRUE(prepareShaderBinaries(exeDir_, bgfx::RendererType::Direct3D11, binaryDir));
    ageBinaries(binaryDir);
    const auto sourceDir = root_ / "shaders";
    fs::create_directories(sourceDir / "effects");
    const std::array<const char*, 3> added = {"vs_added.sc", "fs_added.sc", "effects/vs_added.sc"};
    for (const auto name : added) {
        fs::copy_file(sourceDir / (fs::path(name).filename().string().starts_with("vs_") ? "vs_color.sc" : "fs_color.sc"), sourceDir / name);
        fs::last_write_time(sourceDir / name, oldTime_);
    }
    std::ofstream(sourceDir / "common.sc") << "// not a shader entry point\n";
    std::ofstream(sourceDir / "vs_header.sh") << "// shader header\n";
    std::ofstream(sourceDir / "cs_ignored.sc") << "// compute shaders are not compiled\n";
    ASSERT_TRUE(prepareShaderBinaries(exeDir_, bgfx::RendererType::Direct3D11, binaryDir));
    expectAllRecompiled(binaryDir);
    for (const auto name : added) {
        const auto data = contents(binaryDir / (std::string(name) + ".bin"));
        ASSERT_GT(data.size(), 3u);
        EXPECT_EQ(data.substr(0, 3), fs::path(name).filename().string().starts_with("vs_") ? "VSH" : "FSH");
    }
    EXPECT_FALSE(fs::exists(binaryDir / "common.sc.bin"));
    EXPECT_FALSE(fs::exists(binaryDir / "vs_header.sh.bin"));
    EXPECT_FALSE(fs::exists(binaryDir / "cs_ignored.sc.bin"));
    removeDirectory(exeDir_ / "tools");
    EXPECT_TRUE(prepareShaderBinaries(exeDir_, bgfx::RendererType::Direct3D11, binaryDir));
}

TEST_F(ShaderCompilerTest, RejectsEmptyShaderSourceSet) {
    for (const auto name : kSources) fs::remove(root_ / "shaders" / name);
    fs::path binaryDir;
    EXPECT_FALSE(prepareShaderBinaries(exeDir_, bgfx::RendererType::Direct3D11, binaryDir));
    EXPECT_TRUE(binaryDir.empty());
}

}  // namespace
