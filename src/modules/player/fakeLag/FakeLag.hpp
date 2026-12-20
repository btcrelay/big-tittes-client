#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Number.hpp"

#include <atomic>

namespace bigtittes::client::feature::impl::player {

class FakeLag final : public Base {
public:
    FakeLag();

    [[nodiscard]] std::string simple_suffix() const override;
    [[nodiscard]] std::string detailed_suffix() const override;

    [[nodiscard]] bool repel() const {
        return mode_.index() == 1;
    }
    [[nodiscard]] bool dynamic() const {
        return mode_.index() == 2;
    }
    [[nodiscard]] double transmission_offset() const {
        return transmission_offset_.value();
    }
    [[nodiscard]] double delay() const {
        return delay_.value();
    }
    // repel shows red while it holds packets
    void set_holding(bool holding) {
        holding_ = holding;
    }

private:
    setting::Mode mode_{*this, "mode", "Mode", {"Latency", "Repel", "Dynamic"}};
    setting::Number delay_{*this, "delay", "Delay", 100.0, 1.0, 1000.0, 10.0, "ms"};
    setting::Number transmission_offset_{*this, "transmission_offset", "Transmission offset", 5.0, 0.0, 50.0, 1.0};
    std::atomic_bool holding_ = false;
};

}
