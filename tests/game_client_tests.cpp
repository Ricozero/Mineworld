#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <memory>
#include <vector>

#include "client/game_client.h"
#include "common/profiler.h"
#include "game_test_support.h"
#include "server/game_server.h"

namespace {

using namespace test_support;

class FakeClient final : public INetClient {
public:
    void connect(const Endpoint&) override { connected_ = true; }
    bool isConnected() const override { return connected_; }
    bool send(std::span<const uint8_t> packet) override {
        if (!connected_ || getPacketType(packet) == rejectedType) {
            lastRejected.assign(packet.begin(), packet.end());
            return false;
        }
        sent.emplace_back(packet.begin(), packet.end());
        return true;
    }
    void flush() override {}
    void pump() override {}
    bool popEvent(NetEvent& event) override {
        if (events_.empty()) return false;
        event = std::move(events_.front());
        events_.pop_front();
        return true;
    }
    void close() override { connected_ = false; }
    void receive(std::vector<uint8_t> bytes) {
        events_.push_back(NetEvent{NetEventType::Packet, 0, std::move(bytes)});
    }

    std::vector<std::vector<uint8_t>> sent;
    std::vector<uint8_t> lastRejected;
    Payload rejectedType = Payload::NONE;

private:
    bool connected_ = true;
    std::deque<NetEvent> events_;
};

class GameClientNetworkTest : public GameTest {
protected:
    void SetUp() override {
        ASSERT_NO_FATAL_FAILURE(GameTest::SetUp());
        auto transport = std::make_unique<FakeClient>();
        clientWire_ = transport.get();
        client_ = std::make_unique<GameClient>(nullptr, std::move(transport));
        auto system = std::make_unique<ActorManagerProbe>();
        clientProbe_ = system.get();
        client_->registerSystem(std::move(system));
    }

    void beginSession(const NetServerHello& hello) {
        client_->update(0.0f);
        ASSERT_EQ(client_->state(), GameClient::State::Awaiting) << "client did not send hello";
        clientWire_->receive(serializeServerHello(hello));
        client_->update(0.0f);
        ASSERT_EQ(client_->state(), GameClient::State::Loading) << "client did not enter loading";
    }

    void loadCoreChunks(const NetServerHello& hello) {
        std::vector<NetChunkUpsert> chunks;
        for (const auto pos : hello.coreChunks) {
            chunks.push_back({pos, Chunk(pos).getEncodedData()});
        }
        clientWire_->receive(serializeChunkUpsertBatch(chunks, builder_));
        client_->update(0.0f);
        ASSERT_TRUE(client_->isSessionReady()) << "client did not finish core terrain loading";
        client_->update(0.0f);
        ASSERT_NE(clientProbe_->actorManager, nullptr) << "client systems did not run";
    }

    void receiveUpserts(NetActorUpsertBatch batch) {
        std::vector<const NetActorState*> actors;
        for (auto& actor : batch.actors) {
            actor.version = nextActorVersion_++;
            actors.push_back(&actor);
        }
        for (size_t begin = 0; begin < actors.size(); begin += kMaxActorUpsertsPerBatch) {
            const auto part = std::span(actors).subspan(begin, std::min(kMaxActorUpsertsPerBatch, actors.size() - begin));
            clientWire_->receive(serializeActorUpsertBatch(part, builder_));
        }
        client_->update(0.0f);
    }

    void receiveRemoves(std::vector<ActorId> ids) {
        for (size_t begin = 0; begin < ids.size(); begin += kMaxActorRemovesPerBatch) {
            const auto part = std::span(ids).subspan(begin, std::min(kMaxActorRemovesPerBatch, ids.size() - begin));
            clientWire_->receive(serializeActorRemoveBatch(part, builder_));
        }
        client_->update(0.0f);
    }

    void beginInputSession() {
        NetServerHello hello;
        hello.sessionId = 7;
        hello.actorId = 1;
        hello.position = {2.5f, 1.0f, 2.5f};
        hello.coreChunks = {{0, 0, 0}};
        ASSERT_NO_FATAL_FAILURE(beginSession(hello));
        ASSERT_NO_FATAL_FAILURE(loadCoreChunks(hello));
        client_->update(0.05f);
        clientWire_->sent.clear();
    }

    std::vector<NetClientInput> sentInputs() const {
        std::vector<NetClientInput> inputs;
        for (const auto& packet : clientWire_->sent) {
            NetClientInput input;
            if (deserializeClientInput(packet, input)) inputs.push_back(input);
        }
        return inputs;
    }

    std::unique_ptr<GameClient> client_;
    uint64_t nextActorVersion_ = 1;
    FakeClient* clientWire_ = nullptr;
    ActorManagerProbe* clientProbe_ = nullptr;
    flatbuffers::FlatBufferBuilder builder_;
};

TEST_F(GameClientNetworkTest, HeadlessWaitsForAllCoreDataThenSendsInputAndDisconnect) {
    NetServerHello hello;
    hello.sessionId = 7;
    hello.actorId = 1;
    hello.position = {1.0f, 2.0f, 3.0f};
    hello.coreChunks = {{0, 0, 0}, {1, 0, 0}};
    hello.playerMode = PlayerMode::Spectator;
    ASSERT_NO_FATAL_FAILURE(beginSession(hello));
    ASSERT_EQ(clientWire_->sent.size(), 1u);
    EXPECT_EQ(getPacketType(clientWire_->sent.front()), Payload::ClientHello);

    Chunk first(hello.coreChunks.front());
    first.applyData(ChunkData{BlockType::Stone});
    const std::vector<NetChunkUpsert> partial{{hello.coreChunks.front(), first.getEncodedData()}};
    clientWire_->receive(serializeChunkUpsertBatch(partial, builder_));
    client_->update(0.0f);
    EXPECT_EQ(client_->state(), GameClient::State::Loading);
    EXPECT_EQ(clientWire_->sent.size(), 1u);

    const std::vector<NetChunkUpsert> remaining{{hello.coreChunks.back(), Chunk(hello.coreChunks.back()).getEncodedData()}};
    clientWire_->receive(serializeChunkUpsertBatch(remaining, builder_));
    client_->update(0.0f);
    ASSERT_TRUE(client_->isSessionReady());
    EXPECT_EQ(getPacketType(clientWire_->sent.back()), Payload::ClientReady);

    client_->update(0.049f);
    EXPECT_TRUE(sentInputs().empty());
    EXPECT_EQ(getPacketType(clientWire_->sent.back()), Payload::ClientReady);
    client_->update(0.002f);
    NetClientInput input;
    ASSERT_TRUE(deserializeClientInput(clientWire_->sent.back(), input));
    EXPECT_EQ(input.position, hello.position);
    EXPECT_EQ(input.playerMode, hello.playerMode);
    ASSERT_NE(clientProbe_->chunkMap, nullptr);
    EXPECT_EQ(clientProbe_->chunkMap->getBlock({0, 0, 0}).type, BlockType::Stone);

    client_->disconnect();
    EXPECT_EQ(client_->state(), GameClient::State::Disconnecting);
    EXPECT_EQ(getPacketType(clientWire_->sent.back()), Payload::ClientDisconnect);
}

TEST_F(GameClientNetworkTest, InputRateUsesLatestStateAtTwoThousandFramesPerSecond) {
    ASSERT_NO_FATAL_FAILURE(beginInputSession());
    auto& registry = clientProbe_->actorManager->registry();
    auto& transform = registry.get<TransformComponent>(clientProbe_->actorManager->getEntity(1));
    double peakUpdateMs = 0.0;
    const auto start = std::chrono::steady_clock::now();
    for (int frame = 1; frame <= 2000; ++frame) {
        transform.position.x = 2.5f + frame * 0.001f;
        const auto updateStart = std::chrono::steady_clock::now();
        client_->update(0.0005f);
        peakUpdateMs = std::max(peakUpdateMs, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - updateStart).count());
    }
    RecordProperty("update_total_ms", std::to_string(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count()));
    RecordProperty("update_peak_ms", std::to_string(peakUpdateMs));
    const auto inputs = sentInputs();
    ASSERT_EQ(inputs.size(), 20u);
    for (size_t i = 0; i < inputs.size(); ++i) {
        EXPECT_FLOAT_EQ(inputs[i].position.x, 2.5f + (i + 1) * 0.1f);
    }
    EXPECT_EQ(inputs.back().position, transform.position);
}

TEST_F(GameClientNetworkTest, UnchangedInputDoesNotSendUntilStateChanges) {
    ASSERT_NO_FATAL_FAILURE(beginInputSession());
    for (int tick = 0; tick < 200; ++tick) client_->update(0.025f);
    EXPECT_FALSE(client_->hasFailed());
    EXPECT_TRUE(sentInputs().empty());
    EXPECT_EQ(std::count_if(clientWire_->sent.begin(), clientWire_->sent.end(), [](const auto& packet) {
                  return getPacketType(packet) == Payload::KeepAlive;
              }),
              5);
    auto& transform = clientProbe_->actorManager->registry().get<TransformComponent>(clientProbe_->actorManager->getEntity(1));
    transform.position.x += 0.1f;
    client_->update(0.05f);
    const auto inputs = sentInputs();
    ASSERT_EQ(inputs.size(), 1u);
    EXPECT_EQ(inputs[0].position, transform.position);
    for (int tick = 0; tick < 100; ++tick) client_->update(0.025f);
    EXPECT_EQ(sentInputs().size(), 1u);
}

TEST_F(GameClientNetworkTest, InputDetectsEveryReplicatedStateField) {
    ASSERT_NO_FATAL_FAILURE(beginInputSession());
    auto& registry = clientProbe_->actorManager->registry();
    const auto local = clientProbe_->actorManager->getEntity(1);
    auto& transform = registry.get<TransformComponent>(local);
    transform.position.y += 0.001f;
    client_->update(0.05f);
    registry.get<PhysicsComponent>(local).velocity.z = 0.001f;
    client_->update(0.05f);
    transform.rotation.y = 0.001f;
    client_->update(0.05f);
    transform.rotation.x = 0.001f;
    client_->update(0.05f);
    registry.get<ControllerInputComponent>(local).playerMode = PlayerMode::Creative;
    client_->update(0.05f);
    const auto inputs = sentInputs();
    ASSERT_EQ(inputs.size(), 5u);
    EXPECT_EQ(inputs[0].position, transform.position);
    EXPECT_EQ(inputs[1].velocity, glm::vec3(0.0f, 0.0f, 0.001f));
    EXPECT_FLOAT_EQ(inputs[2].yaw, 0.001f);
    EXPECT_FLOAT_EQ(inputs[3].pitch, 0.001f);
    EXPECT_EQ(inputs[4].playerMode, PlayerMode::Creative);
    client_->update(0.05f);
    EXPECT_EQ(sentInputs().size(), 5u);
}

TEST_F(GameClientNetworkTest, LongFrameDiscardsMissedInputPeriods) {
    ASSERT_NO_FATAL_FAILURE(beginInputSession());
    auto& transform = clientProbe_->actorManager->registry().get<TransformComponent>(clientProbe_->actorManager->getEntity(1));
    transform.position.x = 3.0f;
    client_->update(1.23f);
    auto inputs = sentInputs();
    ASSERT_EQ(inputs.size(), 1u);
    EXPECT_FLOAT_EQ(inputs[0].position.x, 3.0f);
    transform.position.x = 4.0f;
    client_->update(0.0f);
    client_->update(0.001f);
    EXPECT_EQ(sentInputs().size(), 1u);
    client_->update(0.02f);
    inputs = sentInputs();
    ASSERT_EQ(inputs.size(), 2u);
    EXPECT_FLOAT_EQ(inputs[1].position.x, 4.0f);
}

TEST_F(GameClientNetworkTest, FailedInitialInputRetriesLatestState) {
    clientWire_->rejectedType = Payload::ClientInput;
    ASSERT_NO_FATAL_FAILURE(beginInputSession());
    NetClientInput rejected;
    ASSERT_TRUE(deserializeClientInput(clientWire_->lastRejected, rejected));
    EXPECT_FLOAT_EQ(rejected.position.x, 2.5f);
    clientWire_->rejectedType = Payload::NONE;
    auto& transform = clientProbe_->actorManager->registry().get<TransformComponent>(clientProbe_->actorManager->getEntity(1));
    transform.position.x = 3.0f;
    client_->update(0.049f);
    EXPECT_TRUE(sentInputs().empty());
    transform.position.x = 4.0f;
    client_->update(0.002f);
    const auto inputs = sentInputs();
    ASSERT_EQ(inputs.size(), 1u);
    EXPECT_FLOAT_EQ(inputs[0].position.x, 4.0f);
}

TEST_F(GameClientNetworkTest, FailedInputDoesNotCommitStateOrReplayOldState) {
    ASSERT_NO_FATAL_FAILURE(beginInputSession());
    auto& transform = clientProbe_->actorManager->registry().get<TransformComponent>(clientProbe_->actorManager->getEntity(1));
    transform.position.x = 3.0f;
    clientWire_->rejectedType = Payload::ClientInput;
    client_->update(0.05f);
    NetClientInput rejected;
    ASSERT_TRUE(deserializeClientInput(clientWire_->lastRejected, rejected));
    EXPECT_FLOAT_EQ(rejected.position.x, 3.0f);
    EXPECT_TRUE(sentInputs().empty());
    clientWire_->rejectedType = Payload::NONE;
    transform.position.x = 4.0f;
    client_->update(0.001f);
    EXPECT_TRUE(sentInputs().empty());
    client_->update(0.05f);
    const auto inputs = sentInputs();
    ASSERT_EQ(inputs.size(), 1u);
    EXPECT_FLOAT_EQ(inputs[0].position.x, 4.0f);
    client_->update(0.05f);
    EXPECT_EQ(sentInputs().size(), 1u);
}

TEST_F(GameClientNetworkTest, DisconnectedClientDoesNotSendInput) {
    ASSERT_NO_FATAL_FAILURE(beginInputSession());
    auto& transform = clientProbe_->actorManager->registry().get<TransformComponent>(clientProbe_->actorManager->getEntity(1));
    transform.position.x += 0.01f;
    client_->disconnect();
    clientWire_->sent.clear();
    client_->update(1.0f);
    EXPECT_TRUE(sentInputs().empty());
}

TEST_F(GameClientNetworkTest, HeadlessConnectionTimeoutClosesTransport) {
    clientWire_->rejectedType = Payload::ClientHello;
    client_->update(1.0f);
    EXPECT_EQ(client_->state(), GameClient::State::Connecting);
    EXPECT_TRUE(clientWire_->sent.empty());
    clientWire_->rejectedType = Payload::NONE;
    client_->update(0.0f);
    ASSERT_EQ(client_->state(), GameClient::State::Awaiting);
    ASSERT_EQ(clientWire_->sent.size(), 1u);
    EXPECT_EQ(getPacketType(clientWire_->sent.front()), Payload::ClientHello);
    client_->update(10.0f);
    EXPECT_TRUE(client_->hasFailed());
    EXPECT_FALSE(clientWire_->isConnected());
    EXPECT_EQ(client_->statusText(), "Connection timed out");
}

TEST_F(GameClientNetworkTest, RenameUnnamedActorsRemovalAndReentry) {
    constexpr entt::entity kNullEntity = entt::null;
    NetServerHello hello;
    hello.sessionId = 7;
    hello.actorId = 1;
    hello.actorName = "local";
    hello.position = {1.0f, 2.0f, 3.0f};
    hello.coreChunks = {{0, 0, 0}};
    ASSERT_NO_FATAL_FAILURE(beginSession(hello));
    NetActorUpsertBatch snapshot{{{1, "renamed local"}, {2, "same"}, {3, "same"}, {4, ""}}};
    for (auto& actor : snapshot.actors) actor.actorType = ActorType::Robot;
    snapshot.actors[0].actorType = ActorType::Player;
    receiveUpserts(snapshot);
    EXPECT_EQ(client_->state(), GameClient::State::Loading);
    ASSERT_NO_FATAL_FAILURE(loadCoreChunks(hello));
    auto& actorManager = *clientProbe_->actorManager;
    const auto local = actorManager.getEntity(1);
    const auto localEffect = actorManager.createActor(99, {});
    const auto remote = actorManager.getEntity(2);
    ASSERT_NE(remote, kNullEntity);
    EXPECT_EQ(actorManager.registry().get<TransformComponent>(local).position, glm::vec3(1.0f, 2.0f, 3.0f));
    EXPECT_EQ(actorManager.registry().get<NameComponent>(local).name, "renamed local");
    EXPECT_TRUE(actorManager.registry().all_of<RandomMovementComponent>(remote));
    EXPECT_EQ(actorManager.registry().get<InterpolationComponent>(remote).samples.size(), 1u);
    EXPECT_FALSE(actorManager.registry().all_of<InterpolationComponent>(local));
    EXPECT_FALSE(actorManager.registry().all_of<NameComponent>(actorManager.getEntity(4)));
    snapshot.actors = {{2, "new name", {16.0f, 0.0f, 0.0f}}, {4, ""}};
    snapshot.actors[0].actorType = ActorType::Robot;
    receiveUpserts(snapshot);
    EXPECT_EQ(actorManager.getEntity(2), remote);
    EXPECT_EQ(actorManager.registry().get<NameComponent>(remote).name, "new name");
    EXPECT_EQ(actorManager.registry().get<InterpolationComponent>(remote).samples.size(), 1u);
    EXPECT_NE(actorManager.getEntity(3), kNullEntity);
    receiveRemoves({3});
    EXPECT_EQ(actorManager.getEntity(3), kNullEntity);
    EXPECT_TRUE(actorManager.registry().valid(local));
    EXPECT_TRUE(actorManager.registry().valid(localEffect));
    receiveUpserts(snapshot);
    EXPECT_EQ(actorManager.getEntity(2), remote);
    EXPECT_EQ(actorManager.registry().get<InterpolationComponent>(remote).samples.size(), 1u);
    NetActorUpsertBatch unnamed{{{2, ""}}};
    unnamed.actors[0].actorType = ActorType::Robot;
    receiveUpserts(unnamed);
    EXPECT_FALSE(actorManager.registry().all_of<NameComponent>(remote));
    receiveUpserts(NetActorUpsertBatch{});
    EXPECT_NE(actorManager.getEntity(2), kNullEntity);
    receiveRemoves({2});
    EXPECT_EQ(actorManager.getEntity(2), kNullEntity);
    receiveUpserts(NetActorUpsertBatch{{{2, "back"}}});
    EXPECT_NE(actorManager.getEntity(2), kNullEntity);
    EXPECT_EQ(actorManager.registry().get<InterpolationComponent>(actorManager.getEntity(2)).samples.size(), 1u);
    client_->disconnect();
    receiveRemoves({2});
    EXPECT_EQ(client_->state(), GameClient::State::Disconnecting);
    EXPECT_NE(actorManager.getEntity(2), kNullEntity);
}

class ActorBatchMembershipTest : public GameClientNetworkTest, public testing::WithParamInterface<size_t> {};

TEST_P(ActorBatchMembershipTest, ExplicitRemovalAndReentryPreserveLocalEntities) {
    ASSERT_NO_FATAL_FAILURE(beginInputSession());
    auto& actorManager = *clientProbe_->actorManager;
    auto& registry = actorManager.registry();
    const auto local = actorManager.getEntity(1);
    const auto localEffect = actorManager.createActor(99, {});
    registry.emplace<InterpolationComponent>(local);
    constexpr ActorId kFirstRemoteId = ActorId{1} << 48;
    NetActorUpsertBatch full;
    for (size_t i = 0; i < GetParam(); ++i) full.actors.push_back({kFirstRemoteId + i, ""});
    receiveUpserts(full);
    NetActorUpsertBatch changed;
    std::vector<ActorId> removed;
    for (size_t i = 0; i < full.actors.size(); ++i) {
        if (i % 2) changed.actors.push_back(full.actors[i]);
        else removed.push_back(full.actors[i].id);
    }
    constexpr size_t kNewActors = 17;
    for (size_t i = 0; i < kNewActors; ++i) changed.actors.push_back({kFirstRemoteId + GetParam() + i, ""});
    receiveUpserts(changed);
    for (const auto& actor : full.actors) ASSERT_NE(actorManager.getEntity(actor.id), entt::entity(entt::null));
    receiveRemoves(removed);
    for (size_t i = 0; i < full.actors.size(); ++i) EXPECT_EQ(actorManager.getEntity(full.actors[i].id) != entt::null, i % 2 != 0);
    receiveUpserts(changed);
    std::vector<ActorId> remaining{1};
    for (const auto& actor : changed.actors) remaining.push_back(actor.id);
    receiveRemoves(remaining);
    for (const auto& actor : changed.actors) EXPECT_EQ(actorManager.getEntity(actor.id), entt::entity(entt::null));
    EXPECT_TRUE(registry.valid(local));
    EXPECT_TRUE(registry.valid(localEffect));
    EXPECT_TRUE(registry.all_of<InterpolationComponent>(local));
    receiveUpserts(full);
    for (const auto& actor : full.actors) {
        const auto entity = actorManager.getEntity(actor.id);
        ASSERT_NE(entity, entt::entity(entt::null));
        EXPECT_EQ(registry.get<InterpolationComponent>(entity).samples.size(), 1u);
    }
}

INSTANTIATE_TEST_SUITE_P(ActorBatchSizes, ActorBatchMembershipTest, testing::Values(size_t{0}, size_t{1}, size_t{127}, size_t{128}, size_t{129}, size_t{1023}, size_t{1024}, size_t{1025}, size_t{4097}));

TEST_F(GameClientNetworkTest, LargeActorBatchesRetainRemoveAndReenter) {
    ASSERT_NO_FATAL_FAILURE(beginInputSession());
    constexpr size_t kActorCount = 10'000;
    constexpr int kRounds = 16;
    std::vector<NetActorState> full;
    std::vector<ActorId> ids;
    for (size_t i = 0; i < kActorCount; ++i) {
        full.push_back({1000 + i, ""});
        ids.push_back(1000 + i);
    }
    std::vector<const NetActorState*> actors;
    for (const auto& actor : full) actors.push_back(&actor);
    std::vector<std::vector<uint8_t>> upserts, removes;
    for (size_t i = 0; i < actors.size(); i += kMaxActorUpsertsPerBatch) {
        upserts.push_back(serializeActorUpsertBatch(std::span(actors).subspan(i, std::min(kMaxActorUpsertsPerBatch, actors.size() - i)), builder_));
    }
    for (size_t i = 0; i < ids.size(); i += kMaxActorRemovesPerBatch) {
        removes.push_back(serializeActorRemoveBatch(std::span(ids).subspan(i, std::min(kMaxActorRemovesPerBatch, ids.size() - i)), builder_));
    }
    auto& actorManager = *clientProbe_->actorManager;
    const auto enqueue = [&](const auto& packets) { for (const auto& packet : packets) clientWire_->receive(packet); };
    const auto measure = [&](const char* scenario, const auto& before, const auto& packets, bool populated) {
        double totalMs = 0, peakMs = 0, applyTotalMs = 0, applyPeakMs = 0;
        auto& profiler = profiling::Profiler::instance();
        for (int round = 0; round < kRounds; ++round) {
            enqueue(before);
            client_->update(0.0f);
            enqueue(packets);
            profiler.finishFrame(0.0);
            const auto start = std::chrono::steady_clock::now();
            client_->update(0.0f);
            const double elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            totalMs += elapsed;
            peakMs = std::max(peakMs, elapsed);
            const auto snapshot = profiler.snapshot();
            double applyMs = 0;
            for (const auto& scope : snapshot.scopes) {
                if (scope.name == "Client.ApplyActorUpserts" || scope.name == "Client.ApplyActorRemoves") applyMs += scope.curMs;
            }
            applyTotalMs += applyMs;
            applyPeakMs = std::max(applyPeakMs, applyMs);
            for (const auto id : ids) ASSERT_EQ(actorManager.getEntity(id) != entt::null, populated);
            EXPECT_NE(actorManager.getEntity(1), entt::entity(entt::null));
        }
        RecordProperty(std::string(scenario) + "_update_total_ms", std::to_string(totalMs));
        RecordProperty(std::string(scenario) + "_update_peak_ms", std::to_string(peakMs));
        RecordProperty(std::string(scenario) + "_apply_total_ms", std::to_string(applyTotalMs));
        RecordProperty(std::string(scenario) + "_apply_peak_ms", std::to_string(applyPeakMs));
    };
    ASSERT_NO_FATAL_FAILURE(measure("retain", upserts, upserts, true));
    ASSERT_NO_FATAL_FAILURE(measure("remove", upserts, removes, false));
    ASSERT_NO_FATAL_FAILURE(measure("reenter", removes, upserts, true));
}

TEST_F(GameClientNetworkTest, ActorInterestIndependentOfTerrainAndCoreChunks) {
    auto& config = AppConfig::instance();
    config.actorViewRadius = 40.0f;
    auto transport = std::make_unique<FakeServer>();
    auto* wire = transport.get();
    wire->rejectedType = Payload::ChunkUpsertBatch;
    GameServer server(std::move(transport));
    auto system = std::make_unique<ActorManagerProbe>();
    auto* probe = system.get();
    server.registerSystem(std::move(system));
    ASSERT_NO_FATAL_FAILURE(loadSpawnChunks(server));
    wire->connect(1);
    server.update(0.1f);
    NetServerHello hello;
    for (const auto& packet : wire->sent) deserializeServerHello(packet.payload, hello);
    ASSERT_NE(hello.actorId, 0u);
    ASSERT_NE(probe->actorManager, nullptr);
    const glm::vec3 origin = hello.position;
    probe->actorManager->createActor(100, origin + glm::vec3(40.0f, 0.0f, 0.0f));
    probe->actorManager->createActor(101, origin + glm::vec3(-40.0f, 0.0f, 0.0f));
    probe->actorManager->createActor(102, origin + glm::vec3(0.0f, 40.0f, 0.0f));
    const glm::vec3 chunkMin = glm::vec3(ChunkLayout::worldToChunk(origin) * ChunkLayout::kSize);
    glm::vec3 farCoreCorner;
    for (int axis = 0; axis < 3; ++axis) {
        farCoreCorner[axis] = chunkMin[axis] + (origin[axis] - chunkMin[axis] >= 8.0f ? -15.5f : 31.5f);
    }
    const auto coreActor = probe->actorManager->createActor(103, farCoreCorner);
    probe->actorManager->createActor(104, origin + glm::vec3(31.0f, 0.0f, 0.0f));
    const auto corePos = ChunkLayout::worldToChunk(probe->actorManager->registry().get<TransformComponent>(coreActor).position);
    ASSERT_NE(std::find(hello.coreChunks.begin(), hello.coreChunks.end(), corePos), hello.coreChunks.end());

    NetServerHello clientHello = hello;
    clientHello.coreChunks = {ChunkLayout::worldToChunk(origin)};
    ASSERT_NO_FATAL_FAILURE(beginSession(clientHello));
    ASSERT_NO_FATAL_FAILURE(loadCoreChunks(clientHello));
    auto& clientActorManager = *clientProbe_->actorManager;
    const auto local = clientActorManager.getEntity(hello.actorId);
    const std::vector<NetChunkUnload> unloads{{clientHello.coreChunks.front()}};
    clientWire_->receive(serializeChunkUnloadBatch(unloads, builder_));
    client_->update(0.0f);
    EXPECT_EQ(clientProbe_->chunkMap->findChunk(clientHello.coreChunks.front()), nullptr);
    const auto forwardUpdates = [&](NetActorUpsertBatch& upserts, NetActorRemoveBatch& removes) {
        wire->sent.clear();
        server.update(0.1f);
        (void)latestActorUpserts(*wire, 1, upserts);
        (void)latestActorRemoves(*wire, 1, removes);
        for (const auto& event : wire->sent) {
            const auto type = getPacketType(event.payload);
            EXPECT_NE(type, Payload::ChunkUpsertBatch);
            if (event.sessionId == 1 && (type == Payload::ActorUpsertBatch || type == Payload::ActorRemoveBatch)) clientWire_->receive(event.payload);
        }
        client_->update(0.0f);
    };

    NetActorUpsertBatch first;
    NetActorRemoveBatch removes;
    forwardUpdates(first, removes);
    EXPECT_EQ(first.actors.size(), 4u);
    EXPECT_TRUE(removes.actorIds.empty());
    EXPECT_EQ(getPacketType(wire->lastRejected), Payload::ChunkUpsertBatch);
    EXPECT_NE(clientActorManager.getEntity(100), entt::entity(entt::null));
    EXPECT_NE(clientActorManager.getEntity(101), entt::entity(entt::null));
    EXPECT_NE(clientActorManager.getEntity(102), entt::entity(entt::null));
    EXPECT_EQ(clientActorManager.getEntity(103), entt::entity(entt::null));
    EXPECT_NE(clientActorManager.getEntity(104), entt::entity(entt::null));

    wire->receive(1, serializeClientReady());
    NetClientInput input;
    input.position = origin + glm::vec3(0.25f, 0.0f, 0.0f);
    input.playerMode = PlayerMode::Spectator;
    ASSERT_EQ(ChunkLayout::worldToChunk(input.position), ChunkLayout::worldToChunk(origin));
    wire->receive(1, serializeClientInput(input));
    NetActorUpsertBatch moved;
    forwardUpdates(moved, removes);
    EXPECT_EQ(moved.actors.size(), 1u);
    EXPECT_EQ(removes.actorIds.size(), 2u);
    EXPECT_NE(clientActorManager.getEntity(100), entt::entity(entt::null));
    EXPECT_EQ(clientActorManager.getEntity(101), entt::entity(entt::null));
    EXPECT_EQ(clientActorManager.getEntity(102), entt::entity(entt::null));
    EXPECT_NE(probe->actorManager->getEntity(101), entt::entity(entt::null));
    EXPECT_NE(probe->actorManager->getEntity(102), entt::entity(entt::null));

    input.position = origin;
    wire->receive(1, serializeClientInput(input));
    NetActorUpsertBatch returned;
    forwardUpdates(returned, removes);
    EXPECT_EQ(returned.actors.size(), 3u);
    EXPECT_TRUE(removes.actorIds.empty());
    EXPECT_NE(clientActorManager.getEntity(101), entt::entity(entt::null));
    EXPECT_NE(clientActorManager.getEntity(102), entt::entity(entt::null));

    config.actorViewRadius = 20.0f;
    forwardUpdates(returned, removes);
    EXPECT_TRUE(returned.actors.empty());
    EXPECT_EQ(removes.actorIds.size(), 4u);
    EXPECT_EQ(clientActorManager.getEntity(104), entt::entity(entt::null));
    EXPECT_TRUE(clientActorManager.registry().valid(local));
}

TEST_F(GameClientNetworkTest, PlayerModeTargetRetriesAndWaitsForServerUpdate) {
    auto transport = std::make_unique<FakeServer>();
    auto* wire = transport.get();
    GameServer server(std::move(transport));
    auto system = std::make_unique<ActorManagerProbe>();
    auto* serverProbe = system.get();
    server.registerSystem(std::move(system));
    ASSERT_NO_FATAL_FAILURE(loadSpawnChunks(server));
    wire->connect(1);
    server.update(0.0f);
    NetServerHello hello;
    ASSERT_TRUE(deserializeServerHello(wire->sent.front().payload, hello));
    ASSERT_NO_FATAL_FAILURE(beginSession(hello));
    ASSERT_NO_FATAL_FAILURE(loadCoreChunks(hello));
    wire->receive(1, serializeClientReady());
    server.update(0.0f);
    auto& localRegistry = clientProbe_->actorManager->registry();
    const auto local = clientProbe_->actorManager->getEntity(hello.actorId);
    auto& serverRegistry = serverProbe->actorManager->registry();
    const auto remote = serverProbe->actorManager->getEntity(hello.actorId);
    auto& controller = localRegistry.get<ControllerInputComponent>(local);

    server.update(1.0f / AppConfig::instance().ticksPerSecond);
    NetActorUpsertBatch delayedSnapshot;
    ASSERT_TRUE(latestActorUpserts(*wire, 1, delayedSnapshot));
    controller.playerMode = PlayerMode::Spectator;
    clientWire_->sent.clear();
    clientWire_->rejectedType = Payload::ClientInput;
    client_->update(0.05f);
    receiveUpserts(delayedSnapshot);
    EXPECT_EQ(controller.playerMode, PlayerMode::Spectator);
    EXPECT_TRUE(clientWire_->sent.empty());
    EXPECT_EQ(localRegistry.get<PlayerComponent>(local).mode, PlayerMode::Survival);
    clientWire_->rejectedType = Payload::NONE;
    client_->update(0.05f);
    EXPECT_EQ(controller.playerMode, PlayerMode::Spectator);
    ASSERT_EQ(clientWire_->sent.size(), 1u);
    NetClientInput input;
    ASSERT_TRUE(deserializeClientInput(clientWire_->sent.back(), input));
    EXPECT_EQ(input.playerMode, PlayerMode::Spectator);
    EXPECT_EQ(localRegistry.get<PlayerComponent>(local).mode, PlayerMode::Survival);
    EXPECT_TRUE((localRegistry.all_of<PhysicsComponent, BoxColliderComponent>(local)));
    EXPECT_EQ(serverRegistry.get<PlayerComponent>(remote).mode, PlayerMode::Survival);

    wire->receive(1, clientWire_->sent.back());
    wire->receive(1, clientWire_->sent.back());
    server.update(0.0f);
    EXPECT_EQ(serverRegistry.get<PlayerComponent>(remote).mode, PlayerMode::Spectator);
    EXPECT_TRUE(serverRegistry.all_of<PhysicsComponent>(remote));
    EXPECT_FALSE(serverRegistry.all_of<BoxColliderComponent>(remote));
    EXPECT_FALSE(serverRegistry.get<PhysicsComponent>(remote).useGravity);
    EXPECT_EQ(localRegistry.get<PlayerComponent>(local).mode, PlayerMode::Survival);

    client_->update(0.0f);
    ASSERT_TRUE(deserializeClientInput(clientWire_->sent.back(), input));
    EXPECT_EQ(input.playerMode, PlayerMode::Spectator);
    wire->receive(1, clientWire_->sent.back());
    server.update(0.0f);
    EXPECT_EQ(serverRegistry.get<PlayerComponent>(remote).mode, PlayerMode::Spectator);
    const auto localPosition = hello.position + glm::vec3(0.25f, 0, 0);
    localRegistry.get<TransformComponent>(local).position = localPosition;
    server.update(1.0f / AppConfig::instance().ticksPerSecond);
    NetActorUpsertBatch snapshot;
    ASSERT_TRUE(latestActorUpserts(*wire, 1, snapshot));
    receiveUpserts(snapshot);
    EXPECT_EQ(localRegistry.get<PlayerComponent>(local).mode, PlayerMode::Spectator);
    EXPECT_TRUE(localRegistry.all_of<PhysicsComponent>(local));
    EXPECT_FALSE(localRegistry.all_of<BoxColliderComponent>(local));
    EXPECT_FALSE(localRegistry.get<PhysicsComponent>(local).useGravity);
    EXPECT_EQ(localRegistry.get<TransformComponent>(local).position, localPosition);

    controller.playerMode = PlayerMode::Survival;
    client_->update(0.05f);
    EXPECT_EQ(localRegistry.get<PlayerComponent>(local).mode, PlayerMode::Spectator);
    wire->receive(1, clientWire_->sent.back());
    server.update(1.0f / AppConfig::instance().ticksPerSecond);
    ASSERT_TRUE(latestActorUpserts(*wire, 1, snapshot));
    receiveUpserts(snapshot);
    EXPECT_EQ(serverRegistry.get<PlayerComponent>(remote).mode, PlayerMode::Survival);
    EXPECT_EQ(localRegistry.get<PlayerComponent>(local).mode, PlayerMode::Survival);
    EXPECT_TRUE((localRegistry.all_of<PhysicsComponent, BoxColliderComponent>(local)));
    serverRegistry.get<PhysicsComponent>(remote).drag = 0.125f;
    wire->receive(1, clientWire_->sent.back());
    server.update(0.0f);
    EXPECT_FLOAT_EQ(serverRegistry.get<PhysicsComponent>(remote).drag, 0.125f);

    controller.playerMode = PlayerMode::Creative;
    client_->update(0.05f);
    EXPECT_EQ(localRegistry.get<PlayerComponent>(local).mode, PlayerMode::Survival);
    wire->receive(1, clientWire_->sent.back());
    server.update(1.0f / AppConfig::instance().ticksPerSecond);
    ASSERT_TRUE(latestActorUpserts(*wire, 1, snapshot));
    receiveUpserts(snapshot);
    EXPECT_EQ(localRegistry.get<PlayerComponent>(local).mode, PlayerMode::Creative);
    EXPECT_EQ(serverRegistry.get<PlayerComponent>(remote).mode, PlayerMode::Creative);
    EXPECT_TRUE((localRegistry.all_of<PhysicsComponent, BoxColliderComponent>(local)));
    EXPECT_TRUE((serverRegistry.all_of<PhysicsComponent, BoxColliderComponent>(remote)));
    EXPECT_FALSE(localRegistry.get<PhysicsComponent>(local).useGravity);
    EXPECT_FALSE(serverRegistry.get<PhysicsComponent>(remote).useGravity);
    EXPECT_EQ(controller.playerMode, PlayerMode::Creative);
}

TEST_F(GameClientNetworkTest, InterpolationDoesNotRestoreAnOlderPlayerMode) {
    NetServerHello hello;
    hello.actorId = 1;
    hello.sessionId = 7;
    hello.coreChunks = {{0, 0, 0}};
    ASSERT_NO_FATAL_FAILURE(beginSession(hello));
    ASSERT_NO_FATAL_FAILURE(loadCoreChunks(hello));
    NetActorUpsertBatch snapshot{{{2, "remote"}}};
    snapshot.actors[0].actorType = ActorType::Player;
    receiveUpserts(snapshot);
    client_->update(0.04f);
    receiveUpserts(snapshot);
    client_->update(0.04f);
    snapshot.actors[0].playerMode = PlayerMode::Spectator;
    receiveUpserts(snapshot);
    client_->update(0.04f);
    auto& registry = clientProbe_->actorManager->registry();
    const auto remote = clientProbe_->actorManager->getEntity(2);
    EXPECT_EQ(registry.get<PlayerComponent>(remote).mode, PlayerMode::Spectator);
    EXPECT_TRUE(registry.all_of<PhysicsComponent>(remote));
    EXPECT_FALSE(registry.all_of<BoxColliderComponent>(remote));
    EXPECT_FALSE(registry.get<PhysicsComponent>(remote).useGravity);
}

TEST_F(GameClientNetworkTest, HeadlessSubmitsChatAndCommandsAndConsumesResults) {
    client_->submitText("/help");
    auto message = client_->consumeMessage();
    ASSERT_TRUE(message);
    EXPECT_FALSE(std::get<CommandResponse>(*message).success);
    NetServerHello hello;
    hello.sessionId = 7;
    hello.actorId = 1;
    hello.actorName = "Player1";
    hello.coreChunks = {{0, 0, 0}};
    ASSERT_NO_FATAL_FAILURE(beginSession(hello));
    clientWire_->receive(serializeChatMessage({"Player2", "while loading"}));
    ASSERT_NO_FATAL_FAILURE(loadCoreChunks(hello));
    message = client_->consumeMessage();
    ASSERT_TRUE(message);
    EXPECT_EQ(std::get<ChatMessage>(*message).text, "while loading");
    clientWire_->sent.clear();
    client_->submitText("/create_robot 3");
    client_->submitText("ordinary chat");
    client_->submitCommand("help");
    EXPECT_FALSE(client_->consumeMessage());
    client_->update(0.0f);
    std::vector<CommandRequest> commands;
    unsigned chats = 0;
    for (const auto& packet : clientWire_->sent) {
        CommandRequest command;
        std::string text;
        if (deserializeCommandRequest(packet, command)) commands.push_back(std::move(command));
        else if (deserializeChatRequest(packet, text)) {
            ++chats;
            EXPECT_EQ(text, "ordinary chat");
        }
    }
    ASSERT_EQ(commands.size(), 2u);
    EXPECT_EQ(commands[0].operation, CommandOperation::CreateRobot);
    ASSERT_EQ(commands[0].arguments.size(), 1u);
    EXPECT_EQ(std::get<int64_t>(commands[0].arguments[0]), 3);
    EXPECT_EQ(commands[1].operation, CommandOperation::Help);
    EXPECT_LT(commands[0].requestId, commands[1].requestId);
    EXPECT_EQ(chats, 1u);
    clientWire_->receive(serializeCommandResponse({commands[0].requestId, false, "Creation failed"}));
    clientWire_->receive(serializeChatMessage({"Player1", "ordinary chat"}));
    client_->update(0.0f);
    message = client_->consumeMessage();
    ASSERT_TRUE(message);
    EXPECT_EQ(std::get<CommandResponse>(*message).message, "Creation failed");
    EXPECT_FALSE(std::get<CommandResponse>(*message).success);
    message = client_->consumeMessage();
    ASSERT_TRUE(message);
    EXPECT_EQ(std::get<ChatMessage>(*message).name, "Player1");
    client_->disconnect();
    message = client_->consumeMessage();
    ASSERT_TRUE(message);
    EXPECT_FALSE(std::get<CommandResponse>(*message).success);
}

TEST_F(GameClientNetworkTest, AppliesOrderedBlockAuthorityAndIgnoresUnloadedChunks) {
    NetServerHello hello;
    hello.sessionId = 7;
    hello.actorId = 1;
    hello.coreChunks = {{0, 0, 0}};
    ASSERT_NO_FATAL_FAILURE(beginSession(hello));
    ASSERT_NO_FATAL_FAILURE(loadCoreChunks(hello));
    auto& chunkMap = *clientProbe_->chunkMap;
    ASSERT_TRUE(chunkMap.setBlock({4, 2, 2}, BlockData{BlockType::Dirt}));
    clientWire_->receive(serializeBlockUpdate({{4, 2, 2}, {BlockType::Stone}}));
    clientWire_->receive(serializeBlockUpdate({{4, 2, 2}, {BlockType::Wood}}));
    client_->update(0.0f);
    EXPECT_EQ(chunkMap.getBlock({4, 2, 2}), BlockData{BlockType::Wood});
    ASSERT_TRUE(chunkMap.setBlock({3, 2, 2}, BlockData{BlockType::Stone}));
    clientWire_->receive(serializeBlockUpdate({{3, 2, 2}, {}}));
    client_->update(0.0f);
    EXPECT_EQ(chunkMap.getBlock({3, 2, 2}), BlockData{});
    const std::vector<NetChunkUnload> unloads{{{0, 0, 0}}};
    clientWire_->receive(serializeChunkUnloadBatch(unloads, builder_));
    clientWire_->receive(serializeBlockUpdate({{3, 2, 2}, {BlockType::Stone}}));
    client_->update(0.0f);
    EXPECT_EQ(chunkMap.findChunk({0, 0, 0}), nullptr);
}

TEST_F(GameClientNetworkTest, LoadingUsesWorldTimeAsServerKeepAliveAndSendsClientHeartbeats) {
    NetServerHello hello;
    hello.actorId = 1;
    hello.coreChunks = {{0, 0, 0}};
    hello.worldTime = {119.0, 120.0, 1.0};
    ASSERT_NO_FATAL_FAILURE(beginSession(hello));
    for (uint64_t i = 1; i <= 12; ++i) {
        clientWire_->receive(serializeWorldTime({119.0 + i, 120.0, 1.0}));
        client_->update(1.0f);
        EXPECT_EQ(client_->state(), GameClient::State::Loading);
    }
    EXPECT_EQ(std::count_if(clientWire_->sent.begin(), clientWire_->sent.end(), [](const auto& bytes) {
                  return getPacketType(bytes) == Payload::KeepAlive;
              }),
              12);
    ASSERT_NO_FATAL_FAILURE(loadCoreChunks(hello));
    clientWire_->sent.clear();
    client_->update(1.0f);
    EXPECT_EQ(client_->state(), GameClient::State::Running);
    EXPECT_TRUE(std::any_of(clientWire_->sent.begin(), clientWire_->sent.end(), [](const auto& bytes) {
        return getPacketType(bytes) == Payload::KeepAlive;
    }));
    client_->update(10.0f);
    EXPECT_TRUE(client_->hasFailed()) << "Sending heartbeats must not hide a silent server";
}

TEST_F(GameClientNetworkTest, DropsRejectedKeepAliveWithoutSendingCatchUpBursts) {
    NetServerHello hello;
    hello.actorId = 1;
    hello.coreChunks = {{0, 0, 0}};
    ASSERT_NO_FATAL_FAILURE(beginSession(hello));
    clientWire_->rejectedType = Payload::KeepAlive;
    client_->update(1.0f);
    EXPECT_EQ(clientWire_->sent.size(), 1u);
    clientWire_->rejectedType = Payload::NONE;
    client_->update(0.0f);
    EXPECT_EQ(clientWire_->sent.size(), 1u);
    client_->update(0.5f);
    EXPECT_EQ(clientWire_->sent.size(), 1u);
    client_->update(0.5f);
    ASSERT_EQ(clientWire_->sent.size(), 2u);
    EXPECT_EQ(getPacketType(clientWire_->sent.back()), Payload::KeepAlive);
    clientWire_->receive(serializeWorldTime({}));
    client_->update(5.0f);
    EXPECT_EQ(clientWire_->sent.size(), 3u);
}

TEST_F(GameClientNetworkTest, OrderedUpsertsRemovesVersionsAndTypeChanges) {
    ASSERT_NO_FATAL_FAILURE(beginInputSession());
    NetActorState state{2, "first"};
    state.actorType = ActorType::Player;
    state.version = 10;
    state.velocity = {1, 2, 3};
    const NetActorState* pointer = &state;
    const auto send = [&] { clientWire_->receive(serializeActorUpsertBatch({&pointer, 1}, builder_)); };
    send();
    client_->update(0.0f);
    auto& actors = *clientProbe_->actorManager;
    auto& registry = actors.registry();
    auto remote = actors.getEntity(2);
    ASSERT_NE(remote, entt::entity(entt::null));
    EXPECT_EQ(registry.get<PhysicsComponent>(remote).velocity, state.velocity);
    state.name = "stale";
    state.playerMode = PlayerMode::Spectator;
    state.version = 9;
    send();
    state.version = 10;
    send();
    client_->update(0.0f);
    EXPECT_EQ(registry.get<NameComponent>(remote).name, "first");
    EXPECT_EQ(registry.get<PlayerComponent>(remote).mode, PlayerMode::Survival);
    state.version = 11;
    state.actorType = ActorType::Robot;
    send();
    const ActorId removed[] = {2, 1};
    clientWire_->receive(serializeActorRemoveBatch(removed, builder_));
    state.name = "reentered";
    send();
    client_->update(0.0f);
    remote = actors.getEntity(2);
    ASSERT_NE(remote, entt::entity(entt::null));
    EXPECT_TRUE(registry.all_of<RobotComponent>(remote));
    EXPECT_FALSE(registry.all_of<PlayerComponent>(remote));
    EXPECT_EQ(registry.get<NameComponent>(remote).name, "reentered");
    EXPECT_EQ(registry.get<ActorComponent>(remote).version, 11u);
    EXPECT_EQ(registry.get<InterpolationComponent>(remote).samples.size(), 1u);
    EXPECT_NE(actors.getEntity(1), entt::entity(entt::null));
}

TEST_F(GameClientNetworkTest, ResumedMovementDoesNotInterpolateAcrossIdleTime) {
    ASSERT_NO_FATAL_FAILURE(beginInputSession());
    receiveUpserts({{{2, "remote", {0, 0, 0}}}});
    client_->update(1.0f);
    NetActorState resumed{2, "remote", {10, 0, 0}};
    resumed.version = 2;
    const NetActorState* pointer = &resumed;
    clientWire_->receive(serializeActorUpsertBatch({&pointer, 1}, builder_));
    resumed.position.x = 20.0f;
    resumed.version = 3;
    clientWire_->receive(serializeActorUpsertBatch({&pointer, 1}, builder_));
    client_->update(0.3f);
    auto& registry = clientProbe_->actorManager->registry();
    const auto remote = clientProbe_->actorManager->getEntity(2);
    const auto& samples = registry.get<InterpolationComponent>(remote).samples;
    ASSERT_EQ(samples.size(), 2u);
    EXPECT_NEAR(samples.back().time - samples.front().time, 0.10, 0.001);
    EXPECT_FLOAT_EQ(registry.get<TransformComponent>(remote).position.x, 0.0f);
    client_->update(0.05f);
    EXPECT_NEAR(registry.get<TransformComponent>(remote).position.x, 10.0f, 0.01f);
    client_->update(0.049f);
    EXPECT_NEAR(registry.get<TransformComponent>(remote).position.x, 19.8f, 0.01f);
    client_->update(0.002f);
    EXPECT_FLOAT_EQ(registry.get<TransformComponent>(remote).position.x, 20.0f);
}

TEST_F(GameClientNetworkTest, SameFrameUpdatesInterpolateTowardLatestState) {
    ASSERT_NO_FATAL_FAILURE(beginInputSession());
    NetActorState state{2, "remote"};
    state.actorType = ActorType::Player;
    receiveUpserts({{state}});
    const NetActorState* pointer = &state;
    for (uint64_t version = 2; version <= 10; ++version) {
        state.version = version;
        state.position.x = static_cast<float>(version - 1) * 10.0f;
        state.yaw = state.position.x;
        state.pitch = state.position.x * 0.5f;
        state.velocity.x = state.position.x;
        clientWire_->receive(serializeActorUpsertBatch({&pointer, 1}, builder_));
    }
    state.version = 9;
    state.name = "stale";
    state.position.x = 1000.0f;
    clientWire_->receive(serializeActorUpsertBatch({&pointer, 1}, builder_));
    client_->update(0.05f);
    auto& actors = *clientProbe_->actorManager;
    auto& registry = actors.registry();
    const auto remote = actors.getEntity(2);
    ASSERT_NE(remote, entt::entity(entt::null));
    EXPECT_EQ(registry.get<ActorComponent>(remote).version, 10u);
    EXPECT_EQ(registry.get<NameComponent>(remote).name, "remote");
    EXPECT_FLOAT_EQ(registry.get<TransformComponent>(remote).position.x, 0.0f);
    client_->update(0.075f);
    const auto& transform = registry.get<TransformComponent>(remote);
    const auto& physics = registry.get<PhysicsComponent>(remote);
    EXPECT_NEAR(transform.position.x, 45.0f, 0.01f);
    EXPECT_NEAR(transform.rotation.y, 45.0f, 0.01f);
    EXPECT_NEAR(transform.rotation.x, 22.5f, 0.01f);
    EXPECT_NEAR(physics.velocity.x, 45.0f, 0.01f);
    client_->update(0.024f);
    EXPECT_NEAR(transform.position.x, 88.2f, 0.01f);
    client_->update(0.002f);
    EXPECT_FLOAT_EQ(transform.position.x, 90.0f);
    EXPECT_FLOAT_EQ(transform.rotation.y, 90.0f);
    EXPECT_FLOAT_EQ(transform.rotation.x, 45.0f);
    EXPECT_FLOAT_EQ(physics.velocity.x, 90.0f);
}

}  // namespace
