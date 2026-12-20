#pragma once

#include <cstdint>
#include <random>

namespace bigtittes::engine::hook::impl::aim_assist {

class Adaptive {
public:
    struct Frame {
        float eye[3]{};
        float motion[3]{};
        bool on_ground = false;
        float yaw = 0.0F;
        float pitch = 0.0F;
        float low[3]{};
        float high[3]{};
        float center[3]{};
        float target_motion[3]{};
        float distance = 0.0F;
        bool closest_area = false;
        bool aim_vertically = false;
        float horizontal_speed = 5.0F;
        float vertical_speed = 5.0F;
        float sensitivity = 0.5F;
    };

    struct Output {
        float yaw = 0.0F;
        float pitch = 0.0F;
    };

    void reset();
    void update(const Frame& frame, float delta_time);
    [[nodiscard]] Output take(float sensitivity);

private:
    void resolve_aim(const Frame& frame, double& x, double& y, double& z);
    float pitch_drift(float player_pitch, float delta_time, double now);

    float pitch_velocity_ = 0.0F;
    float last_yaw_diff_ = 0.0F;
    double predicted_x_ = 0.0;
    double predicted_y_ = 0.0;
    double predicted_z_ = 0.0;
    float pending_pitch_ = 0.0F;
    bool aim_point_initialized_ = false;
    float air_factor_ = 0.0F;
    bool prediction_initialized_ = false;
    double last_ground_eye_y_ = 0.0;
    float last_player_pitch_ = 0.0F;
    float pitch_bias_ = 0.0F;
    float pending_yaw_ = 0.0F;
    float overshoot_ = 0.0F;
    float drift_pos_ = 0.0F;
    double lead_y_ = 0.0;
    double lead_x_ = 0.0;
    double lead_z_ = 0.0;
    double drift_next_ = 0.0;
    float pitch_flick_ticks_ = 0.0F;
    float last_pitch_sign_ = 0.0F;
    float aim_strength_ = 0.0F;
    double aim_x_ = 0.0;
    double aim_y_ = 0.0;
    double aim_z_ = 0.0;
    float drift_velocity_ = 0.0F;
    float yaw_accel_ = 0.0F;
    float vertical_velocity_ = 0.0F;
    float yaw_bias_ = 0.0F;
    double noise_start_ = 0.0;
    float last_target_pitch_ = 0.0F;
    double last_eye_y_ = 0.0;
    float drift_target_ = 0.0F;
    float last_yaw_sign_ = 0.0F;
    float drift_noise_ = 0.0F;
    float last_player_yaw_ = 0.0F;
    float yaw_flick_ticks_ = 0.0F;
    float pitch_accel_ = 0.0F;
    float last_target_yaw_ = 0.0F;
    float yaw_velocity_ = 0.0F;
    float last_pitch_diff_ = 0.0F;
    bool initialized_ = false;
    double clock_ = 0.0;
    std::mt19937 random_{std::random_device{}()};
};

}
