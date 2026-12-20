#pragma once

#include <cstdint>
#include <random>

namespace bigtittes::engine::hook::impl::auto_clicker {

class TimingState {
public:
    explicit TimingState(std::uint64_t seed);

    void configure(int minimum_cps, int maximum_cps);
    [[nodiscard]] long long next_delay(long long now);

private:
    [[nodiscard]] double uniform();
    [[nodiscard]] int below(int bound);
    [[nodiscard]] double normal();
    [[nodiscard]] double click_noise();
    [[nodiscard]] long long random_duration(long long now, long long minimum, long long maximum);
    void schedule_drift(long long now);
    void schedule_target(long long now);
    void initialize(long long now);

    std::mt19937_64 random_;
    std::uint64_t salt_;
    double current_cps_ = 0.0;
    long long previous_delay_ = 0;
    double target_cps_ = 0.0;
    bool initialized_ = false;
    double target_offset_ = 0.0;
    double pause_chance_offset_ = 0.0;
    double repeat_delay_chance_ = 0.06;
    double minimum_cps_ = 0.0;
    double maximum_cps_ = 0.0;
    long long next_drift_ = 0;
    double fatigue_ = 0.0;
    int clicks_since_variation_ = 0;
    int burst_remaining_ = 0;
    long long last_click_ = 0;
    long long next_target_ = 0;
};

class ClickEngine {
public:
    ClickEngine();

    [[nodiscard]] long long next_delay(int minimum_cps, int maximum_cps, int randomization, long long now);
    void generate_jitter();
    void update_jitter();
    struct Jitter {
        int yaw;
        int pitch;
    };
    [[nodiscard]] Jitter take_jitter();

private:
    [[nodiscard]] long long legacy_delay(int selected_cps);
    [[nodiscard]] int below(int bound);

    std::mt19937 random_{std::random_device{}()};
    TimingState timing_;
    long long last_delay_ = 0;
    bool burst_active_ = false;
    int burst_length_ = 0;
    int burst_clicks_ = 0;
    bool fast_phase_ = true;
    int fast_phase_clicks_ = 0;
    int configured_fast_length_ = 0;
    int slow_phase_length_ = 0;
    int slow_phase_clicks_ = 0;
    double horizontal_offset_ = 0.0;
    double vertical_offset_ = 0.0;
    double jitter_steps_ = 0.0;
    double remaining_steps_ = 0.0;
    float pending_yaw_ = 0.0F;
    float pending_pitch_ = 0.0F;
};

}
