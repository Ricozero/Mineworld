#pragma once

#include <asio.hpp>
#include <cstdint>
#include <deque>
#include <entt/entt.hpp>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <variant>
#include <vector>

#include "actor/actor_manager.h"
#include "actor/system.h"
#include "chunk/chunk_map.h"
#include "client/client_chunk_manager.h"
#include "gameplay/chat.h"
#include "net/net_interface.h"
#include "net/net_protocol.h"
#include "render/chunk_culler.h"
#include "render/chunk_mesh.h"

class RenderContext;

class GameClient {
public:
    enum class State {
        Connecting,
        Awaiting,
        Loading,
        Running,
        Disconnecting,
        Failed,
    };

    GameClient(RenderContext* renderContext, std::string address, uint16_t port);
    GameClient(RenderContext* renderContext, std::unique_ptr<INetClient> netClient);
    ~GameClient();

    uint32_t localSessionId() const { return localSessionId_; }
    bool isSessionReady() const { return state_ == State::Running; }
    bool hasFailed() const { return state_ == State::Failed; }
    State state() const { return state_; }
    std::string statusText() const;

    void registerSystem(std::unique_ptr<System> system);
    void update(float deltaTime);
    void disconnect();

    void submitText(std::string_view text);
    void submitChat(std::string_view text);
    void submitCommand(std::string_view text);
    using Message = std::variant<CommandResponse, ChatMessage>;
    std::optional<Message> consumeMessage();

private:
    void pumpNetwork();
    void processNetworkEvents();
    void onServerPacket(const std::vector<uint8_t>& packet);
    void handleServerHello(const NetServerHello& hello);
    void tryEnterRunning();
    void fail(std::string reason);
    void sendInputToServer();
    void updateBlockInteraction();
    void editBlock(BlockEditAction action);
    void sendPendingMessages();
    void pushMessage(Message message);
    void applyActorUpserts(const NetActorUpsertBatch& batch);
    void applyActorRemoves(const NetActorRemoveBatch& batch);
    void rebuildChunkMeshes();
    void renderWorld();
    void updateRemoteInterpolation();

    // World
    WorldClock worldClock_;
    ChunkMap chunkMap_;
    ActorManager actorManager_;
    ClientChunkManager chunkManager_;
    std::vector<std::unique_ptr<System>> systems_;

    // Rendering
    RenderContext* renderContext_ = nullptr;
    ChunkCuller chunkCuller_;
    ChunkMesh meshScratch_;
    bool meshPoolExhausted_ = false;

    // Network
    asio::io_context ioContext_;
    std::unique_ptr<INetClient> netClient_;
    State state_ = State::Connecting;
    std::string failureReason_;
    uint32_t localSessionId_ = 0;
    float secondsSincePacket_ = 0.0f;
    double keepAliveTimer_ = 0.0;
    bool helloPending_ = true;
    bool disconnectSent_ = false;
    double inputSendTimerMs_ = 0.0;
    std::optional<NetClientInput> lastSentInput_;
    double actorUpdateClock_ = 0.0;

    // Message
    std::deque<std::vector<uint8_t>> pendingMessagePackets_;
    std::deque<Message> messages_;
    std::unordered_set<uint64_t> outstandingCommands_;
    uint64_t nextCommandRequestId_ = 1;
};
