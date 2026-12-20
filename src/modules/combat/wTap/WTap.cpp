#include "modules/combat/wTap/WTap.hpp"

#include "modules/Manager.hpp"
#include "engine/math/Random.hpp"

#include <algorithm>
#include <random>

namespace bigtittes::client::feature::impl::combat {
namespace {

constexpr auto kGameTick = std::chrono::milliseconds(50);

std::chrono::milliseconds milliseconds_of(double value) {
    return std::chrono::milliseconds(static_cast<long long>(value));
}

}

WTap::WTap() : Base("combat.wtap", "WTap", Category::combat) {
    describe("Resets your sprint when hitting to deal more knockback");
    chance_.describe("Chance of WTapping when hitting a target");
    release_delay_.describe("Delay before releasing W key after hitting a target");
    repress_delay_.describe("Delay before re-pressing W key after releasing it");
    select_hits_.describe("Only WTap when the target is vulnerable");
}

bool WTap::should_trigger() const {
    std::mt19937& engine = bigtittes::engine::logic::random_engine();
    return chance_.value() >= std::uniform_real_distribution<double>(0.0, 100.0)(engine);
}

void WTap::on_hit(bool vulnerable) {
    if (!is_enabled() || release_pending_ || repress_pending_) {
        return;
    }
    if (select_hits_.value() && !vulnerable) {
        return;
    }
    if (should_trigger()) {
        release_pending_ = true;
        release_timer_ = Clock::now();
    }
}

bool WTap::forward_released() {
    const auto now = Clock::now();
    if (release_pending_ && now - release_timer_ >= milliseconds_of(release_delay_.value())) {
        release_pending_ = false;
        repress_pending_ = true;
        repress_timer_ = now;
    }
    if (repress_pending_ &&
        now - repress_timer_ >= std::max<Clock::duration>(milliseconds_of(repress_delay_.value()), kGameTick)) {
        repress_pending_ = false;
    }
    return repress_pending_;
}

void WTap::on_disable() {
    release_pending_ = false;
    repress_pending_ = false;
}

std::string WTap::detailed_suffix() const {
    return release_delay_.display();
}

const Registration<WTap> registration;

}
