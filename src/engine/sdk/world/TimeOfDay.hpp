#pragma once

namespace bigtittes::engine::sdk::world {

// celestial angle the game last used for the sky, 0 at noon and 0.5 at midnight; noon until a frame asks for it
[[nodiscard]] float time_of_day();
void set_time_of_day(float value);

}
