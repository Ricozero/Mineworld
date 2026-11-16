#pragma once

#include <flatbuffers/flatbuffers.h>

#include <cstddef>
#include <cstdint>
#include <glm/glm.hpp>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "actor/entity.h"
#include "actor/player_mode.h"
#include "chunk/chunk_codec.h"
#include "chunk/chunk_data.h"
#include "gameplay/block_interaction.h"
#include "gameplay/chat.h"
#include "gameplay/command.h"
#include "net_protocol_generated.h"
#include "world/world_clock.h"

inline constexpr size_t kMaxActorUpsertsPerBatch = 128;
inline constexpr size_t kMaxActorRemovesPerBatch = 1024;

inline constexpr size_t kMaxChunkBatchBytes = 32 * 1024;
inline constexpr size_t kMaxChunkUpsertsPerBatch = 64;
inline constexpr size_t kMaxChunkUnloadsPerBatch = 256;

struct NetServerHello {
    uint32_t sessionId = 0;
    ActorId actorId = 0;
    std::string actorName;
    glm::vec3 position{0.0f};
    float yaw = 0.0f;
    float pitch = 0.0f;
    PlayerMode playerMode = PlayerMode::Survival;
    std::vector<glm::ivec3> coreChunks;
    WorldTime worldTime;
};

struct NetClientInput {
    glm::vec3 position{0.0f};
    glm::vec3 velocity{0.0f};
    float yaw = 0.0f;
    float pitch = 0.0f;
    PlayerMode playerMode = PlayerMode::Survival;
};

struct NetActorState {
    ActorId id = 0;
    std::string name;
    glm::vec3 position{0.0f};
    glm::vec3 velocity{0.0f};
    float yaw = 0.0f;
    float pitch = 0.0f;
    ActorType actorType = ActorType::Actor;
    PlayerMode playerMode = PlayerMode::Survival;
    uint64_t version = 1;
};

struct NetActorUpsertBatch {
    std::vector<NetActorState> actors;
};

struct NetActorRemoveBatch {
    std::vector<ActorId> actorIds;
};

struct NetChunkUpsert {
    glm::ivec3 chunkPos{0};
    std::shared_ptr<const EncodedChunkData> data;
};

struct NetDecodedChunkUpsert {
    glm::ivec3 chunkPos{0};
    ChunkData blocks;
};

struct NetChunkUnload {
    glm::ivec3 chunkPos{0};
};

struct NetBlockEdit {
    glm::ivec3 blockPos{0};
    BlockEditAction action = BlockEditAction::Break;
    BlockData block;
};

struct NetBlockUpdate {
    glm::ivec3 blockPos{0};
    BlockData block;
};

mineworld::net::NetMessagePayload getPacketType(std::span<const uint8_t> bytes);

std::vector<uint8_t> serializeClientHello();
std::vector<uint8_t> serializeClientDisconnect();
std::vector<uint8_t> serializeClientReady();
std::vector<uint8_t> serializeKeepAlive();

std::vector<uint8_t> serializeServerHello(const NetServerHello& hello);
bool deserializeServerHello(std::span<const uint8_t> bytes, NetServerHello& outHello);

std::vector<uint8_t> serializeWorldTime(const WorldTime& time);
bool deserializeWorldTime(std::span<const uint8_t> bytes, WorldTime& outTime);

std::vector<uint8_t> serializeClientInput(const NetClientInput& input);
bool deserializeClientInput(std::span<const uint8_t> bytes, NetClientInput& outInput);

std::vector<uint8_t> serializeActorUpsertBatch(std::span<const NetActorState* const> actors, flatbuffers::FlatBufferBuilder& builder);
bool deserializeActorUpsertBatch(std::span<const uint8_t> bytes, NetActorUpsertBatch& outBatch);

std::vector<uint8_t> serializeActorRemoveBatch(std::span<const ActorId> actorIds, flatbuffers::FlatBufferBuilder& builder);
bool deserializeActorRemoveBatch(std::span<const uint8_t> bytes, NetActorRemoveBatch& outBatch);

std::vector<uint8_t> serializeChunkUpsertBatch(std::span<const NetChunkUpsert> chunks, flatbuffers::FlatBufferBuilder& builder);
bool deserializeChunkUpsertBatch(std::span<const uint8_t> bytes, std::vector<NetDecodedChunkUpsert>& outChunks);

std::vector<uint8_t> serializeChunkUnloadBatch(std::span<const NetChunkUnload> chunks, flatbuffers::FlatBufferBuilder& builder);
bool deserializeChunkUnloadBatch(std::span<const uint8_t> bytes, std::vector<NetChunkUnload>& outChunks);

std::vector<uint8_t> serializeBlockEdit(const NetBlockEdit& edit);
bool deserializeBlockEdit(std::span<const uint8_t> bytes, NetBlockEdit& outEdit);

std::vector<uint8_t> serializeBlockUpdate(const NetBlockUpdate& update);
bool deserializeBlockUpdate(std::span<const uint8_t> bytes, NetBlockUpdate& outUpdate);

std::vector<uint8_t> serializeCommandRequest(const CommandRequest& command);
bool deserializeCommandRequest(std::span<const uint8_t> bytes, CommandRequest& outCommand);

std::vector<uint8_t> serializeCommandResponse(const CommandResponse& response);
bool deserializeCommandResponse(std::span<const uint8_t> bytes, CommandResponse& outResponse);

std::vector<uint8_t> serializeChatRequest(std::string_view text);
bool deserializeChatRequest(std::span<const uint8_t> bytes, std::string& outText);

std::vector<uint8_t> serializeChatMessage(const ChatMessage& message);
bool deserializeChatMessage(std::span<const uint8_t> bytes, ChatMessage& outMessage);
