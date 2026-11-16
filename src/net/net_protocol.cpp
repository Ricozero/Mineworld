#include "net/net_protocol.h"

#include <flatbuffers/flatbuffers.h>
#include <flatbuffers/verifier.h>

#include <cassert>
#include <type_traits>

#include "chunk/chunk_layout.h"
#include "common/text.h"

namespace {

template <typename Payload>
std::vector<uint8_t> finishMessage(flatbuffers::FlatBufferBuilder& builder, flatbuffers::Offset<Payload> payload) {
    constexpr auto kPayloadType = mineworld::net::NetMessagePayloadTraits<Payload>::enum_value;
    static_assert(kPayloadType != mineworld::net::NetMessagePayload::NONE);
    const auto message = mineworld::net::CreateNetMessage(builder, kPayloadType, payload.Union());
    mineworld::net::FinishNetMessageBuffer(builder, message);
    const uint8_t* data = builder.GetBufferPointer();
    return std::vector<uint8_t>(data, data + builder.GetSize());
}

template <typename PayloadBuilder>
std::vector<uint8_t> finishMessage(PayloadBuilder payloadBuilder) {
    flatbuffers::FlatBufferBuilder builder;
    return finishMessage(builder, payloadBuilder(builder));
}

const mineworld::net::NetMessage* tryGetMessage(std::span<const uint8_t> bytes) {
    flatbuffers::Verifier verifier(bytes.data(), bytes.size());
    if (!mineworld::net::VerifyNetMessageBuffer(verifier)) {
        return nullptr;
    }
    return mineworld::net::GetNetMessage(bytes.data());
}

mineworld::net::Vec3 toFbVec3(const glm::vec3& value) {
    return mineworld::net::Vec3(value.x, value.y, value.z);
}

mineworld::net::IVec3 toFbIVec3(const glm::ivec3& value) {
    return mineworld::net::IVec3(value.x, value.y, value.z);
}

glm::vec3 fromFbVec3(const mineworld::net::Vec3* value) {
    return value ? glm::vec3(value->x(), value->y(), value->z()) : glm::vec3(0.0f);
}

glm::ivec3 fromFbIVec3(const mineworld::net::IVec3* value) {
    return value ? glm::ivec3(value->x(), value->y(), value->z()) : glm::ivec3(0);
}

template <typename Enum>
using EnumValue = std::underlying_type_t<Enum>;

template <typename Enum>
EnumValue<Enum> toWireEnum(Enum value) {
    static_assert(std::is_unsigned_v<EnumValue<Enum>>);
    assert(value < Enum::Count);
    return static_cast<EnumValue<Enum>>(value);
}

template <typename Enum>
Enum fromWireEnum(EnumValue<Enum> value, Enum fallback) {
    return value < static_cast<EnumValue<Enum>>(Enum::Count) ? static_cast<Enum>(value) : fallback;
}

}  // namespace

mineworld::net::NetMessagePayload getPacketType(std::span<const uint8_t> bytes) {
    const mineworld::net::NetMessage* message = tryGetMessage(bytes);
    return message ? message->payload_type() : mineworld::net::NetMessagePayload::NONE;
}

std::vector<uint8_t> serializeClientHello() {
    return finishMessage([](flatbuffers::FlatBufferBuilder& builder) {
        return mineworld::net::CreateClientHello(builder);
    });
}

std::vector<uint8_t> serializeClientDisconnect() {
    return finishMessage([](flatbuffers::FlatBufferBuilder& builder) {
        return mineworld::net::CreateClientDisconnect(builder);
    });
}

std::vector<uint8_t> serializeClientReady() {
    return finishMessage([](flatbuffers::FlatBufferBuilder& builder) {
        return mineworld::net::CreateClientReady(builder);
    });
}

std::vector<uint8_t> serializeKeepAlive() {
    return finishMessage([](flatbuffers::FlatBufferBuilder& builder) {
        return mineworld::net::CreateKeepAlive(builder);
    });
}

std::vector<uint8_t> serializeServerHello(const NetServerHello& hello) {
    if (!isValidName(hello.actorName)) return {};
    return finishMessage([&](flatbuffers::FlatBufferBuilder& builder) {
        const auto name = hello.actorName.empty() ? flatbuffers::Offset<flatbuffers::String>{} : builder.CreateString(hello.actorName);
        const mineworld::net::Vec3 position = toFbVec3(hello.position);
        std::vector<mineworld::net::IVec3> coreChunks;
        coreChunks.reserve(hello.coreChunks.size());
        for (const glm::ivec3& chunkPos : hello.coreChunks) {
            coreChunks.push_back(toFbIVec3(chunkPos));
        }
        return mineworld::net::CreateServerHello(
            builder,
            hello.sessionId,
            hello.actorId,
            name,
            &position,
            hello.yaw,
            hello.pitch,
            toWireEnum(hello.playerMode),
            builder.CreateVectorOfStructs(coreChunks),
            mineworld::net::CreateWorldTime(builder, hello.worldTime.seconds, hello.worldTime.dayLength, hello.worldTime.rate));
    });
}

bool deserializeServerHello(std::span<const uint8_t> bytes, NetServerHello& outHello) {
    const mineworld::net::NetMessage* message = tryGetMessage(bytes);
    if (!message || message->payload_type() != mineworld::net::NetMessagePayload::ServerHello) {
        return false;
    }
    const mineworld::net::ServerHello* hello = message->payload_as_ServerHello();
    if (!hello || hello->actor_id() == 0) {
        return false;
    }
    const auto name = hello->actor_name() ? hello->actor_name()->string_view() : std::string_view{};
    if (!isValidName(name)) return false;

    const auto* worldTime = hello->world_time();
    if (!worldTime) return false;
    NetServerHello result;
    result.worldTime = {worldTime->seconds(), worldTime->day_length(), worldTime->rate()};
    result.sessionId = hello->session_id();
    result.actorId = hello->actor_id();
    result.actorName = name;
    result.position = fromFbVec3(hello->position());
    result.yaw = hello->yaw();
    result.pitch = hello->pitch();
    result.playerMode = fromWireEnum(hello->player_mode(), PlayerMode::Survival);
    if (const auto* coreChunks = hello->core_chunks()) {
        result.coreChunks.reserve(coreChunks->size());
        for (const mineworld::net::IVec3* chunkPos : *coreChunks) {
            result.coreChunks.push_back(fromFbIVec3(chunkPos));
        }
    }
    outHello = std::move(result);
    return true;
}

std::vector<uint8_t> serializeWorldTime(const WorldTime& time) {
    return finishMessage([&](flatbuffers::FlatBufferBuilder& builder) {
        return mineworld::net::CreateWorldTimeSync(builder, mineworld::net::CreateWorldTime(builder, time.seconds, time.dayLength, time.rate));
    });
}

bool deserializeWorldTime(std::span<const uint8_t> bytes, WorldTime& outTime) {
    const auto* message = tryGetMessage(bytes);
    const auto* sync = message ? message->payload_as_WorldTimeSync() : nullptr;
    const auto* time = sync ? sync->time() : nullptr;
    if (!time) return false;
    const WorldTime result{time->seconds(), time->day_length(), time->rate()};
    outTime = result;
    return true;
}

std::vector<uint8_t> serializeClientInput(const NetClientInput& input) {
    return finishMessage([&](flatbuffers::FlatBufferBuilder& builder) {
        const mineworld::net::Vec3 position = toFbVec3(input.position);
        const mineworld::net::Vec3 velocity = toFbVec3(input.velocity);
        return mineworld::net::CreateClientInput(
            builder,
            &position,
            &velocity,
            input.yaw,
            input.pitch,
            toWireEnum(input.playerMode));
    });
}

bool deserializeClientInput(std::span<const uint8_t> bytes, NetClientInput& outInput) {
    const mineworld::net::NetMessage* message = tryGetMessage(bytes);
    if (!message || message->payload_type() != mineworld::net::NetMessagePayload::ClientInput) {
        return false;
    }
    const mineworld::net::ClientInput* input = message->payload_as_ClientInput();
    if (!input) {
        return false;
    }
    outInput.position = fromFbVec3(input->position());
    outInput.velocity = fromFbVec3(input->velocity());
    outInput.yaw = input->yaw();
    outInput.pitch = input->pitch();
    outInput.playerMode = fromWireEnum(input->player_mode(), PlayerMode::Survival);
    return true;
}

std::vector<uint8_t> serializeActorUpsertBatch(std::span<const NetActorState* const> actors, flatbuffers::FlatBufferBuilder& builder) {
    builder.Clear();
    if (actors.empty() || actors.size() > kMaxActorUpsertsPerBatch) return {};
    std::vector<flatbuffers::Offset<mineworld::net::ActorState>> entries;
    entries.reserve(actors.size());
    for (const auto* state : actors) {
        if (!state || state->id == 0 || state->version == 0 || !isValidName(state->name)) return {};
        const auto& actor = *state;
        const auto name = actor.name.empty() ? flatbuffers::Offset<flatbuffers::String>{} : builder.CreateString(actor.name);
        const auto position = toFbVec3(actor.position);
        const auto velocity = toFbVec3(actor.velocity);
        entries.push_back(mineworld::net::CreateActorState(
            builder,
            actor.id,
            name,
            &position,
            &velocity,
            actor.yaw,
            actor.pitch,
            toWireEnum(actor.actorType),
            toWireEnum(actor.playerMode),
            actor.version));
    }
    return finishMessage(builder, mineworld::net::CreateActorUpsertBatch(builder, builder.CreateVector(entries)));
}

bool deserializeActorUpsertBatch(std::span<const uint8_t> bytes, NetActorUpsertBatch& outBatch) {
    const auto* message = tryGetMessage(bytes);
    const auto* batch = message ? message->payload_as_ActorUpsertBatch() : nullptr;
    const auto* actors = batch ? batch->actors() : nullptr;
    if (!actors || actors->size() == 0 || actors->size() > kMaxActorUpsertsPerBatch) return false;
    NetActorUpsertBatch result;
    result.actors.reserve(actors->size());
    for (const auto* actor : *actors) {
        if (!actor || actor->id() == 0 || actor->version() == 0) return false;
        const auto name = actor->name() ? actor->name()->string_view() : std::string_view{};
        if (!isValidName(name)) return false;
        result.actors.push_back({
            actor->id(),
            std::string(name),
            fromFbVec3(actor->position()),
            fromFbVec3(actor->velocity()),
            actor->yaw(),
            actor->pitch(),
            fromWireEnum(actor->actor_type(), ActorType::Actor),
            fromWireEnum(actor->player_mode(), PlayerMode::Survival),
            actor->version(),
        });
    }
    outBatch = std::move(result);
    return true;
}

std::vector<uint8_t> serializeActorRemoveBatch(std::span<const ActorId> actorIds, flatbuffers::FlatBufferBuilder& builder) {
    builder.Clear();
    if (actorIds.empty() || actorIds.size() > kMaxActorRemovesPerBatch) return {};
    for (const auto id : actorIds) {
        if (id == 0) return {};
    }
    return finishMessage(builder, mineworld::net::CreateActorRemoveBatch(builder, builder.CreateVector(actorIds.data(), actorIds.size())));
}

bool deserializeActorRemoveBatch(std::span<const uint8_t> bytes, NetActorRemoveBatch& outBatch) {
    const auto* message = tryGetMessage(bytes);
    const auto* batch = message ? message->payload_as_ActorRemoveBatch() : nullptr;
    const auto* ids = batch ? batch->actor_ids() : nullptr;
    if (!ids || ids->size() == 0 || ids->size() > kMaxActorRemovesPerBatch) return false;
    NetActorRemoveBatch result;
    result.actorIds.reserve(ids->size());
    for (const auto id : *ids) {
        if (id == 0) return false;
        result.actorIds.push_back(id);
    }
    outBatch = std::move(result);
    return true;
}

std::vector<uint8_t> serializeChunkUpsertBatch(std::span<const NetChunkUpsert> chunks, flatbuffers::FlatBufferBuilder& builder) {
    builder.Clear();
    if (chunks.empty() || chunks.size() > kMaxChunkUpsertsPerBatch) {
        return {};
    }
    std::vector<flatbuffers::Offset<mineworld::net::ChunkUpsert>> entries;
    entries.reserve(chunks.size());
    for (const auto& chunk : chunks) {
        if (!chunk.data || !ChunkLayout::isChunkInWorld(chunk.chunkPos)) {
            return {};
        }
        const auto& data = *chunk.data;
        if (data.bytes.empty() || data.bytes.size() > ChunkData::kMaxSerializedSize ||
            data.uncompressedSize < ChunkData::kSerializedHeaderSize || data.uncompressedSize > ChunkData::kMaxSerializedSize ||
            (data.compression == ChunkCompression::None && data.bytes.size() != data.uncompressedSize)) {
            return {};
        }
        const auto pos = toFbIVec3(chunk.chunkPos);
        const auto blocks = builder.CreateVector(data.bytes);
        entries.push_back(mineworld::net::CreateChunkUpsert(builder, &pos, toWireEnum(data.compression), data.uncompressedSize, blocks));
    }
    auto bytes = finishMessage(builder, mineworld::net::CreateChunkUpsertBatch(builder, builder.CreateVector(entries)));
    return bytes.size() <= kMaxChunkBatchBytes ? std::move(bytes) : std::vector<uint8_t>{};
}

bool deserializeChunkUpsertBatch(std::span<const uint8_t> bytes, std::vector<NetDecodedChunkUpsert>& outChunks) {
    if (bytes.size() > kMaxChunkBatchBytes) {
        return false;
    }
    const mineworld::net::NetMessage* message = tryGetMessage(bytes);
    if (!message || message->payload_type() != mineworld::net::NetMessagePayload::ChunkUpsertBatch) {
        return false;
    }
    const auto* batch = message->payload_as_ChunkUpsertBatch();
    const auto* chunks = batch ? batch->chunks() : nullptr;
    if (!chunks || chunks->empty() || chunks->size() > kMaxChunkUpsertsPerBatch) {
        return false;
    }
    std::vector<NetDecodedChunkUpsert> result;
    result.reserve(chunks->size());
    for (const auto* chunk : *chunks) {
        if (!chunk || !chunk->chunk_pos() || !chunk->blocks()) {
            return false;
        }
        NetDecodedChunkUpsert decoded;
        decoded.chunkPos = fromFbIVec3(chunk->chunk_pos());
        const auto* blocks = chunk->blocks();
        if (!ChunkLayout::isChunkInWorld(decoded.chunkPos) ||
            !ChunkCodec::decode(fromWireEnum(chunk->compression(), ChunkCompression::None), chunk->uncompressed_size(), std::span(blocks->data(), blocks->size()), decoded.blocks)) {
            return false;
        }
        result.push_back(std::move(decoded));
    }
    outChunks = std::move(result);
    return true;
}

std::vector<uint8_t> serializeChunkUnloadBatch(std::span<const NetChunkUnload> chunks, flatbuffers::FlatBufferBuilder& builder) {
    builder.Clear();
    if (chunks.empty() || chunks.size() > kMaxChunkUnloadsPerBatch) {
        return {};
    }
    std::vector<mineworld::net::ChunkUnload> entries;
    entries.reserve(chunks.size());
    for (const auto& chunk : chunks) {
        if (!ChunkLayout::isChunkInWorld(chunk.chunkPos)) {
            return {};
        }
        entries.emplace_back(toFbIVec3(chunk.chunkPos));
    }
    auto bytes = finishMessage(builder, mineworld::net::CreateChunkUnloadBatch(builder, builder.CreateVectorOfStructs(entries)));
    return bytes.size() <= kMaxChunkBatchBytes ? std::move(bytes) : std::vector<uint8_t>{};
}

bool deserializeChunkUnloadBatch(std::span<const uint8_t> bytes, std::vector<NetChunkUnload>& outChunks) {
    if (bytes.size() > kMaxChunkBatchBytes) {
        return false;
    }
    const auto* message = tryGetMessage(bytes);
    if (!message || message->payload_type() != mineworld::net::NetMessagePayload::ChunkUnloadBatch) {
        return false;
    }
    const auto* batch = message->payload_as_ChunkUnloadBatch();
    const auto* chunks = batch ? batch->chunks() : nullptr;
    if (!chunks || chunks->empty() || chunks->size() > kMaxChunkUnloadsPerBatch) {
        return false;
    }
    std::vector<NetChunkUnload> result;
    result.reserve(chunks->size());
    for (const auto* chunk : *chunks) {
        const auto pos = fromFbIVec3(&chunk->chunk_pos());
        if (!ChunkLayout::isChunkInWorld(pos)) {
            return false;
        }
        result.push_back(NetChunkUnload{pos});
    }
    outChunks = std::move(result);
    return true;
}

std::vector<uint8_t> serializeBlockEdit(const NetBlockEdit& edit) {
    if (!ChunkLayout::isChunkInWorld(ChunkLayout::blockToChunk(edit.blockPos)) || !isValidBlock(edit.block)) return {};
    return finishMessage([&](flatbuffers::FlatBufferBuilder& builder) {
        const auto pos = toFbIVec3(edit.blockPos);
        return mineworld::net::CreateBlockEdit(builder, &pos, toWireEnum(edit.action), packBlock(edit.block));
    });
}

bool deserializeBlockEdit(std::span<const uint8_t> bytes, NetBlockEdit& outEdit) {
    const auto* message = tryGetMessage(bytes);
    if (!message || message->payload_type() != mineworld::net::NetMessagePayload::BlockEdit) return false;
    const auto* edit = message->payload_as_BlockEdit();
    if (!edit || !edit->block_pos()) return false;
    NetBlockEdit result{fromFbIVec3(edit->block_pos()), fromWireEnum(edit->action(), BlockEditAction::Break), unpackBlock(edit->block())};
    if (!ChunkLayout::isChunkInWorld(ChunkLayout::blockToChunk(result.blockPos)) || !isValidBlock(result.block)) return false;
    outEdit = result;
    return true;
}

std::vector<uint8_t> serializeBlockUpdate(const NetBlockUpdate& update) {
    if (!ChunkLayout::isChunkInWorld(ChunkLayout::blockToChunk(update.blockPos)) || !isValidBlock(update.block)) return {};
    return finishMessage([&](flatbuffers::FlatBufferBuilder& builder) {
        const auto pos = toFbIVec3(update.blockPos);
        return mineworld::net::CreateBlockUpdate(builder, &pos, packBlock(update.block));
    });
}

bool deserializeBlockUpdate(std::span<const uint8_t> bytes, NetBlockUpdate& outUpdate) {
    const auto* message = tryGetMessage(bytes);
    if (!message || message->payload_type() != mineworld::net::NetMessagePayload::BlockUpdate) return false;
    const auto* update = message->payload_as_BlockUpdate();
    if (!update || !update->block_pos()) return false;
    NetBlockUpdate result{fromFbIVec3(update->block_pos()), unpackBlock(update->block())};
    if (!ChunkLayout::isChunkInWorld(ChunkLayout::blockToChunk(result.blockPos)) || !isValidBlock(result.block)) return false;
    outUpdate = result;
    return true;
}

std::vector<uint8_t> serializeCommandRequest(const CommandRequest& command) {
    return finishMessage([&](flatbuffers::FlatBufferBuilder& builder) {
        std::vector<flatbuffers::Offset<mineworld::net::CommandArgument>> arguments;
        arguments.reserve(command.arguments.size());
        for (const CommandArgument& argument : command.arguments) {
            mineworld::net::CommandArgumentValue type = mineworld::net::CommandArgumentValue::NONE;
            flatbuffers::Offset<void> value;
            if (const auto* stringValue = std::get_if<std::string>(&argument)) {
                type = mineworld::net::CommandArgumentValue::StringArgument;
                value = mineworld::net::CreateStringArgument(builder, builder.CreateString(*stringValue)).Union();
            } else if (const auto* integerValue = std::get_if<int64_t>(&argument)) {
                type = mineworld::net::CommandArgumentValue::IntegerArgument;
                value = mineworld::net::CreateIntegerArgument(builder, *integerValue).Union();
            } else if (const auto* floatValue = std::get_if<double>(&argument)) {
                type = mineworld::net::CommandArgumentValue::FloatArgument;
                value = mineworld::net::CreateFloatArgument(builder, *floatValue).Union();
            } else if (const auto* boolValue = std::get_if<bool>(&argument)) {
                type = mineworld::net::CommandArgumentValue::BoolArgument;
                value = mineworld::net::CreateBoolArgument(builder, *boolValue).Union();
            } else if (const auto* vec3Value = std::get_if<glm::vec3>(&argument)) {
                type = mineworld::net::CommandArgumentValue::Vec3Argument;
                const mineworld::net::Vec3 wireValue = toFbVec3(*vec3Value);
                value = mineworld::net::CreateVec3Argument(builder, &wireValue).Union();
            }
            arguments.push_back(mineworld::net::CreateCommandArgument(builder, type, value));
        }
        return mineworld::net::CreateCommandRequest(
            builder,
            command.requestId,
            toWireEnum(command.operation),
            builder.CreateVector(arguments));
    });
}

bool deserializeCommandRequest(std::span<const uint8_t> bytes, CommandRequest& outCommand) {
    const mineworld::net::NetMessage* message = tryGetMessage(bytes);
    if (!message || message->payload_type() != mineworld::net::NetMessagePayload::CommandRequest) {
        return false;
    }
    const mineworld::net::CommandRequest* command = message->payload_as_CommandRequest();
    if (!command || (command->arguments() && command->arguments()->size() > kMaxCommandArguments)) {
        return false;
    }

    CommandRequest result;
    result.requestId = command->request_id();
    result.operation = fromWireEnum(command->operation(), CommandOperation::None);
    if (const auto* arguments = command->arguments()) {
        result.arguments.reserve(arguments->size());
        for (const mineworld::net::CommandArgument* argument : *arguments) {
            if (!argument) {
                return false;
            }
            switch (argument->value_type()) {
                case mineworld::net::CommandArgumentValue::StringArgument: {
                    const auto* value = argument->value_as_StringArgument();
                    if (!value || !value->value() || value->value()->size() > kMaxCommandStringBytes) {
                        return false;
                    }
                    result.arguments.emplace_back(value->value()->str());
                    break;
                }
                case mineworld::net::CommandArgumentValue::IntegerArgument: {
                    const auto* value = argument->value_as_IntegerArgument();
                    if (!value) {
                        return false;
                    }
                    result.arguments.emplace_back(value->value());
                    break;
                }
                case mineworld::net::CommandArgumentValue::FloatArgument: {
                    const auto* value = argument->value_as_FloatArgument();
                    if (!value) {
                        return false;
                    }
                    result.arguments.emplace_back(value->value());
                    break;
                }
                case mineworld::net::CommandArgumentValue::BoolArgument: {
                    const auto* value = argument->value_as_BoolArgument();
                    if (!value) {
                        return false;
                    }
                    result.arguments.emplace_back(value->value());
                    break;
                }
                case mineworld::net::CommandArgumentValue::Vec3Argument: {
                    const auto* value = argument->value_as_Vec3Argument();
                    if (!value || !value->value()) {
                        return false;
                    }
                    result.arguments.emplace_back(fromFbVec3(value->value()));
                    break;
                }
                default:
                    return false;
            }
        }
    }
    outCommand = std::move(result);
    return true;
}

std::vector<uint8_t> serializeCommandResponse(const CommandResponse& response) {
    if (response.message.size() > kMaxInputTextBytes || !isValidUtf8(response.message)) return {};
    return finishMessage([&](flatbuffers::FlatBufferBuilder& builder) {
        return mineworld::net::CreateCommandResponse(
            builder,
            response.requestId,
            response.success,
            builder.CreateString(response.message));
    });
}

bool deserializeCommandResponse(std::span<const uint8_t> bytes, CommandResponse& outResponse) {
    const mineworld::net::NetMessage* message = tryGetMessage(bytes);
    if (!message || message->payload_type() != mineworld::net::NetMessagePayload::CommandResponse) {
        return false;
    }
    const mineworld::net::CommandResponse* response = message->payload_as_CommandResponse();
    if (!response || !response->message() || response->message()->size() > kMaxInputTextBytes || !isValidUtf8(response->message()->string_view())) {
        return false;
    }
    outResponse.requestId = response->request_id();
    outResponse.success = response->success();
    outResponse.message = response->message()->str();
    return true;
}

std::vector<uint8_t> serializeChatRequest(std::string_view text) {
    if (trimText(text).empty() || !isSingleLineText(text, kMaxChatTextBytes)) return {};
    return finishMessage([&](flatbuffers::FlatBufferBuilder& builder) {
        return mineworld::net::CreateChatRequest(builder, builder.CreateString(text));
    });
}

bool deserializeChatRequest(std::span<const uint8_t> bytes, std::string& outText) {
    const auto* message = tryGetMessage(bytes);
    const auto* request = message ? message->payload_as_ChatRequest() : nullptr;
    if (!request || !request->text()) return false;
    const auto text = request->text()->string_view();
    if (trimText(text).empty() || !isSingleLineText(text, kMaxChatTextBytes)) return false;
    outText = text;
    return true;
}

std::vector<uint8_t> serializeChatMessage(const ChatMessage& message) {
    if (message.name.empty() || !isValidName(message.name) || trimText(message.text).empty() || !isSingleLineText(message.text, kMaxChatTextBytes)) return {};
    return finishMessage([&](flatbuffers::FlatBufferBuilder& builder) {
        return mineworld::net::CreateChatMessage(builder, builder.CreateString(message.name), builder.CreateString(message.text));
    });
}

bool deserializeChatMessage(std::span<const uint8_t> bytes, ChatMessage& outMessage) {
    const auto* message = tryGetMessage(bytes);
    const auto* chat = message ? message->payload_as_ChatMessage() : nullptr;
    if (!chat || !chat->name() || !chat->text()) return false;
    const auto name = chat->name()->string_view();
    const auto text = chat->text()->string_view();
    if (name.empty() || !isValidName(name) || trimText(text).empty() || !isSingleLineText(text, kMaxChatTextBytes)) return false;
    outMessage = {std::string(name), std::string(text)};
    return true;
}
