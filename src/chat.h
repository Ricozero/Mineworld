#pragma once

#include <cstddef>
#include <string>

inline constexpr size_t kMaxChatTextBytes = 1024;

struct ChatMessage {
    std::string name;
    std::string text;
};
