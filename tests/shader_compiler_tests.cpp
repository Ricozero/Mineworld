#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>
#include <thread>

#include "shader_compiler.h"
#include "test_support.h"

namespace {

namespace fs = std::filesystem;
constexpr std::array<const char*, 6> kSources = {"vs_unlit.sc", "fs_unlit.sc", "vs_chunk.sc", "fs_chunk.sc", "vs_imgui.sc", "fs_imgui.sc"};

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
        ASSERT_TRUE(fs::is_regular_file(root_ / "shaders/include/bgfx_shader.sh"));
        oldTime_ = fs::file_time_type::clock::now() - std::chrono::hours(24);
        for (const auto& entry : fs::recursive_directory_iterator(root_)) {
            if (entry.is_regular_file()) fs::last_write_time(entry.path(), oldTime_);
        }
    }

    void TearDown() override { ASSERT_NO_THROW(removeTestDirectory()); }

    void removeTestDirectory() {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        for (;;) {
            std::error_code error;
            fs::remove_all(root_, error);
            if (!error) return;
            bool retry = false;
#if defined(_WIN32)
            retry = error == std::errc::permission_denied || error == std::errc::device_or_resource_busy ||
                    (error.category() == std::system_category() && (error.value() == 32 || error.value() == 33));
#endif
            if (!retry || std::chrono::steady_clock::now() >= deadline) throw fs::filesystem_error("remove shader test directory", root_, error);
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
    EXPECT_EQ(std::distance(fs::directory_iterator(binaryDir), fs::directory_iterator()), 6);
    EXPECT_EQ(std::distance(fs::directory_iterator(exeDir_ / "shaders"), fs::directory_iterator()), 1);
    EXPECT_FALSE(fs::exists(exeDir_ / "shaders/include"));
    fs::remove_all(exeDir_ / "tools");
    EXPECT_TRUE(prepareShaderBinaries(exeDir_, bgfx::RendererType::Direct3D12, binaryDir));
}

TEST_F(ShaderCompilerTest, OneNewerSourceRebuildsAllAndLeavesOtherBackendUntouched) {
    fs::path binaryDir;
    ASSERT_TRUE(prepareShaderBinaries(exeDir_, bgfx::RendererType::Direct3D11, binaryDir));
    for (const auto name : kSources) fs::last_write_time(binaryDir / (std::string(name) + ".bin"), oldTime_ + std::chrono::hours(3));
    fs::last_write_time(binaryDir / "vs_unlit.sc.bin", oldTime_ + std::chrono::hours(1));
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
        const auto binary = binaryDir / "vs_unlit.sc.bin";
        if (empty) std::ofstream(binary, std::ios::trunc).close();
        else fs::remove(binary);
        ASSERT_TRUE(prepareShaderBinaries(exeDir_, bgfx::RendererType::Direct3D11, binaryDir));
        expectAllRecompiled(binaryDir);
    }
    std::ofstream(root_ / "shaders/common.sc") << "// shared shader input\n";
    std::ofstream(root_ / "shaders/common.sh") << "// shared shader header\n";
    for (const auto& shared : {root_ / "shaders/varying.def.sc", root_ / "shaders/common.sc", root_ / "shaders/common.sh", root_ / "shaders/include/bgfx_shader.sh"}) {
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
    fs::remove_all(exeDir_ / "tools");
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
        fs::copy_file(sourceDir / (fs::path(name).filename().string().starts_with("vs_") ? "vs_unlit.sc" : "fs_unlit.sc"), sourceDir / name);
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
    fs::remove_all(exeDir_ / "tools");
    EXPECT_TRUE(prepareShaderBinaries(exeDir_, bgfx::RendererType::Direct3D11, binaryDir));
}

TEST_F(ShaderCompilerTest, RejectsEmptyShaderSourceSet) {
    for (const auto name : kSources) fs::remove(root_ / "shaders" / name);
    fs::path binaryDir;
    EXPECT_FALSE(prepareShaderBinaries(exeDir_, bgfx::RendererType::Direct3D11, binaryDir));
    EXPECT_TRUE(binaryDir.empty());
}

}  // namespace
