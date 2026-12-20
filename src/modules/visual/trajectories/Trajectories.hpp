#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Color.hpp"

#include <array>
#include <mutex>
#include <vector>

namespace bigtittes::client::feature::impl::visual {

class Trajectories final : public Base {
public:
    // which plane the impact cross lies in, from the face it landed on
    enum class Plane { xz, xy, yz };

    // the path as the game thread last traced it
    struct Shown {
        bool valid = false;
        std::vector<std::array<float, 3>> points;
        // an entity was in the way the frame before, the path takes the trajectory colour
        bool entity_hit_last_frame = false;
        bool hit = false;
        bool hit_entity = false;
        Plane plane = Plane::xz;
    };

    Trajectories();

    void render() override;
    void publish(Shown shown);

    [[nodiscard]] bool ghost_bow_charge() const {
        return ghost_bow_charge_.value();
    }

private:
    setting::Color aiming_color_{*this, "aiming_color", "Aiming Color", {1.0F, 1.0F, 1.0F, 1.0F}};
    setting::Color trajectory_color_{*this, "trajectory_color", "Trajectory Color", {1.0F, 0.0F, 0.0F, 1.0F}};
    setting::Color target_color_{*this, "target_color", "Target Color", {0.0F, 0.0F, 1.0F, 1.0F}};
    setting::Boolean ghost_bow_charge_{*this, "ghost_bow_charge", "Ghost Bow Charge", false};

    std::mutex mutex_;
    Shown shown_;
};

}
