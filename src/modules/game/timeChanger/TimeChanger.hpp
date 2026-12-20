#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Number.hpp"

namespace bigtittes::client::feature::impl::game {

class TimeChanger final : public Base {
public:
    TimeChanger();

    // world ticks for the chosen hour, 0 at 6:00 like the game counts them
    [[nodiscard]] int ticks() const;

private:
    setting::Number time_{*this, "time", "Time", 12.0, 0.0, 24.0, 1.0, "hours"};
};

}
