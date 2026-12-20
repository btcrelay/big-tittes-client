#pragma once

#include <string_view>

namespace bigtittes::engine::hook::impl::chat_send {

// queues a plain chat line for the global chat, sent from the game thread through the chat box's own send
bool send_message(std::string_view text);

}
