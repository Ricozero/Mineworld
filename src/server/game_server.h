#pragma once

#include <flatbuffers/flatbuffers.h>

#include <asio.hpp>
#include <cstdint>
#include <deque>
#include <glm/glm.hpp>
#include <glm/gtx/hash.hpp>
#include <limits>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <unordered_map>
#include <vector>

#include "actor/actor_manager.h"
#include "actor/system.h"
#include "chunk/chunk_map.h"
#include "net/net_interface.h"
#include "net/net_protocol.h"
#include "server/server_actor_replication.h"
#include "server/server_chunk_manager.h"

class GameServer {
public:
    GameServer();
    explicit GameServer(std::unique_ptr<INetServer> netServer);
    ~GameServer();

    void registerSystem(std::unique_ptr<System> system);
    void update(float deltaTime);
    CommandResponse executeConsoleCommand(std::string_view text);
    bool isSpawnReady() const;
    bool addPermanentChunk(glm::ivec3 chunkPos);
    bool removePermanentChunk(glm::ivec3 chunkPos);

private:
    enum class ChunkOperation {
        Upsert,
        Unload,
    };

    struct Session {
        static constexpr size_t kInitialActorUpdateBufferBytes = 8192;
        static constexpr glm::ivec3 kInvalidChunkPos{std::numeric_limits<int>::max(), std::numeric_limits<int>::max(), std::numeric_limits<int>::max()};

        uint32_t sessionId = 0;
        bool helloReceived = false;
        bool ready = false;
        double worldTimeSyncTimer = 0.0;
        uint64_t lastCommandRequestId = 0;

        entt::entity actorEntity = entt::null;
        float actorUpdateTimer = 0.0f;
        ServerActorReplication::VisibleActors visibleActors;
        flatbuffers::FlatBufferBuilder actorUpdateBuilder{kInitialActorUpdateBufferBytes};

        glm::ivec3 lastChunkPos = kInvalidChunkPos;
        std::vector<glm::ivec3> cachedVisibleChunks;
        std::vector<glm::ivec3> cachedRetentionChunks;
        std::vector<glm::ivec3> coreChunks;
        std::unordered_map<glm::ivec3, ChunkOperation> pendingChunkUpdates;
        std::deque<NetBlockUpdate> pendingBlockUpdates;
        flatbuffers::FlatBufferBuilder chunkUpdateBuilder{kMaxChunkBatchBytes};
    };

    Session& getOrCreateSession(uint32_t sessionId);
    void sendActorUpdates(Session& session, float deltaTime);
    void sendChunkUpdates(Session& session);
    void sendBlockUpdates(Session& session);
    void updateChunks();
    void rebuildSessionChunkDemand(Session& session, glm::ivec3 currentChunkPos, ServerChunkManager::TimePoint now);
    void releaseSessionChunkDemand(Session& session, ServerChunkManager::TimePoint now);
    void releaseSessionCoreChunkDemand(Session& session, ServerChunkManager::TimePoint now);
    void updateRobotChunkDemand(entt::entity entity, glm::ivec3 currentChunkPos, ServerChunkManager::TimePoint now);
    void releaseRobotChunkDemand(glm::ivec3 lastChunkPos, ServerChunkManager::TimePoint now);
    void processQueuedChunks(const std::vector<glm::ivec3>& chunkFoci);
    void processPendingUnloads(ServerChunkManager::TimePoint now);
    bool commitChunkLoad(glm::ivec3 chunkPos, ChunkData&& data, uint64_t generationId);
    bool commitChunkUnload(glm::ivec3 chunkPos);
    void queueChunkUpdate(Session& session, const Chunk& chunk, ChunkOperation operation);

    void pumpNetwork();
    void processNetworkEvents();

    bool sendPacket(uint32_t sessionId, std::span<const uint8_t> payload);
    void onSessionConnect(uint32_t sessionId);
    void onSessionDisconnect(uint32_t sessionId);
    bool onSessionPacket(uint32_t sessionId, const std::vector<uint8_t>& packet);
    bool onClientHello(uint32_t sessionId);
    glm::vec3 chooseSpawnPosition();
    void onClientReady(uint32_t sessionId);
    void onClientInput(uint32_t sessionId, const NetClientInput& input);
    void onBlockEdit(uint32_t sessionId, const NetBlockEdit& edit);
    CommandResponse onCommandRequest(std::optional<uint32_t> sessionId, const CommandRequest& command);
    bool onChatRequest(uint32_t sessionId, const std::string& text);

    WorldClock worldClock_;
    ServerChunkManager chunkManager_;
    std::mt19937 randomEngine_{std::random_device{}()};
    ChunkMap chunkMap_;
    ActorManager actorManager_;
    ServerActorReplication actorReplication_{actorManager_};
    std::vector<std::unique_ptr<System>> systems_;

    asio::io_context ioContext_;
    std::unique_ptr<INetServer> netServer_;
    std::unordered_map<uint32_t, Session> sessions_;
    std::unordered_map<entt::entity, glm::ivec3> robotChunks_;
};
