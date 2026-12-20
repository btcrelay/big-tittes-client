#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"

#include <atomic>

namespace bigtittes::client::feature::impl::overlay {

class ReachDisplay final : public Base {
public:
    ReachDisplay();

    void note_reach(float distance);
    [[nodiscard]] float last_reach();
    [[nodiscard]] bool background() const {
        return background_.value();
    }

private:
    setting::Boolean background_{*this, "background", "Render background", true};
    std::atomic<float> reach_{0.0F};
    std::atomic<long long> attacked_at_{0};
};

}
