#pragma once

#include <string_view>

namespace bigtittes::engine::sdk::network {

// sends a line the way the chat box does: "/..." runs as a command, anything else is a chat message
bool send_chat(std::string_view text);
// Shows a local line in the game chat. Call on the game thread.
bool print_chat(std::string_view text, const void* chat_model = nullptr);
// Formatting marker for our chat lines. The name is also present in the text as a fallback.
inline constexpr std::string_view chat_marker = "\xC2\xA7"
                                                "r"
                                                "\xC2\xA7"
                                                "r";
inline constexpr std::string_view chat_prefix = "BigTittes";
inline constexpr std::string_view chat_separator = ": ";

}
