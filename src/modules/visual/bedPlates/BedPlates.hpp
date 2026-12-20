#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"

#include <chrono>
#include <mutex>
#include <string>
#include <vector>

namespace bigtittes::client::feature::impl::visual {

class BedPlates final : public Base {
public:
    // one bed as the game thread last counted it
    struct Plate {
        int x = 0;
        int y = 0;
        int z = 0;
        // the block kinds around the bed, first layer outwards, most common first, each kind once
        std::vector<std::string> blocks;
    };

    BedPlates();

    void render() override;
    void publish(std::vector<Plate> plates, const float* eye);

private:
    setting::Boolean show_distance_{*this, "show_distance", "Show distance", true};

    std::mutex mutex_;
    std::vector<Plate> plates_;
    float eye_[3]{};
    std::chrono::steady_clock::time_point published_at_{};
};

}
