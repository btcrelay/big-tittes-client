#pragma once

#include <string_view>

namespace bigtittes::client::command {

// A dot-prefixed line runs locally and is consumed before the chat sender.
bool handle(std::string_view line, void* chat_model);

}
