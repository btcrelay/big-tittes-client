#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Number.hpp"

namespace bigtittes::client::feature::impl::misc {

class FastPlace final : public Base {
public:
    enum class Held {
        all,
        blocks,
        projectiles,
    };

    FastPlace();

    [[nodiscard]] Held held_item() const {
        return static_cast<Held>(held_item_.index());
    }
    [[nodiscard]] int delay() const {
        return static_cast<int>(delay_.value());
    }

private:
    setting::Mode held_item_{*this, "held_item", "Held Item", {"All", "Blocks", "Projectiles"}};
    setting::Number delay_{*this, "delay", "Delay", 1.0, 0.0, 4.0, 1.0};
};

}
