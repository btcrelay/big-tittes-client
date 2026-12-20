#pragma once

#include <string_view>

namespace bigtittes::platform::log {

// development diagnostics. a build configured with -DBIGTITTES_DEBUG_LOGS=ON sends them to the debugger output and a
// log file; every other build compiles the call away, so a release leaves nothing on the player's machine
#ifdef BIGTITTES_DEBUG_LOGS
void write(std::string_view channel, std::string_view text);
#else
inline void write(std::string_view, std::string_view) {
}
#endif

}
