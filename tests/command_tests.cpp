#include <gtest/gtest.h>

#include "gameplay/command.h"

namespace {

TEST(CommandTest, RobotCommandsRequireIntegerCounts) {
    for (const auto* name : {"create_robot", "destroy_robot"}) {
        auto parsed = parseCommandLine(" /" + std::string(name) + " +123 ");
        ASSERT_TRUE(parsed.command) << parsed.error;
        EXPECT_EQ(parsed.command->operation, std::string_view(name) == "create_robot" ? CommandOperation::CreateRobot : CommandOperation::DestroyRobot);
        ASSERT_EQ(parsed.command->arguments.size(), 1u);
        EXPECT_EQ(std::get<int64_t>(parsed.command->arguments[0]), 123);
        EXPECT_TRUE(validateCommand(*parsed.command).empty());
        for (const auto count : {int64_t(0), int64_t(-1)}) {
            parsed = parseCommandLine(std::string(name) + " " + std::to_string(count));
            ASSERT_TRUE(parsed.command) << parsed.error;
            EXPECT_EQ(std::get<int64_t>(parsed.command->arguments[0]), count);
            EXPECT_TRUE(validateCommand(*parsed.command).empty());
        }
        for (const auto* argument : {"", "1.5", "name", "1 2", "1x", "9223372036854775808"}) {
            EXPECT_FALSE(parseCommandLine(std::string(name) + " " + argument).command) << name << ' ' << argument;
        }
    }
    EXPECT_FALSE(parseCommandLine("destroy_robot_named 123").command);
    EXPECT_FALSE(parseCommandLine("create_robot name 1 2 3").command);
    EXPECT_FALSE(commandHelp("destroy_robot_named").success);
    EXPECT_EQ(commandHelp("create_robot").message.find("/create_robot <n:integer>"), 0u);
    EXPECT_EQ(commandHelp("destroy_robot").message.find("/destroy_robot <n:integer>"), 0u);
}

TEST(CommandTest, DeclaredTypesAndQuotes) {
    auto parsed = parseCommandLine("help \"Test \\\"Bot\\\"\"");
    ASSERT_TRUE(parsed.command) << parsed.error;
    EXPECT_EQ(std::get<std::string>(parsed.command->arguments[0]), "Test \"Bot\"");
    parsed = parseCommandLine("help \"\"");
    ASSERT_TRUE(parsed.command);
    EXPECT_TRUE(std::get<std::string>(parsed.command->arguments[0]).empty());
    parsed = parseCommandLine("time +12.5");
    ASSERT_TRUE(parsed.command);
    EXPECT_EQ(std::get<double>(parsed.command->arguments[0]), 12.5);
}

TEST(CommandTest, RejectsMalformedTextAndTypedRequests) {
    for (const auto* text : {"/", "unknown", "help \"open", "help \"a\"b", "help \"a\\q\"", "time nan", "time 1e1000", "time +-1"}) {
        EXPECT_FALSE(parseCommandLine(text).command) << text;
    }
    EXPECT_FALSE(parseCommandLine("help " + std::string(kMaxCommandStringBytes + 1, 'a')).command);
    for (const auto operation : {CommandOperation::CreateRobot, CommandOperation::DestroyRobot}) {
        EXPECT_TRUE(validateCommand({0, operation, {int64_t(1)}}).empty());
        EXPECT_FALSE(validateCommand({0, operation, {}}).empty());
        EXPECT_TRUE(validateCommand({0, operation, {int64_t(0)}}).empty());
        EXPECT_TRUE(validateCommand({0, operation, {int64_t(-1)}}).empty());
        EXPECT_FALSE(validateCommand({0, operation, {false}}).empty());
        EXPECT_FALSE(validateCommand({0, operation, {std::string("123")}}).empty());
        EXPECT_FALSE(validateCommand({0, operation, {int64_t(1), int64_t(2)}}).empty());
    }
    EXPECT_FALSE(validateCommand({0, CommandOperation::None, {}}).empty());
    EXPECT_FALSE(validateCommand({0, static_cast<CommandOperation>(65535), {}}).empty());
    EXPECT_TRUE(commandHelp().success);
    EXPECT_TRUE(commandHelp("create_robot").success);
    EXPECT_FALSE(commandHelp("unknown").success);
}

}  // namespace
