#pragma once

#include "engine/sdk/actor/Effects.hpp"
#include "engine/sdk/actor/Inventory.hpp"

#include <array>

#include <vector>

namespace bigtittes::engine::sdk::actor {

struct Status {
    bool valid = false;
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    float yaw = 0.0F;
    std::uint32_t move_bits = 0;
    float move[2]{};
    std::vector<ActiveEffect> effects;
    bool has_inventory = false;
    std::array<HeldItem, 36> inventory;
    std::array<HeldItem, 4> armor;
};

void publish_status(Status status);
[[nodiscard]] Status local_status();
void publish_yaw(float yaw);
[[nodiscard]] bool in_world();
[[nodiscard]] float local_yaw();

}
