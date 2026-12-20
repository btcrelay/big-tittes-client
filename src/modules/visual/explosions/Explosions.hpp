#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"

#include <cstdint>
#include <mutex>
#include <vector>

namespace bigtittes::client::feature::impl::visual {

class Explosions final : public Base {
public:
    // a lit tnt as the game thread last saw it
    struct Shown {
        std::uint32_t identifier = 0;
        float position[3]{};
        float previous[3]{};
        int age_ticks = 0;
    };

    Explosions();

    void render() override;
    void publish(std::vector<Shown> tnt, const float* feet);

private:
    setting::Boolean blast_ring_{*this, "blast_ring", "Blast ring", true};

    std::mutex mutex_;
    std::vector<Shown> tnt_;
    float feet_[3]{};
};

}
