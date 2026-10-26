#include <gtest/gtest.h>

#include <array>
#include <filesystem>
#include <fstream>

#include "imgui_texture.h"
#include "test_support.h"

namespace {

namespace fs = std::filesystem;

class TextureTest : public testing::Test {
protected:
    void SetUp() override {
        test_support::ensureLogger();
        root_ = fs::path(MINEWORLD_TEST_ROOT) / ".cache/texture tests" / testing::UnitTest::GetInstance()->current_test_info()->name();
        fs::create_directories(root_);
        bgfx::Init init;
        init.type = bgfx::RendererType::Noop;
        init.resolution.width = 1;
        init.resolution.height = 1;
        initialized_ = bgfx::init(init);
        ASSERT_TRUE(initialized_);
        advance();
        initialTextures_ = bgfx::getStats()->numTextures;
    }

    void TearDown() override {
        if (initialized_) {
            advance();
            EXPECT_EQ(bgfx::getStats()->numTextures, initialTextures_);
            bgfx::shutdown();
        }
        fs::remove_all(root_);
    }

    void advance() {
        bgfx::frame();
        bgfx::frame();
    }

    void writeImage(uint16_t width, uint16_t height) {
        const std::array<uint8_t, 18> header{0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                             static_cast<uint8_t>(width), static_cast<uint8_t>(width >> 8),
                                             static_cast<uint8_t>(height), static_cast<uint8_t>(height >> 8), 32, 0x28};
        std::ofstream file(root_ / "image.tga", std::ios::binary | std::ios::trunc);
        file.write(reinterpret_cast<const char*>(header.data()), header.size());
        const std::array<uint8_t, 4> pixel{30, 60, 90, 255};
        for (size_t i = 0; i < size_t(width) * height; ++i) file.write(reinterpret_cast<const char*>(pixel.data()), pixel.size());
    }

    fs::path root_;
    bool initialized_ = false;
    uint16_t initialTextures_ = 0;
};

TEST_F(TextureTest, FileTexturesReloadWithStableImGuiIdsAndKeepOldTextureOnDecodeFailure) {
    writeImage(2, 3);
    ResourceManager resources;
    ASSERT_TRUE(registerTextureLoader(resources, root_));
    const auto handle = resources.load<TextureRes>("image", {"image.tga"});
    ASSERT_NE(resources.get(handle), nullptr);
    EXPECT_EQ(resources.get(handle)->width, 2);
    EXPECT_EQ(resources.get(handle)->height, 3);
    EXPECT_EQ(resources.load<TextureRes>("image", {"image.tga"}), handle);
    EXPECT_FALSE(resources.load<TextureRes>("image", {"other.tga"}));
    const auto id = imgui_texture::textureId(handle);
    const auto initial = imgui_texture::resolve(resources, id);
    EXPECT_TRUE(bgfx::isValid(initial));
    writeImage(4, 1);
    ASSERT_TRUE(resources.reloadAll());
    EXPECT_EQ(imgui_texture::textureId(handle), id);
    EXPECT_NE(imgui_texture::resolve(resources, id).idx, initial.idx);
    EXPECT_EQ(resources.get(handle)->width, 4);
    EXPECT_EQ(resources.get(handle)->height, 1);
    const auto* current = resources.get(handle);
    std::ofstream(root_ / "image.tga", std::ios::binary | std::ios::trunc) << "broken image";
    EXPECT_FALSE(resources.reloadAll());
    EXPECT_EQ(resources.get(handle), current);
    EXPECT_FALSE(resources.load<TextureRes>("missing", {"missing.png"}));
    resources.unregisterLoader<TextureRes>();
    EXPECT_FALSE(bgfx::isValid(imgui_texture::resolve(resources, id)));
    writeImage(1, 1);
    ASSERT_TRUE(registerTextureLoader(resources, root_));
    const auto replacement = resources.load<TextureRes>("image", {"image.tga"});
    ASSERT_TRUE(replacement);
    EXPECT_FALSE(bgfx::isValid(imgui_texture::resolve(resources, id)));
    EXPECT_TRUE(bgfx::isValid(imgui_texture::resolve(resources, imgui_texture::textureId(replacement))));
}

TEST_F(TextureTest, DynamicTexturesCreateUpdateDestroyAndEncodeZeroIndex) {
    ResourceManager resources;
    EXPECT_NE(imgui_texture::textureId(bgfx::TextureHandle{0}), ImTextureID_Invalid);
    EXPECT_EQ(imgui_texture::resolve(resources, imgui_texture::textureId(bgfx::TextureHandle{0})).idx, 0);
    EXPECT_FALSE(bgfx::isValid(imgui_texture::resolve(resources, ImTextureID_Invalid)));
    EXPECT_FALSE(bgfx::isValid(imgui_texture::resolve(resources, UINT16_MAX + ImTextureID(1))));
    for (const auto format : {ImTextureFormat_RGBA32, ImTextureFormat_Alpha8}) {
        ImTextureData texture;
        texture.Create(format, 8, 8);
        ASSERT_TRUE(imgui_texture::update(texture));
        EXPECT_EQ(texture.Status, ImTextureStatus_OK);
        const auto id = texture.GetTexID();
        EXPECT_TRUE(bgfx::isValid(imgui_texture::resolve(resources, id)));
        texture.Updates.push_back({2, 3, 2, 2});
        texture.SetStatus(ImTextureStatus_WantUpdates);
        ASSERT_TRUE(imgui_texture::update(texture));
        EXPECT_EQ(texture.GetTexID(), id);
        EXPECT_EQ(texture.Status, ImTextureStatus_OK);
        texture.Updates.clear();
        texture.Updates.push_back({7, 7, 2, 2});
        texture.SetStatus(ImTextureStatus_WantUpdates);
        EXPECT_FALSE(imgui_texture::update(texture));
        EXPECT_EQ(texture.Status, ImTextureStatus_WantUpdates);
        texture.WantDestroyNextFrame = true;
        texture.SetStatus(ImTextureStatus_WantDestroy);
        texture.UnusedFrames = 0;
        EXPECT_TRUE(imgui_texture::update(texture));
        EXPECT_EQ(texture.GetTexID(), id);
        texture.UnusedFrames = 1;
        EXPECT_TRUE(imgui_texture::update(texture));
        EXPECT_EQ(texture.Status, ImTextureStatus_Destroyed);
        EXPECT_EQ(texture.GetTexID(), ImTextureID_Invalid);
    }
}

TEST_F(TextureTest, FontsUploadRequestedGlyphsAndGrowWithoutPrebuiltRanges) {
    auto* context = ImGui::CreateContext();
    struct DestroyContext {
        ImGuiContext* context;
        ~DestroyContext() {
            for (auto* texture : ImGui::GetPlatformIO().Textures) imgui_texture::destroy(*texture);
            ImGui::DestroyContext(context);
        }
    } destroyContext{context};
    auto& io = ImGui::GetIO();
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    io.DisplaySize = ImVec2(320, 240);
    ImGui::GetPlatformIO().Renderer_TextureMaxWidth = ImGui::GetPlatformIO().Renderer_TextureMaxHeight = bgfx::getCaps()->limits.maxTextureSize;
    auto* font = io.Fonts->AddFontFromFileTTF((fs::path(MINEWORLD_TEST_ROOT) / "fonts/DroidSansFallbackFull.ttf").string().c_str(), 18);
    ASSERT_NE(font, nullptr);
    const auto renderText = [&](const char* text) {
        ImGui::NewFrame();
        ImGui::GetForegroundDrawList()->AddText(ImVec2(10, 10), IM_COL32_WHITE, text);
        ImGui::Render();
        auto* data = ImGui::GetDrawData();
        EXPECT_NE(data->Textures, nullptr);
        for (auto* texture : *data->Textures) EXPECT_TRUE(imgui_texture::update(*texture));
        for (const auto* list : data->CmdLists) {
            for (const auto& command : list->CmdBuffer) EXPECT_NE(command.GetTexID(), ImTextureID_Invalid);
        }
        advance();
    };
    renderText("Hello");
    auto* baked = font->GetFontBaked(18);
    ASSERT_NE(baked, nullptr);
    const int initialGlyphs = baked->Glyphs.Size;
    renderText("\xe4\xb8\xad\xe6\x96\x87");
    EXPECT_GT(font->GetFontBaked(18)->Glyphs.Size, initialGlyphs);
    EXPECT_NE(font->GetFontBaked(18)->FindGlyphNoFallback(0x4e2d), nullptr);
    EXPECT_NE(font->GetFontBaked(18)->FindGlyphNoFallback(0x6587), nullptr);

    renderText("\xe6\xb5\x8b\xe8\xaf\x95");
    EXPECT_GT(font->GetFontBaked(18)->Glyphs.Size, initialGlyphs + 2);
}

}  // namespace
