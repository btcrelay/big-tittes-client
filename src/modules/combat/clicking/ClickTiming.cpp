#include "modules/combat/clicking/ClickTiming.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace bigtittes::engine::hook::impl::auto_clicker {
namespace {

constexpr long long kMinDrift = 1200;
constexpr long long kMaxDrift = 3200;
constexpr long long kMinTarget = 30000;
constexpr long long kMaxTarget = 90000;
constexpr long long kIdleReset = 1200;
constexpr double kMaxFatigue = 0.4;
constexpr float kJitterOffset = 7.0F;

std::uint64_t mix(std::uint64_t seed) {
    seed = (seed ^ (seed >> 30)) * 0xBF58476D1CE4E5B9ULL;
    seed = (seed ^ (seed >> 27)) * 0x94D049BB133111EBULL;
    return seed ^ (seed >> 31);
}

double midpoint(double first, double second) {
    return (first + second) * 0.5;
}

}

TimingState::TimingState(std::uint64_t seed)
    : random_(mix(seed ^ 0x9E3779B97F4A7C15ULL)),
      salt_(mix(mix(seed ^ 0x9E3779B97F4A7C15ULL) + 0xD1B54A32D192ED03ULL)) {
}

double TimingState::uniform() {
    return std::uniform_real_distribution<double>(0.0, 1.0)(random_);
}

int TimingState::below(int bound) {
    return bound <= 0 ? 0 : std::uniform_int_distribution<int>(0, bound - 1)(random_);
}

double TimingState::normal() {
    double sum = 0.0;
    for (int index = 0; index < 6; ++index) {
        sum += uniform();
    }
    return (sum - 3.0) * 1.22474487139;
}

double TimingState::click_noise() {
    const double sample = normal();
    const double roll = uniform();
    if (roll < 0.12) {
        return (uniform() - 0.5) * 3.0;
    }
    if (roll < 0.17) {
        return sample * (1.4 + uniform() * 0.6);
    }
    return sample;
}

long long TimingState::random_duration(long long now, long long minimum, long long maximum) {
    const long long time_component = static_cast<long long>((static_cast<std::uint64_t>(now) ^ salt_) & 0xFFFFULL);
    const long long range = maximum - minimum + 1;
    return minimum + (std::llabs(time_component) + below(static_cast<int>(range))) % range;
}

void TimingState::schedule_drift(long long now) {
    next_drift_ = now + random_duration(now, kMinDrift, kMaxDrift);
}

void TimingState::schedule_target(long long now) {
    next_target_ = now + random_duration(now, kMinTarget, kMaxTarget);
}

void TimingState::initialize(long long now) {
    schedule_drift(now);
    schedule_target(now);
    target_offset_ = (uniform() * 2.0 - 1.0) * 0.75;
    target_cps_ = std::clamp(midpoint(minimum_cps_, maximum_cps_) + target_offset_, minimum_cps_, maximum_cps_);
}

void TimingState::configure(int minimum_cps, int maximum_cps) {
    const double raw_minimum = std::max(0, minimum_cps);
    const double raw_maximum = std::max(raw_minimum, static_cast<double>(maximum_cps));
    const double scaled_minimum = std::max(0.5, raw_minimum * 1.5);
    const double scaled_maximum = std::max(0.5, raw_maximum * 1.5);
    minimum_cps_ = scaled_minimum;
    maximum_cps_ = std::max(scaled_minimum + 0.1, scaled_maximum);
    if (!initialized_) {
        target_cps_ = midpoint(minimum_cps_, maximum_cps_);
        current_cps_ = std::clamp(target_cps_ + normal() * 0.25, minimum_cps_, maximum_cps_);
    }
}

long long TimingState::next_delay(long long now) {
    if (!initialized_) {
        initialized_ = true;
        initialize(now);
        last_click_ = now;
    }
    const long long idle = last_click_ == 0 ? 0 : now - last_click_;
    if (idle >= kIdleReset) {
        const double recovery = static_cast<double>(std::min(5000LL, idle)) / 10.0;
        fatigue_ = std::max(0.0, fatigue_ - 0.004 * recovery);
        burst_remaining_ = uniform() < 0.7 ? 2 + below(4) : 0;
        repeat_delay_chance_ = 0.03 + uniform() * 0.06;
        pause_chance_offset_ = uniform() * 0.04;
    }
    if (++clicks_since_variation_ > 80 + below(120)) {
        repeat_delay_chance_ = 0.03 + uniform() * 0.06;
        pause_chance_offset_ = uniform() * 0.04;
        clicks_since_variation_ = 0;
    }
    if (now >= next_drift_) {
        current_cps_ += 0.25 * (target_cps_ - current_cps_) + 0.45 * normal();
        if (uniform() < 0.03) {
            current_cps_ += (uniform() - 0.5) * 1.2;
        }
        current_cps_ = std::clamp(current_cps_, minimum_cps_, maximum_cps_);
        schedule_drift(now);
    }
    if (now >= next_target_) {
        target_offset_ = (uniform() * 2.0 - 1.0) * 0.75;
        target_cps_ = std::clamp(midpoint(minimum_cps_, maximum_cps_) + target_offset_, minimum_cps_, maximum_cps_);
        schedule_target(now);
    }
    const bool burst = burst_remaining_ > 0;
    double cps = current_cps_;
    if (burst) {
        cps *= 1.0 + 0.05 * (0.4 + 0.8 * uniform());
        --burst_remaining_;
    }
    cps *= 1.0 - std::min(kMaxFatigue, fatigue_);
    cps = std::clamp(cps, minimum_cps_, maximum_cps_);

    const double base = 1000.0 / cps;
    const double multiplier = std::exp(0.24 * click_noise());
    const int micro_jitter = 35 + (below(11) - 5);
    double delay = base * multiplier + below(std::max(1, micro_jitter) + 1);
    if (burst) {
        delay += below(15);
    }
    if (previous_delay_ > 0 && uniform() < repeat_delay_chance_) {
        delay = static_cast<double>(previous_delay_ + below(7) - 3);
    }
    if (uniform() < 0.07) {
        delay *= 0.7 + uniform() * 0.2;
    }
    const double pause_chance = std::min(0.04 + 0.12 * fatigue_ + pause_chance_offset_, 0.18);
    if (uniform() < pause_chance) {
        delay += 50 + below(101);
    }
    fatigue_ = std::min(kMaxFatigue, fatigue_ + 0.015);
    last_click_ = now;
    previous_delay_ = static_cast<long long>(std::max(1.0, delay));
    return previous_delay_;
}

ClickEngine::ClickEngine()
    : timing_(std::random_device{}() ^ (static_cast<std::uint64_t>(std::random_device{}()) << 32)) {
}

int ClickEngine::below(int bound) {
    return bound <= 0 ? 0 : std::uniform_int_distribution<int>(0, bound - 1)(random_);
}

long long ClickEngine::next_delay(int minimum_cps, int maximum_cps, int randomization, long long now) {
    const int range = maximum_cps - minimum_cps;
    int selected = range <= 0 ? minimum_cps : below(range) + minimum_cps + 1;
    if (randomization == 0) {
        last_delay_ = 1000 / std::max(1, selected);
        return last_delay_;
    }
    if (selected == 0) {
        selected = 1;
    }
    if (randomization == 1) {
        return legacy_delay(selected);
    }
    timing_.configure(minimum_cps, maximum_cps);
    return timing_.next_delay(now);
}

long long ClickEngine::legacy_delay(int selected_cps) {
    if (!burst_active_) {
        last_delay_ = 1000 / selected_cps;
        if (below(4) == 1) {
            burst_active_ = true;
            burst_length_ = 1 + below(5);
        } else if (below(10) != 1 && below(10) == 1) {
            burst_active_ = true;
            burst_length_ = 5 + below(10);
        }
    }
    if (burst_active_ && ++burst_clicks_ >= burst_length_) {
        burst_clicks_ = 0;
        burst_active_ = false;
    }
    if (below(48) % (fast_phase_ ? 6 : 10) == 0 && !burst_active_) {
        last_delay_ += below(45) + 40;
    }
    if (fast_phase_) {
        if (++fast_phase_clicks_ >= configured_fast_length_) {
            slow_phase_length_ = 75 + below(125);
            fast_phase_ = false;
            fast_phase_clicks_ = 0;
        }
        return last_delay_ + (below(5) == 3 ? 50 : 25);
    }
    if (++slow_phase_clicks_ >= slow_phase_length_) {
        fast_phase_ = true;
        configured_fast_length_ = 7 + below(8);
        slow_phase_clicks_ = 0;
    }
    return last_delay_;
}

void ClickEngine::generate_jitter() {
    horizontal_offset_ = std::uniform_real_distribution<double>(-kJitterOffset, kJitterOffset)(random_);
    vertical_offset_ = std::uniform_real_distribution<double>(-kJitterOffset, kJitterOffset)(random_);
    remaining_steps_ = jitter_steps_ = (std::abs(horizontal_offset_) + std::abs(vertical_offset_)) * 0.45;
}

void ClickEngine::update_jitter() {
    if (remaining_steps_ > 0.0 && jitter_steps_ > 0.0) {
        pending_yaw_ += static_cast<float>(horizontal_offset_ / jitter_steps_);
        pending_pitch_ += static_cast<float>(vertical_offset_ / jitter_steps_);
        remaining_steps_ -= 1.0;
        return;
    }
    pending_yaw_ -= std::trunc(pending_yaw_);
    pending_pitch_ -= std::trunc(pending_pitch_);
}

ClickEngine::Jitter ClickEngine::take_jitter() {
    const Jitter result{static_cast<int>(pending_yaw_), static_cast<int>(-pending_pitch_)};
    pending_yaw_ -= std::trunc(pending_yaw_);
    pending_pitch_ -= std::trunc(pending_pitch_);
    return result;
}

}
