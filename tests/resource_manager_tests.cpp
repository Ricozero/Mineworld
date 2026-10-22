#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <type_traits>

#include "resource_manager.h"

namespace {

struct TestResource {
    using Description = int;
    int value;
    int& liveCount;

    TestResource(int value, int& liveCount) : value(value), liveCount(liveCount) { ++liveCount; }
    ~TestResource() { --liveCount; }
};

struct TextResource {
    using Description = std::string;
    std::string text;
};

static_assert(!std::is_convertible_v<Handle<TestResource>, Handle<TextResource>>);

TEST(ResourceManagerTest, ReusesKeysChecksDescriptionsAndKeepsTypesSeparate) {
    int liveCount = 0;
    ResourceManager resources;
    EXPECT_FALSE(resources.load<TestResource>("shared", 7));
    ASSERT_TRUE(resources.registerLoader<TestResource>([&](int value) {
        return value < 0 ? nullptr : std::make_unique<TestResource>(value, liveCount);
    }));
    ASSERT_TRUE(resources.registerLoader<TextResource>([](const std::string& text) {
        return std::make_unique<TextResource>(TextResource{text});
    }));
    const auto number = resources.load<TestResource>("shared", 7);
    ASSERT_TRUE(number);
    EXPECT_EQ(resources.load<TestResource>("shared", 7), number);
    EXPECT_FALSE(resources.load<TestResource>("shared", 8));
    EXPECT_EQ(liveCount, 1);
    const auto text = resources.load<TextResource>("shared", "hello");
    ASSERT_NE(resources.get(text), nullptr);
    EXPECT_EQ(resources.get(text)->text, "hello");
    EXPECT_FALSE(resources.load<TestResource>("failed", -1));
    const auto retry = resources.load<TestResource>("failed", 9);
    ASSERT_NE(resources.get(retry), nullptr);
    EXPECT_EQ(resources.get(retry)->value, 9);
    resources.unregisterLoader<TestResource>();
    EXPECT_EQ(liveCount, 0);
    EXPECT_EQ(resources.get(number), nullptr);
    EXPECT_EQ(resources.get(retry), nullptr);
    EXPECT_NE(resources.get(text), nullptr);
}

TEST(ResourceManagerTest, RejectsStaleHandlesAcrossSlotReuseAndLoaderRegistration) {
    int liveCount = 0;
    ResourceManager resources;
    const auto loader = [&](int value) { return std::make_unique<TestResource>(value, liveCount); };
    ASSERT_TRUE(resources.registerLoader<TestResource>(loader));
    const auto first = resources.load<TestResource>("first", 1);
    EXPECT_EQ(resources.get(Handle<TestResource>{}), nullptr);
    ASSERT_TRUE(resources.unload(first));
    EXPECT_FALSE(resources.unload(first));
    const auto second = resources.load<TestResource>("second", 3);
    EXPECT_EQ(second.index, first.index);
    EXPECT_NE(second.generation, first.generation);
    EXPECT_EQ(resources.get(first), nullptr);
    resources.unregisterLoader<TestResource>();
    EXPECT_FALSE(resources.load<TestResource>("third", 4));
    ASSERT_TRUE(resources.registerLoader<TestResource>(loader));
    const auto third = resources.load<TestResource>("third", 4);
    EXPECT_EQ(resources.get(second), nullptr);
    ASSERT_NE(resources.get(third), nullptr);
    resources.unregisterLoader<TestResource>();
    EXPECT_EQ(resources.get(third), nullptr);
    EXPECT_FALSE(resources.load<TestResource>("third", 4));
    ASSERT_TRUE(resources.registerLoader<TestResource>(loader));
    ASSERT_TRUE(resources.load<TestResource>("third", 4));
    EXPECT_EQ(resources.get(third), nullptr);
}

TEST(ResourceManagerTest, OwnsResourcesUntilUnloadOrDestruction) {
    int liveCount = 0;
    {
        ResourceManager resources;
        ASSERT_TRUE(resources.registerLoader<TestResource>([&](int value) { return std::make_unique<TestResource>(value, liveCount); }));
        const auto first = resources.load<TestResource>("first", 1);
        ASSERT_TRUE(first);
        EXPECT_FALSE(resources.registerLoader<TestResource>([](int) { return std::unique_ptr<TestResource>{}; }));
        ASSERT_TRUE(resources.load<TestResource>("second", 2));
        EXPECT_EQ(liveCount, 2);
        ASSERT_TRUE(resources.unload(first));
        EXPECT_EQ(liveCount, 1);
    }
    EXPECT_EQ(liveCount, 0);
}

}  // namespace
