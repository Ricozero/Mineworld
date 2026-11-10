#include <gtest/gtest.h>

#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>

#include "resource/resource_manager.h"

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

TEST(ResourceManagerTest, ReloadsLoadedResourcesAndPreservesHandlesKeysAndDescriptions) {
    int liveCount = 0;
    int version = 0;
    int loads = 0;
    ResourceManager resources;
    EXPECT_TRUE(resources.reloadAll());
    ASSERT_TRUE(resources.registerLoader<TestResource>([&](int value) {
        ++loads;
        return std::make_unique<TestResource>(value + version, liveCount);
    }));
    const auto removed = resources.load<TestResource>("removed", 9);
    const auto first = resources.load<TestResource>("first", 1);
    ASSERT_TRUE(resources.unload(removed));
    const auto* oldResource = resources.get(first);
    version = 10;
    loads = 0;
    ASSERT_TRUE(resources.reloadAll());
    EXPECT_EQ(loads, 1);
    EXPECT_EQ(liveCount, 1);
    EXPECT_NE(resources.get(first), oldResource);
    EXPECT_EQ(resources.get(first)->value, 11);
    EXPECT_EQ(resources.load<TestResource>("first", 1), first);
    EXPECT_FALSE(resources.load<TestResource>("first", 11));
    EXPECT_EQ(resources.get(removed), nullptr);
    const auto second = resources.load<TestResource>("second", 2);
    EXPECT_EQ(second.index, removed.index);
    EXPECT_NE(second.generation, removed.generation);
    resources.unregisterLoader<TestResource>();
    EXPECT_TRUE(resources.reloadAll());
    EXPECT_EQ(liveCount, 0);
    EXPECT_EQ(resources.get(first), nullptr);
    EXPECT_EQ(resources.get(second), nullptr);
}

TEST(ResourceManagerTest, ReloadFailureAndExceptionsPreserveAllTypesAndAllowRetry) {
    int liveCount = 0;
    int version = 0;
    int calls = 0;
    int failureMode = 0;
    bool reloading = false;
    ResourceManager resources;
    Handle<TestResource> first;
    Handle<TestResource> second;
    Handle<TextResource> text;
    const auto fail = [&] {
        if (!reloading) return false;
        EXPECT_EQ(resources.get(first)->value, 1);
        EXPECT_EQ(resources.get(second)->value, 2);
        EXPECT_EQ(resources.get(text)->text, "original0");
        if (++calls != 3) return false;
        if (failureMode == 2) throw std::runtime_error("reload failed");
        return failureMode == 1;
    };
    ASSERT_TRUE(resources.registerLoader<TestResource>([&](int value) {
        return fail() ? nullptr : std::make_unique<TestResource>(value + version, liveCount);
    }));
    ASSERT_TRUE(resources.registerLoader<TextResource>([&](const std::string& value) {
        return fail() ? nullptr : std::make_unique<TextResource>(TextResource{value + std::to_string(version)});
    }));
    first = resources.load<TestResource>("first", 1);
    second = resources.load<TestResource>("second", 2);
    text = resources.load<TextResource>("text", "original");
    const auto* oldFirst = resources.get(first);
    const auto* oldSecond = resources.get(second);
    const auto* oldText = resources.get(text);
    version = 100;
    reloading = true;
    for (const int mode : {1, 2}) {
        failureMode = mode;
        calls = 0;
        if (mode == 1) EXPECT_FALSE(resources.reloadAll());
        else EXPECT_THROW(resources.reloadAll(), std::runtime_error);
        EXPECT_EQ(calls, 3);
        EXPECT_EQ(resources.get(first), oldFirst);
        EXPECT_EQ(resources.get(second), oldSecond);
        EXPECT_EQ(resources.get(text), oldText);
        EXPECT_EQ(liveCount, 2);
    }
    failureMode = 0;
    calls = 0;
    ASSERT_TRUE(resources.reloadAll());
    EXPECT_EQ(calls, 3);
    EXPECT_EQ(resources.get(first)->value, 101);
    EXPECT_EQ(resources.get(second)->value, 102);
    EXPECT_EQ(resources.get(text)->text, "original100");
    EXPECT_EQ(liveCount, 2);
}

}  // namespace
