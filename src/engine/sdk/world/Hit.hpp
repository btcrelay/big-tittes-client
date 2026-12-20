#pragma once

#include "engine/sdk/NativeRef.hpp"

#include <cstdint>

namespace bigtittes::engine::sdk::world {

struct Hit {
    bool block = false;
    int x = 0;
    int y = 0;
    int z = 0;
    int face = -1;
    double point[3]{};
};

[[nodiscard]] bool hit_result(LocalPlayer local_player, Hit& out);

}
