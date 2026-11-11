#pragma once

#include <gtest/gtest.h>

#include <deque>
#include <unordered_set>
#include <utility>

#include "actor/actor_manager.h"
#include "actor/system.h"
#include "chunk/chunk_map.h"
#include "common/config.h"
#include "net/net_interface.h"
#include "net/net_protocol.h"
#include "server/game_server.h"
#include "test_support.h"

namespace test_support {

using Payload = mineworld::net::NetMessagePayload;

class ScopedAppConfig {
public:
    ScopedAppConfig() = default;
    ~ScopedAppConfig() { AppConfig::instance() = std::move(saved_); }
    ScopedAppConfig(const ScopedAppConfig&) = delete;
    ScopedAppConfig& operator=(const ScopedAppConfig&) = delete;

private:
    AppConfig saved_ = AppConfig::instance();
};

class GameTest : public testing::Test {
protected:
    void SetUp() override {
        ensureLogger();
        auto& config = AppConfig::instance();
        config.actorViewRadius = 64.0f;
        config.chunkViewRadiusHorizontal = 1;
        config.chunkViewRadiusVertical = 1;
    }

private:
    ScopedAppConfig config_;
};

class FakeServer final : public INetServer {
public:
    void connect(uint32_t id) {
        sessions.insert(id);
        events.push_back(NetEvent{NetEventType::Connected, id, {}});
        receive(id, serializeClientHello());
    }
    void receive(uint32_t id, std::vector<uint8_t> bytes) {
        events.push_back(NetEvent{NetEventType::Packet, id, std::move(bytes)});
    }
    bool send(uint32_t id, std::span<const uint8_t> bytes) override {
        if (!sessions.contains(id) || getPacketType(bytes) == rejectedType) {
            lastRejected.assign(bytes.begin(), bytes.end());
            return false;
        }
        sent.push_back(NetEvent{NetEventType::Packet, id, {bytes.begin(), bytes.end()}});
        return true;
    }
    void flush() override {}
    void pump() override {}
    bool popEvent(NetEvent& event) override {
        if (events.empty()) return false;
        event = std::move(events.front());
        events.pop_front();
        return true;
    }
    void close(uint32_t id) override {
        if (!sessions.erase(id)) return;
        std::erase_if(events, [id](const NetEvent& event) { return event.sessionId == id; });
        events.push_back(NetEvent{NetEventType::Disconnected, id, {}});
    }
    bool hasSession(uint32_t id) const override { return sessions.contains(id); }

    Payload rejectedType = Payload::NONE;
    std::vector<uint8_t> lastRejected;
    std::vector<NetEvent> sent;
    std::deque<NetEvent> events;
    std::unordered_set<uint32_t> sessions;
};

class ActorManagerProbe final : public System {
public:
    void update(ChunkMap& chunkMap, ActorManager& actorManager, float) override {
        this->actorManager = &actorManager;
        this->chunkMap = &chunkMap;
    }
    ActorManager* actorManager = nullptr;
    ChunkMap* chunkMap = nullptr;
};

inline void loadSpawnChunks(GameServer& server) {
    for (int tick = 0; tick < 100 && !server.isSpawnReady(); ++tick) server.update(0.0f);
    ASSERT_TRUE(server.isSpawnReady()) << "spawn column did not finish loading";
}

inline testing::AssertionResult latestActorSnapshot(const FakeServer& wire, uint32_t sessionId, NetActorSnapshot& snapshot) {
    for (auto it = wire.sent.rbegin(); it != wire.sent.rend(); ++it) {
        if (it->sessionId == sessionId && deserializeActorSnapshot(it->payload, snapshot)) {
            return testing::AssertionSuccess();
        }
    }
    return testing::AssertionFailure() << "No actor snapshot received for session " << sessionId;
}

}  // namespace test_support
