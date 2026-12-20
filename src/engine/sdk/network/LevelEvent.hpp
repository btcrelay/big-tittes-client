#pragma once

namespace bigtittes::engine::sdk::network {

// how fast the client simulation runs, 1 is normal: the SimTimeScale level event a server can send, handed to the
// client's own handler. game thread; false where the handler isn't mapped or known yet
bool set_sim_time_scale(float scale);

}
