#include <gtest/gtest.h>

#include <limits>

#include "chunk/chunk.h"
#include "chunk_test_support.h"
#include "common/text.h"
#include "gameplay/command.h"
#include "net/net_protocol.h"
#include "test_support.h"

namespace {

using namespace test_support;

using Payload = mineworld::net::NetMessagePayload;
std::vector<uint8_t> batchWithCompression(uint8_t compression, uint32_t rawSize) {
    flatbuffers::FlatBufferBuilder builder;
    const auto valid = ChunkCodec::encode(ChunkData{});
    const mineworld::net::IVec3 pos{0, 0, 0};
    const auto blocks = builder.CreateVector(valid.bytes);
    const auto first = mineworld::net::CreateChunkUpsert(builder, &pos, 0, 3, blocks);
    const auto last = mineworld::net::CreateChunkUpsert(builder, &pos, compression, rawSize, blocks);
    const std::vector entries{first, last};
    const auto batch = mineworld::net::CreateChunkUpsertBatch(builder, builder.CreateVector(entries));
    const auto root = mineworld::net::CreateNetMessage(builder, Payload::ChunkUpsertBatch, batch.Union());
    mineworld::net::FinishNetMessageBuffer(builder, root);
    return {builder.GetBufferPointer(), builder.GetBufferPointer() + builder.GetSize()};
}

TEST(ChunkProtocolTest, BatchRoundTripAndLimits) {
    flatbuffers::FlatBufferBuilder builder;
    Chunk chunk({0, 0, 0});
    chunk.applyData(patternedData(false));
    std::vector<NetChunkUpsert> entries;
    for (int i = 0; i < 64; ++i) {
        entries.push_back(NetChunkUpsert{{i, 0, 0}, chunk.getEncodedData()});
    }
    entries.front().data = Chunk({0, 0, 0}).getEncodedData();
    auto bytes = serializeChunkUpsertBatch(entries, builder);
    ASSERT_FALSE(bytes.empty()) << "64-entry batch failed";
    ASSERT_LE(bytes.size(), kMaxChunkBatchBytes) << "64-entry batch failed";
    std::vector<NetDecodedChunkUpsert> decoded;
    ASSERT_TRUE(deserializeChunkUpsertBatch(bytes, decoded)) << "batch round trip failed";
    ASSERT_EQ(decoded.size(), 64) << "batch round trip failed";
    ASSERT_NO_FATAL_FAILURE(sameBlocks(decoded.back().blocks, chunk.getData()));
    ASSERT_EQ(decoded.back().chunkPos.x, 63) << "batch metadata changed";
    ASSERT_FALSE(deserializeChunkUpsertBatch(batchWithCompression(0, 4), decoded)) << "partially published invalid-length batch";
    ASSERT_EQ(decoded.size(), 64) << "partially published invalid-length batch";
    ASSERT_FALSE(deserializeChunkUpsertBatch(std::span(bytes).first(bytes.size() / 2), decoded)) << "accepted truncated FlatBuffer";
    entries.push_back(entries.back());
    ASSERT_TRUE(serializeChunkUpsertBatch(entries, builder).empty()) << "accepted 65-entry batch";
    ASSERT_TRUE((serializeChunkUpsertBatch({}, builder).empty())) << "accepted empty batch";

    auto raw = std::make_shared<EncodedChunkData>();
    const auto noise = patternedData(true);
    noise.serialize(raw->bytes);
    raw->uncompressedSize = static_cast<uint32_t>(raw->bytes.size());
    entries.assign(64, NetChunkUpsert{{0, 0, 0}, raw});
    ASSERT_TRUE(serializeChunkUpsertBatch(entries, builder).empty()) << "accepted batch over 32 KiB";
    while ((bytes = serializeChunkUpsertBatch(entries, builder)).empty()) {
        ASSERT_FALSE(entries.empty()) << "No batch fits within the byte limit";
        entries.pop_back();
    }
    ASSERT_LE(bytes.size(), kMaxChunkBatchBytes) << "byte-boundary batch failed";
    ASSERT_TRUE(deserializeChunkUpsertBatch(bytes, decoded)) << "byte-boundary batch failed";
    entries.push_back(entries.back());
    ASSERT_TRUE(serializeChunkUpsertBatch(entries, builder).empty()) << "boundary plus one was accepted";

    std::vector<NetChunkUnload> unloads(256, NetChunkUnload{{0, 0, 0}});
    std::vector<NetChunkUnload> unloadResult;
    bytes = serializeChunkUnloadBatch(unloads, builder);
    ASSERT_TRUE(deserializeChunkUnloadBatch(bytes, unloadResult)) << "unload round trip failed";
    ASSERT_EQ(unloadResult.size(), 256) << "unload round trip failed";
    unloads.push_back(unloads.back());
    ASSERT_TRUE(serializeChunkUnloadBatch(unloads, builder).empty()) << "accepted 257 unloads";
    ASSERT_FALSE(deserializeChunkUpsertBatch(bytes, decoded)) << "accepted unload as upsert";
    unloads.resize(1);
    unloads[0].chunkPos.y = 99;
    ASSERT_TRUE(serializeChunkUnloadBatch(unloads, builder).empty()) << "accepted out-of-world chunk";
}

TEST(ChunkProtocolTest, UnknownCompressionFallsBackToUncompressedData) {
    for (const uint8_t compression : {static_cast<uint8_t>(ChunkCompression::Count), uint8_t{255}}) {
        SCOPED_TRACE(static_cast<int>(compression));
        std::vector<NetDecodedChunkUpsert> decoded;
        ASSERT_TRUE(deserializeChunkUpsertBatch(batchWithCompression(compression, 3), decoded));
        ASSERT_EQ(decoded.size(), 2u);
        for (const auto& chunk : decoded) {
            EXPECT_EQ(chunk.chunkPos, glm::ivec3(0));
            ASSERT_NO_FATAL_FAILURE(sameBlocks(chunk.blocks, ChunkData{}));
        }
        EXPECT_FALSE(deserializeChunkUpsertBatch(batchWithCompression(compression, 4), decoded));
        ASSERT_EQ(decoded.size(), 2u);
        ASSERT_NO_FATAL_FAILURE(sameBlocks(decoded.back().blocks, ChunkData{}));
    }
}

TEST(InputProtocolTest, AllStateFieldsRoundTrip) {
    const NetClientInput input{{1.0f, 2.0f, 3.0f}, {4.0f, 5.0f, 6.0f}, 0.7f, -0.8f, PlayerMode::Spectator};
    NetClientInput decoded;
    ASSERT_TRUE(deserializeClientInput(serializeClientInput(input), decoded));
    EXPECT_EQ(decoded.position, input.position);
    EXPECT_EQ(decoded.velocity, input.velocity);
    EXPECT_FLOAT_EQ(decoded.yaw, input.yaw);
    EXPECT_FLOAT_EQ(decoded.pitch, input.pitch);
    EXPECT_EQ(decoded.playerMode, input.playerMode);
}

TEST(ActorProtocolTest, EmptyBatchesAreNotMessages) {
    flatbuffers::FlatBufferBuilder builder;
    EXPECT_TRUE(serializeActorUpsertBatch({}, builder).empty());
    EXPECT_TRUE(serializeActorRemoveBatch({}, builder).empty());
}

TEST(ActorProtocolTest, IdNamesAndHelloRoundTrip) {
    flatbuffers::FlatBufferBuilder builder;
    NetActorUpsertBatch snapshot{{{1, ""}, {2, "同名"}, {3, "同名"}}};
    snapshot.actors[0].actorType = ActorType::Robot;
    snapshot.actors[0].velocity = {1.0f, 2.0f, 3.0f};
    snapshot.actors[0].version = 19;
    std::vector<const NetActorState*> actors;
    for (const auto& actor : snapshot.actors) {
        actors.push_back(&actor);
    }
    const auto bytes = serializeActorUpsertBatch(actors, builder);
    ASSERT_FALSE(bytes.empty());
    const auto* wire = mineworld::net::GetNetMessage(bytes.data())->payload_as_ActorUpsertBatch();
    ASSERT_NE(wire, nullptr);
    EXPECT_EQ(wire->actors()->Get(0)->name(), nullptr);
    NetActorUpsertBatch decoded;
    ASSERT_TRUE(deserializeActorUpsertBatch(bytes, decoded));
    ASSERT_EQ(decoded.actors.size(), 3u);
    EXPECT_EQ(decoded.actors[0].id, 1u);
    EXPECT_EQ(decoded.actors[0].version, 19u);
    EXPECT_TRUE(decoded.actors[0].name.empty());
    EXPECT_EQ(decoded.actors[1].name, "同名");
    EXPECT_EQ(decoded.actors[2].name, "同名");
    EXPECT_EQ(decoded.actors[0].velocity, glm::vec3(1.0f, 2.0f, 3.0f));
    snapshot.actors[2].id = 2;
    EXPECT_TRUE(deserializeActorUpsertBatch(serializeActorUpsertBatch(actors, builder), decoded));
    EXPECT_EQ(decoded.actors[2].id, 2u);
    snapshot.actors[0].id = 0;
    EXPECT_TRUE(serializeActorUpsertBatch(actors, builder).empty());
    NetServerHello hello;
    hello.sessionId = 7;
    hello.actorId = std::numeric_limits<ActorId>::max();
    NetServerHello restored;
    ASSERT_TRUE(deserializeServerHello(serializeServerHello(hello), restored));
    EXPECT_EQ(restored.actorId, hello.actorId);
    EXPECT_TRUE(restored.actorName.empty());
    hello.actorId = 0;
    EXPECT_FALSE(deserializeServerHello(serializeServerHello(hello), restored));
}

TEST(NameProtocolTest, RoundTripsMaximumUnicodeNames) {
    for (std::string_view character : {"a", "\xe4\xb8\xad", "\xf0\x9f\x98\x80"}) {
        const auto name = repeated(character, kMaxNameCharacters);
        NetServerHello hello;
        hello.actorId = 1;
        hello.actorName = name;
        NetServerHello decodedHello;
        ASSERT_TRUE(deserializeServerHello(serializeServerHello(hello), decodedHello));
        EXPECT_EQ(decodedHello.actorName, name);

        flatbuffers::FlatBufferBuilder builder;
        const NetActorState actor{1, name};
        const NetActorState* actors[] = {&actor};
        NetActorUpsertBatch decodedSnapshot;
        ASSERT_TRUE(deserializeActorUpsertBatch(serializeActorUpsertBatch(actors, builder), decodedSnapshot));
        ASSERT_EQ(decodedSnapshot.actors.size(), 1u);
        EXPECT_EQ(decodedSnapshot.actors.front().name, name);

        ChatMessage decodedChat;
        ASSERT_TRUE(deserializeChatMessage(serializeChatMessage({name, "hello"}), decodedChat));
        EXPECT_EQ(decodedChat.name, name);
    }
}

TEST(NameProtocolTest, RejectsInvalidNamesOnBothSides) {
    using Payload = mineworld::net::NetMessagePayload;
    const std::string invalidNames[] = {std::string(kMaxNameCharacters + 1, 'a'), repeated("\xe4\xb8\xad", kMaxNameCharacters + 1), "bad\nname", "\xc0\xaf"};
    for (const auto& name : invalidNames) {
        NetServerHello hello;
        hello.actorId = 1;
        hello.actorName = name;
        EXPECT_TRUE(serializeServerHello(hello).empty());
        flatbuffers::FlatBufferBuilder builder;
        const NetActorState actor{1, name};
        const NetActorState* actors[] = {&actor};
        EXPECT_TRUE(serializeActorUpsertBatch(actors, builder).empty());
        EXPECT_TRUE(serializeChatMessage({name, "hello"}).empty());

        builder.Clear();
        const auto wireHello = mineworld::net::CreateServerHello(builder, 7, 1, builder.CreateString(name));
        mineworld::net::FinishNetMessageBuffer(builder, mineworld::net::CreateNetMessage(builder, Payload::ServerHello, wireHello.Union()));
        NetServerHello decodedHello;
        decodedHello.actorName = "unchanged";
        EXPECT_FALSE(deserializeServerHello({builder.GetBufferPointer(), builder.GetSize()}, decodedHello));
        EXPECT_EQ(decodedHello.actorName, "unchanged");

        builder.Clear();
        const auto wireActor = mineworld::net::CreateActorState(builder, 1, builder.CreateString(name), nullptr, nullptr, 0, 0, 0, 0, 1);
        const auto wireSnapshot = mineworld::net::CreateActorUpsertBatch(builder, builder.CreateVector(&wireActor, 1));
        mineworld::net::FinishNetMessageBuffer(builder, mineworld::net::CreateNetMessage(builder, Payload::ActorUpsertBatch, wireSnapshot.Union()));
        NetActorUpsertBatch decodedSnapshot{{{42, "unchanged"}}};
        EXPECT_FALSE(deserializeActorUpsertBatch({builder.GetBufferPointer(), builder.GetSize()}, decodedSnapshot));
        ASSERT_EQ(decodedSnapshot.actors.size(), 1u);
        EXPECT_EQ(decodedSnapshot.actors.front().id, 42u);
        EXPECT_EQ(decodedSnapshot.actors.front().name, "unchanged");

        builder.Clear();
        const auto wireChat = mineworld::net::CreateChatMessage(builder, builder.CreateString(name), builder.CreateString("hello"));
        mineworld::net::FinishNetMessageBuffer(builder, mineworld::net::CreateNetMessage(builder, Payload::ChatMessage, wireChat.Union()));
        ChatMessage decodedChat{"unchanged", "old"};
        EXPECT_FALSE(deserializeChatMessage({builder.GetBufferPointer(), builder.GetSize()}, decodedChat));
        EXPECT_EQ(decodedChat.name, "unchanged");
    }
}

TEST(ChatProtocolTest, RoundTripLimitsAndUnicodeValidation) {
    const std::string text = "Hello \xe4\xb8\x96\xe7\x95\x8c";
    std::string decoded;
    ASSERT_TRUE(deserializeChatRequest(serializeChatRequest(text), decoded));
    EXPECT_EQ(decoded, text);
    ChatMessage chat;
    ASSERT_TRUE(deserializeChatMessage(serializeChatMessage({"Player7", text}), chat));
    EXPECT_EQ(chat.name, "Player7");
    EXPECT_EQ(chat.text, text);
    EXPECT_TRUE(serializeChatRequest(std::string(1025, 'a')).empty());
    EXPECT_TRUE(serializeChatRequest(" \t ").empty());
    EXPECT_TRUE(serializeChatRequest("bad\nline").empty());
    EXPECT_TRUE(serializeChatRequest("bad\x1b").empty());
    EXPECT_TRUE(serializeChatRequest("\xc0\xaf").empty());
    EXPECT_TRUE(serializeChatRequest("\xed\xa0\x80").empty());
    EXPECT_TRUE(serializeChatRequest("\xf4\x90\x80\x80").empty());
    EXPECT_TRUE(serializeChatMessage({std::string(65, 'a'), text}).empty());
    const auto bytes = serializeChatMessage({"Player7", text});
    EXPECT_FALSE(deserializeChatMessage(std::span(bytes).first(bytes.size() / 2), chat));
    EXPECT_FALSE(deserializeChatRequest(bytes, decoded));
    flatbuffers::FlatBufferBuilder builder;
    const auto request = mineworld::net::CreateChatRequest(builder, builder.CreateString(std::string(1025, 'a')));
    const auto message = mineworld::net::CreateNetMessage(builder, mineworld::net::NetMessagePayload::ChatRequest, request.Union());
    mineworld::net::FinishNetMessageBuffer(builder, message);
    EXPECT_FALSE(deserializeChatRequest({builder.GetBufferPointer(), builder.GetSize()}, decoded));
    EXPECT_EQ(decoded, text);
}

TEST(ChatProtocolTest, RejectsMissingTextAndName) {
    using namespace mineworld::net;
    flatbuffers::FlatBufferBuilder builder;
    const auto request = CreateChatRequest(builder);
    FinishNetMessageBuffer(builder, CreateNetMessage(builder, NetMessagePayload::ChatRequest, request.Union()));
    const std::span requestBytes(builder.GetBufferPointer(), builder.GetSize());
    EXPECT_EQ(getPacketType(requestBytes), NetMessagePayload::ChatRequest);
    std::string text = "unchanged";
    EXPECT_FALSE(deserializeChatRequest(requestBytes, text));
    EXPECT_EQ(text, "unchanged");

    for (bool includeName : {false, true}) {
        builder.Clear();
        const auto presentField = builder.CreateString("Present");
        const auto missingField = flatbuffers::Offset<flatbuffers::String>{};
        const auto chat = CreateChatMessage(builder, includeName ? presentField : missingField, includeName ? missingField : presentField);
        FinishNetMessageBuffer(builder, CreateNetMessage(builder, NetMessagePayload::ChatMessage, chat.Union()));
        const std::span bytes(builder.GetBufferPointer(), builder.GetSize());
        EXPECT_EQ(getPacketType(bytes), NetMessagePayload::ChatMessage);
        ::ChatMessage decoded{"old name", "old text"};
        EXPECT_FALSE(deserializeChatMessage(bytes, decoded));
        EXPECT_EQ(decoded.name, "old name");
        EXPECT_EQ(decoded.text, "old text");
    }
}

TEST(CommandProtocolTest, RejectsMissingResponseMessage) {
    using namespace mineworld::net;
    flatbuffers::FlatBufferBuilder builder;
    const auto response = CreateCommandResponse(builder, 42, true);
    FinishNetMessageBuffer(builder, CreateNetMessage(builder, NetMessagePayload::CommandResponse, response.Union()));
    const std::span bytes(builder.GetBufferPointer(), builder.GetSize());
    EXPECT_EQ(getPacketType(bytes), NetMessagePayload::CommandResponse);
    ::CommandResponse decoded{7, false, "unchanged"};
    EXPECT_FALSE(deserializeCommandResponse(bytes, decoded));
    EXPECT_EQ(decoded.requestId, 7u);
    EXPECT_FALSE(decoded.success);
    EXPECT_EQ(decoded.message, "unchanged");
}

TEST(CommandProtocolTest, ResponseSuccessMessageAndTypedRequestRoundTrip) {
    for (bool success : {true, false}) {
        CommandResponse response;
        ASSERT_TRUE(deserializeCommandResponse(serializeCommandResponse({42, success, "Result\nMore detail"}), response));
        EXPECT_EQ(response.requestId, 42u);
        EXPECT_EQ(response.success, success);
        EXPECT_EQ(response.message, "Result\nMore detail");
    }
    auto parsed = parseCommandLine("create_robot 260");
    ASSERT_TRUE(parsed.command);
    CommandRequest request;
    ASSERT_TRUE(deserializeCommandRequest(serializeCommandRequest(*parsed.command), request));
    EXPECT_TRUE(validateCommand(request).empty());
    EXPECT_EQ(request.operation, CommandOperation::CreateRobot);
    ASSERT_EQ(request.arguments.size(), 1u);
    EXPECT_EQ(std::get<int64_t>(request.arguments[0]), 260);
}

TEST(BlockProtocolTest, RoundTripAndMalformedUpdates) {
    NetBlockEdit request{{-17, 2, 31}, BlockEditAction::Place, {BlockType::Wood, BlockOrientation::East}};
    NetBlockEdit decoded;
    ASSERT_TRUE(deserializeBlockEdit(serializeBlockEdit(request), decoded));
    EXPECT_EQ(decoded.blockPos, request.blockPos);
    EXPECT_EQ(decoded.action, request.action);
    EXPECT_EQ(decoded.block, request.block);
    NetBlockUpdate update{request.blockPos, request.block}, result;
    const auto packet = serializeBlockUpdate(update);
    ASSERT_TRUE(deserializeBlockUpdate(packet, result));
    EXPECT_EQ(result.blockPos, update.blockPos);
    EXPECT_EQ(result.block, update.block);
    EXPECT_FALSE(deserializeBlockEdit(packet, decoded));
    EXPECT_FALSE(deserializeBlockUpdate(std::span(packet).first(packet.size() / 2), result));
    update.block.type = BlockType::Count;
    EXPECT_TRUE(serializeBlockUpdate(update).empty());
    flatbuffers::FlatBufferBuilder builder;
    const mineworld::net::IVec3 pos{0, 0, 0};
    const auto invalid = mineworld::net::CreateBlockUpdate(builder, &pos, 0xffff);
    const auto root = mineworld::net::CreateNetMessage(builder, Payload::BlockUpdate, invalid.Union());
    mineworld::net::FinishNetMessageBuffer(builder, root);
    EXPECT_FALSE(deserializeBlockUpdate({builder.GetBufferPointer(), builder.GetSize()}, result));
}

TEST(BlockProtocolTest, UnknownActionFallsBackToBreak) {
    for (const uint8_t action : {static_cast<uint8_t>(BlockEditAction::Count), uint8_t{255}}) {
        SCOPED_TRACE(static_cast<int>(action));
        const NetBlockEdit request{{-17, 2, 31}, BlockEditAction::Place, {BlockType::Wood, BlockOrientation::East}};
        flatbuffers::FlatBufferBuilder builder;
        const mineworld::net::IVec3 pos{request.blockPos.x, request.blockPos.y, request.blockPos.z};
        const auto edit = mineworld::net::CreateBlockEdit(builder, &pos, action, packBlock(request.block));
        const auto root = mineworld::net::CreateNetMessage(builder, Payload::BlockEdit, edit.Union());
        mineworld::net::FinishNetMessageBuffer(builder, root);
        NetBlockEdit decoded;
        ASSERT_TRUE(deserializeBlockEdit({builder.GetBufferPointer(), builder.GetSize()}, decoded));
        EXPECT_EQ(decoded.blockPos, request.blockPos);
        EXPECT_EQ(decoded.action, BlockEditAction::Break);
        EXPECT_EQ(decoded.block, request.block);
    }
}

TEST(ActorProtocolTest, BatchLimitsRemovalsAndMalformedMessagesAreAtomic) {
    flatbuffers::FlatBufferBuilder builder;
    std::vector<NetActorState> states(kMaxActorUpsertsPerBatch + 1);
    std::vector<const NetActorState*> pointers;
    for (size_t i = 0; i < states.size(); ++i) {
        states[i] = {i + 1, repeated("\xf0\x9f\x98\x80", kMaxNameCharacters), {1, 2, 3}, {4, 5, 6}, 30.0f, 15.0f, ActorType::Robot, PlayerMode::Creative, std::numeric_limits<uint64_t>::max()};
        pointers.push_back(&states[i]);
    }
    EXPECT_TRUE(serializeActorUpsertBatch(pointers, builder).empty());
    pointers.pop_back();
    auto bytes = serializeActorUpsertBatch(pointers, builder);
    ASSERT_FALSE(bytes.empty());
    NetActorUpsertBatch decoded;
    ASSERT_TRUE(deserializeActorUpsertBatch(bytes, decoded));
    ASSERT_EQ(decoded.actors.size(), kMaxActorUpsertsPerBatch);
    EXPECT_EQ(decoded.actors.back().name, states[kMaxActorUpsertsPerBatch - 1].name);
    EXPECT_EQ(decoded.actors.back().version, std::numeric_limits<uint64_t>::max());
    EXPECT_EQ(decoded.actors.back().position, glm::vec3(1, 2, 3));
    EXPECT_EQ(decoded.actors.back().velocity, glm::vec3(4, 5, 6));
    EXPECT_FALSE(deserializeActorUpsertBatch(std::span(bytes).first(bytes.size() / 2), decoded));
    EXPECT_EQ(decoded.actors.size(), kMaxActorUpsertsPerBatch);
    states.front().version = 0;
    EXPECT_TRUE(serializeActorUpsertBatch(pointers, builder).empty());
    builder.Clear();
    const auto invalid = mineworld::net::CreateActorState(builder, 1);
    const auto part = mineworld::net::CreateActorUpsertBatch(builder, builder.CreateVector(&invalid, 1));
    mineworld::net::FinishNetMessageBuffer(builder, mineworld::net::CreateNetMessage(builder, Payload::ActorUpsertBatch, part.Union()));
    EXPECT_FALSE(deserializeActorUpsertBatch({builder.GetBufferPointer(), builder.GetSize()}, decoded));
    EXPECT_EQ(decoded.actors.size(), kMaxActorUpsertsPerBatch);
    std::vector<ActorId> ids(kMaxActorRemovesPerBatch, std::numeric_limits<ActorId>::max());
    bytes = serializeActorRemoveBatch(ids, builder);
    NetActorRemoveBatch removed;
    ASSERT_TRUE(deserializeActorRemoveBatch(bytes, removed));
    EXPECT_EQ(removed.actorIds, ids);
    EXPECT_FALSE(deserializeActorUpsertBatch(bytes, decoded));
    ids.push_back(1);
    EXPECT_TRUE(serializeActorRemoveBatch(ids, builder).empty());
    builder.Clear();
    const auto tooMany = mineworld::net::CreateActorRemoveBatch(builder, builder.CreateVector(ids));
    mineworld::net::FinishNetMessageBuffer(builder, mineworld::net::CreateNetMessage(builder, Payload::ActorRemoveBatch, tooMany.Union()));
    EXPECT_FALSE(deserializeActorRemoveBatch({builder.GetBufferPointer(), builder.GetSize()}, removed));
    EXPECT_EQ(removed.actorIds.size(), kMaxActorRemovesPerBatch);
    ids.resize(1);
    ids[0] = 0;
    EXPECT_TRUE(serializeActorRemoveBatch(ids, builder).empty());
}

}  // namespace
