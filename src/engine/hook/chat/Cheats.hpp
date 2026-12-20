#pragma once

namespace bigtittes::engine::hook::impl::chat_command {

// lets the next command through a world with cheats off: the client check and the integrated server's both pass,
// then it closes on its own (the saved world flag is never touched)
void allow_next_command();
void close_command_window();

}
