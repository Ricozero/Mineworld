#include <gtest/gtest.h>

#include <limits>

#include "net/net_protocol.h"
#include "render/world_lighting.h"
#include "world/world_clock.h"

namespace {

TEST(WorldClockTest, AdvancesAcrossMidnightAndPausesWithoutDependingOnTickRate) {
    WorldClock clock({119.0, 120.0, 2.0});
    clock.update(1.0);
    EXPECT_DOUBLE_EQ(clock.time().seconds, 121.0);
    EXPECT_NEAR(clock.time().phase(), 1.0 / 120.0, 1e-12);
    ASSERT_TRUE(clock.setRate(0.0));
    clock.update(1000.0);
    EXPECT_DOUBLE_EQ(clock.time().seconds, 121.0);
    ASSERT_TRUE(clock.setHour(18.0));
    EXPECT_DOUBLE_EQ(clock.time().seconds, 210.0);
    EXPECT_FALSE(clock.setHour(24.0));
    EXPECT_FALSE(clock.setRate(-1.0));
    EXPECT_FALSE(clock.setRate(std::numeric_limits<double>::infinity()));
    clock.update(-10.0);
    clock.update(std::numeric_limits<double>::quiet_NaN());
    EXPECT_DOUBLE_EQ(clock.time().seconds, 210.0);
}

TEST(WorldTimeProtocolTest, RoundTripsHelloAndSyncAndRejectsMalformedPackets) {
    const WorldTime original{1234567.25, 900.0, 0.5};
    WorldTime decoded;
    const auto packet = serializeWorldTime(original);
    ASSERT_TRUE(deserializeWorldTime(packet, decoded));
    EXPECT_DOUBLE_EQ(decoded.seconds, original.seconds);
    EXPECT_DOUBLE_EQ(decoded.dayLength, 900.0);
    EXPECT_DOUBLE_EQ(decoded.rate, 0.5);
    NetServerHello hello;
    hello.actorId = 1;
    hello.worldTime = original;
    NetServerHello decodedHello;
    ASSERT_TRUE(deserializeServerHello(serializeServerHello(hello), decodedHello));
    EXPECT_DOUBLE_EQ(decodedHello.worldTime.seconds, original.seconds);
    EXPECT_DOUBLE_EQ(decodedHello.worldTime.dayLength, original.dayLength);
    EXPECT_DOUBLE_EQ(decodedHello.worldTime.rate, original.rate);
    EXPECT_EQ(getPacketType(serializeKeepAlive()), mineworld::net::NetMessagePayload::KeepAlive);
    EXPECT_FALSE(deserializeWorldTime(std::span(packet.data(), packet.size() / 2), decoded));
    EXPECT_DOUBLE_EQ(decoded.seconds, original.seconds);
    flatbuffers::FlatBufferBuilder builder;
    const auto sync = mineworld::net::CreateWorldTimeSync(builder);
    mineworld::net::FinishNetMessageBuffer(builder, mineworld::net::CreateNetMessage(builder, mineworld::net::NetMessagePayload::WorldTimeSync, sync.Union()));
    EXPECT_FALSE(deserializeWorldTime({builder.GetBufferPointer(), builder.GetSize()}, decoded));
}

TEST(WorldLightingTest, SunAndMoonFollowTimeAndDirectLightStopsBelowHorizon) {
    const auto sunrise = world_lighting::evaluate(0.25);
    const auto sunset = world_lighting::evaluate(0.75);
    const auto noon = world_lighting::evaluate(0.5);
    const auto midnight = world_lighting::evaluate(0.0);
    EXPECT_NEAR(sunrise.sunDirection.x, 1.0f, 1e-6f);
    EXPECT_NEAR(sunrise.sunDirection.y, 0.0f, 1e-6f);
    EXPECT_NEAR(sunset.sunDirection.x, -1.0f, 1e-6f);
    EXPECT_NEAR(sunset.sunDirection.y, 0.0f, 1e-6f);
    EXPECT_NEAR(noon.sunDirection.y, 1.0f, 1e-6f);
    EXPECT_NEAR(midnight.sunDirection.y, -1.0f, 1e-6f);
    const glm::vec3 moonrise = -sunset.sunDirection;
    const glm::vec3 moonset = -sunrise.sunDirection;
    EXPECT_NEAR(moonrise.x, 1.0f, 1e-6f);
    EXPECT_NEAR(moonset.x, -1.0f, 1e-6f);
    EXPECT_GT(noon.sunColor.r, 0.5f);
    EXPECT_FLOAT_EQ(midnight.sunColor.r, 0.0f);
    EXPECT_GT(midnight.moonColor.b, 0.0f);
    EXPECT_FLOAT_EQ(noon.moonColor.b, 0.0f);
    EXPECT_GT(noon.skyColor.b, midnight.skyColor.b);
    EXPECT_GT(noon.ambientColor.r, midnight.ambientColor.r);
    for (const double phase : {0.0, 0.24, 0.25, 0.5, 0.75, 0.76, 1.0}) {
        const auto light = world_lighting::evaluate(phase);
        EXPECT_NEAR(glm::length(light.sunDirection), 1.0f, 1e-6f);
        EXPECT_FLOAT_EQ(light.sunDirection.z, 0.0f);
        if (light.sunDirection.y < -0.02f) EXPECT_EQ(light.sunColor, glm::vec3(0.0f));
    }
    EXPECT_NEAR(glm::length(world_lighting::evaluate(1.0).skyColor - midnight.skyColor), 0.0f, 1e-6f);
}

}  // namespace
