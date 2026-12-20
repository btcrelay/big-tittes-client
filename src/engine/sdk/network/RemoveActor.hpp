#pragma once

#include <cstdint>

namespace bigtittes::engine::sdk::network {

// drops an entity on our side only, through the game's own RemoveActor handling as if the server had sent it; the
// server still has it. call on the game thread
bool remove_client_actor(std::int64_t unique_id);

}
