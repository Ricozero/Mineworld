#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <entt/entt.hpp>
#include <filesystem>
#include <glm/glm.hpp>
#include <optional>
#include <string>
#include <vector>

#include "actor/entity.h"
#include "common/input_history.h"
#include "common/orientation.h"
#include "common/text.h"
#include "gameplay/block_interaction.h"
#include "render/world_lighting.h"
#include "resource/shader_resource.h"
#include "resource/texture_array_resource.h"
#include "resource/texture_resource.h"
#include "world/world_clock.h"

class ClientChunkManager;
class ChunkCuller;
class ActorManager;
struct Frustum;
struct ImDrawData;
struct ImGuiContext;
struct GLFWwindow;

class RenderContext {
public:
    // clang-format off
    enum class StartMenuAction { None, Local, Remote, Quit };
    enum class ConnectingAction { None, Cancel };
    enum class InGameMenuAction { None, ReturnToStart };
    // clang-format on

    explicit RenderContext(ResourceManager& resources) : resources_(resources) {}
    ~RenderContext();

    RenderContext(const RenderContext&) = delete;
    RenderContext& operator=(const RenderContext&) = delete;

    // Lifecycle
    bool initialize(int width, int height, const char* title, const std::filesystem::path& baseDir);
    void shutdown();

    // Menu screens
    StartMenuAction renderStartMenu(char* addressBuffer, size_t addressBufferSize, int& port);
    ConnectingAction renderConnecting(const std::string& address, uint16_t port, const std::string& status, bool failed);

    // In-game loop
    bool shouldClose() const;
    void pollEvents();
    void beginFrame();
    void endFrame();
    void processInput(glm::vec3& rotation, ControllerInputComponent& input, bool modelVisible);
    std::optional<std::string> consumeConsoleInput();
    void appendConsoleLine(std::string text, bool success = true);
    void setGameActive(bool active) { gameActive_ = active; }
    void setCamera(const TransformComponent& transform, entt::entity localPlayer, bool modelVisible);
    void render(const ActorManager& actorManager, ClientChunkManager& chunkManager, ChunkCuller& chunkCuller, const WorldTime& time);
    bool canSelectBlock() const { return mouseCaptured_ && !console_.open && !inGameMenuOpen_; }
    void setBlockSelection(std::optional<BlockHit> selection) { blockSelection_ = selection; }
    void resetInGameState();

    // In-game menu
    void captureMouse();
    void releaseMouse();
    InGameMenuAction consumeInGameMenuAction();

private:
    // clang-format off
    enum class CursorMode { Hidden, Cross, XYZ, Count };
    enum class CameraViewMode { FirstPerson, ThirdPersonBack, ThirdPersonFront, Count };
    enum class ProfilerMode { Hidden, Summary, Full, Count };
    // clang-format on

    // Init helpers
    bool loadShaders();
    void destroyShaders();
    bool reloadResources();
    bool initializeImGui();
    void shutdownImGui();
    void updateDisplayMetrics();

    // Per-frame render helpers
    void setLightingUniforms();
    void renderSky(const world_lighting::Lighting& lighting, const float* view, const float* projection);
    void renderWorld(const ActorManager& actorManager, const ClientChunkManager& chunkManager, ChunkCuller& chunkCuller, const Frustum& frustum);
    void renderActorNames(const ActorManager& actorManager, const float* viewProjection);
    void renderProfilerOverlay();
    void renderCursorOverlay();
    void renderInGameMenu();
    void renderConsole();
    void renderImGuiDrawData(ImDrawData* drawData);

    // Input helpers
    void openConsole(bool command);
    orientation::Basis cameraBasis() const;

    // Window & renderer
    ResourceManager& resources_;
    std::filesystem::path baseDir_;
    std::vector<uint8_t> fontData_;
    std::vector<uint8_t> fallbackFontData_;
    GLFWwindow* window_ = nullptr;
    bool bgfxInitialized_ = false;
    int framebufferWidth_ = 1280;
    int framebufferHeight_ = 720;
    int windowWidth_ = 1280;
    int windowHeight_ = 720;
    Handle<ShaderProgramRes> colorShader_;
    Handle<ShaderProgramRes> actorShader_;
    Handle<ShaderProgramRes> chunkShader_;
    std::array<uint16_t, 4> lightingUniforms_{0xffff, 0xffff, 0xffff, 0xffff};
    world_lighting::Lighting lighting_ = world_lighting::evaluate(0);
    uint16_t chunkFadeUniform_ = 0xffff;
    Handle<TextureArrayRes> blockTextures_;
    uint16_t blockTextureUniform_ = 0xffff;

    // Camera
    glm::vec3 cameraPosition_{8.0f, 6.0f, 24.0f};
    float cameraYaw_ = -90.0f;
    float cameraPitch_ = -12.0f;
    CameraViewMode cameraViewMode_ = CameraViewMode::FirstPerson;
    entt::entity hiddenActor_ = entt::null;

    // Mouse & input state
    double lastMouseX_ = 0.0;
    double lastMouseY_ = 0.0;
    bool hasMousePosition_ = false;
    bool mouseCaptured_ = false;
    bool gameActive_ = false;
    std::optional<BlockHit> blockSelection_;

    // In-game console
    struct ConsoleState {
        struct Line {
            std::string text;
            bool success;
        };

        bool open = false;
        bool focusInput = false;
        bool positionCursor = false;
        unsigned int openingCharacter = 0;
        InputHistory history;
        std::array<char, kMaxInputTextBytes + 1> input{};
        std::deque<std::string> pendingInputs;
        std::deque<Line> lines;
        std::chrono::steady_clock::time_point lastActivityTime{};
        bool scrollToBottom = false;
    };
    ConsoleState console_;

    // Overlay & in-game menu state
    ProfilerMode profilerMode_ = ProfilerMode::Hidden;
    bool showChunkBorders_ = false;
    CursorMode cursorMode_ = CursorMode::Cross;
    bool inGameMenuOpen_ = false;
    InGameMenuAction pendingInGameMenuAction_ = InGameMenuAction::None;

    // ImGui
    ImGuiContext* imguiContext_ = nullptr;
    bool imguiFrameActive_ = false;
    Handle<ShaderProgramRes> imguiProgram_;
    uint16_t imguiTextureUniform_ = 0xffff;
    Handle<TextureRes> startMenuBackground_;
};
