#include "modules/combat/aimAssist/Adaptive.hpp"

#include "engine/math/Angle.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace bigtittes::engine::hook::impl::aim_assist {
namespace {

constexpr float kRadians = logic::kDegreesPerRadian;
// keeps the closest point off the hitbox edge, so diagonal angles don't aim at the corner beside the body
constexpr double kInset = 0.12;

float lerp(float factor, float start, float end) {
    return start + factor * (end - start);
}

float smooth_step(float edge_start, float edge_end, float value) {
    const float normalized = std::clamp((value - edge_start) / (edge_end - edge_start), 0.0F, 1.0F);
    return normalized * normalized * (3.0F - 2.0F * normalized);
}

float sign(float value) {
    return static_cast<float>((value > 0.0F) - (value < 0.0F));
}

double seconds_now() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

float mouse_unit(float sensitivity) {
    const float base = sensitivity * 0.6F + 0.2F;
    return base * base * base * 8.0F * 0.15F;
}

}

void Adaptive::reset() {
    *this = Adaptive{};
    noise_start_ = seconds_now();
}

void Adaptive::resolve_aim(const Frame& frame, double& x, double& y, double& z) {
    const double min_y = frame.low[1];
    const double max_y = frame.high[1];
    const double center_y = min_y + (max_y - min_y) * 0.65;
    const double airborne = std::min(0.85, static_cast<double>(air_factor_));
    const double eye_offset = 0.1 + airborne;
    const double eye_aligned = std::clamp(frame.eye[1] - eye_offset, min_y + 0.01, max_y - 0.01);
    const double center_blend = std::clamp(airborne / 0.55, 0.0, 1.0);
    double target_y = eye_aligned + (center_y - eye_aligned) * center_blend;
    target_y = std::clamp(target_y, min_y + 0.01, max_y - 0.01);
    if (!frame.closest_area) {
        x = frame.center[0];
        y = target_y;
        z = frame.center[2];
        return;
    }
    double closest[3];
    for (int axis = 0; axis < 3; ++axis) {
        const double inset = axis == 1 ? 0.0 : kInset;
        closest[axis] = std::clamp(static_cast<double>(frame.eye[axis]), frame.low[axis] + inset,
                                   std::max(frame.low[axis] + inset, frame.high[axis] - inset));
    }
    double closest_y = std::clamp(closest[1] - eye_offset, min_y + 0.01, max_y - 0.01);
    closest_y += (center_y - closest_y) * center_blend;
    closest_y = std::clamp(closest_y, min_y + 0.01, max_y - 0.01);
    x = closest[0];
    y = closest_y;
    z = closest[2];
    if (prediction_initialized_) {
        x = predicted_x_ + (x - predicted_x_) * 0.35;
        y = predicted_y_ + (y - predicted_y_) * 0.35;
        z = predicted_z_ + (z - predicted_z_) * 0.35;
    }
    predicted_x_ = x;
    predicted_y_ = y;
    predicted_z_ = z;
    prediction_initialized_ = true;
}

float Adaptive::pitch_drift(float player_pitch, float delta_time, double now) {
    const float strength = 0.65F + 0.35F * aim_strength_;
    if (drift_next_ == 0.0 || now >= drift_next_) {
        const float amplitude = lerp(strength, 0.05F, 0.15F);
        const float correction = player_pitch > 22.0F ? -0.18F : (player_pitch < -22.0F ? 0.18F : 0.0F);
        drift_target_ = std::clamp(
            (std::uniform_real_distribution<float>(0.0F, 1.0F)(random_) * 2.0F - 1.0F) * amplitude + correction, -0.5F,
            0.5F);
        drift_next_ = now + (300.0 + std::uniform_int_distribution<int>(0, 419)(random_)) / 1000.0;
    }
    const float spring = lerp(strength, 2.0F, 5.0F);
    const float damping = std::pow(0.04F, delta_time);
    drift_velocity_ += (drift_target_ - drift_pos_) * spring * delta_time;
    drift_velocity_ *= damping;
    drift_pos_ += drift_velocity_ * delta_time;
    const float position_limit = lerp(strength, 0.45F, 0.8F);
    if (drift_pos_ > position_limit) {
        drift_pos_ = position_limit;
        drift_velocity_ = std::min(0.0F, drift_velocity_);
    } else if (drift_pos_ < -position_limit) {
        drift_pos_ = -position_limit;
        drift_velocity_ = std::max(0.0F, drift_velocity_);
    }
    drift_noise_ += (std::uniform_real_distribution<float>(0.0F, 1.0F)(random_) * 2.0F - 1.0F - drift_noise_) *
        std::clamp(delta_time * 5.0F, 0.02F, 0.18F);
    const auto elapsed = static_cast<float>(now - noise_start_);
    const float noise =
        static_cast<float>(std::sin(elapsed * 8.7 + 0.4) * 0.35 + std::sin(elapsed * 13.1 + 2.2) * 0.22 +
                           std::sin(elapsed * 19.6 + 1.1) * 0.12 + drift_noise_ * 0.3F);
    const float restoring = -drift_pos_ * lerp(strength, 1.4F, 3.0F);
    const float output = drift_velocity_ * 0.25F + restoring + noise * lerp(strength, 0.35F, 0.9F);
    const float limit =
        lerp(strength, 0.25F, 0.55F) * (1.0F - 0.85F * smooth_step(72.0F, 88.0F, std::abs(player_pitch)));
    return std::clamp(output, -limit, limit);
}

void Adaptive::update(const Frame& frame, float delta_time) {
    if (noise_start_ == 0.0) {
        noise_start_ = seconds_now();
    }
    const double now = seconds_now();
    double resolved_x = 0.0;
    double resolved_y = 0.0;
    double resolved_z = 0.0;
    resolve_aim(frame, resolved_x, resolved_y, resolved_z);

    const double target_motion_x = frame.target_motion[0];
    const double target_motion_y = frame.target_motion[1];
    const double target_motion_z = frame.target_motion[2];
    const double relative_x = target_motion_x - frame.motion[0];
    const double relative_y = target_motion_y - frame.motion[1];
    const double relative_z = target_motion_z - frame.motion[2];
    const double lead_target_x = target_motion_x + relative_x * 0.08;
    const double lead_target_y = target_motion_y + relative_y * 0.1;
    const double lead_target_z = target_motion_z + relative_z * 0.08;
    if (!aim_point_initialized_) {
        aim_x_ = resolved_x;
        aim_y_ = resolved_y;
        aim_z_ = resolved_z;
        lead_x_ = lead_target_x;
        lead_y_ = lead_target_y;
        lead_z_ = lead_target_z;
        aim_point_initialized_ = true;
    }
    const double target_speed = std::sqrt(target_motion_x * target_motion_x + target_motion_z * target_motion_z);
    const double relative_speed = std::sqrt(relative_x * relative_x + relative_z * relative_z);
    const double distance = frame.distance;
    const double base_smoothing = frame.closest_area ? 0.3 : 0.28;
    const double aim_smoothing = std::clamp(base_smoothing + std::min(0.35, relative_speed * 0.5), 0.08, 0.75);
    const double lead_scale = target_speed + relative_speed * 0.25;
    const double lead_smoothing = std::clamp(0.18 + std::min(0.42, lead_scale * 0.72), 0.12, 0.68);
    const double frame_scale = std::clamp(static_cast<double>(delta_time) * 60.0, 0.45, 2.4);
    const double aim_blend = 1.0 - std::pow(1.0 - aim_smoothing, frame_scale);
    const double lead_blend = 1.0 - std::pow(1.0 - lead_smoothing, frame_scale);
    aim_x_ += (resolved_x - aim_x_) * aim_blend;
    aim_y_ += (resolved_y - aim_y_) * aim_blend;
    aim_z_ += (resolved_z - aim_z_) * aim_blend;
    lead_x_ += (lead_target_x - lead_x_) * lead_blend;
    lead_y_ += (lead_target_y - lead_y_) * lead_blend;
    lead_z_ += (lead_target_z - lead_z_) * lead_blend;

    const double lag_x = resolved_x - aim_x_;
    const double lag_z = resolved_z - aim_z_;
    if (std::sqrt(lag_x * lag_x + lag_z * lag_z) > 0.3 + target_speed * 1.3 + relative_speed * 0.4) {
        aim_x_ = resolved_x;
        aim_y_ = resolved_y;
        aim_z_ = resolved_z;
        lead_x_ = lead_target_x;
        lead_y_ = lead_target_y;
        lead_z_ = lead_target_z;
    }

    double lead_amount = 0.35 + distance * 0.045 + target_speed * 0.95 + std::min(0.18, relative_speed * 0.12);
    lead_amount = std::clamp(lead_amount, 0.1, 1.05);
    lead_amount *= 0.3 + 0.7 * std::clamp((distance - 0.8) / 2.5, 0.0, 1.0);
    lead_amount = std::max(0.05, lead_amount);

    const double eye_y = frame.eye[1];
    float measured_vertical = 0.0F;
    if (initialized_ && last_eye_y_ != 0.0) {
        measured_vertical = static_cast<float>((eye_y - last_eye_y_) / delta_time);
    }
    vertical_velocity_ += (measured_vertical - vertical_velocity_) * 0.65F;
    last_eye_y_ = eye_y;
    if (frame.on_ground) {
        last_ground_eye_y_ = eye_y;
        air_factor_ *= 0.35F;
    } else {
        if (last_ground_eye_y_ == 0.0) {
            last_ground_eye_y_ = eye_y;
        }
        const double airborne_height = std::max(0.0, eye_y - last_ground_eye_y_);
        const auto velocity_air =
            static_cast<float>(std::min(0.7, std::max(0.0, static_cast<double>(vertical_velocity_)) * 0.34));
        const auto height_air = static_cast<float>(std::min(0.82, airborne_height * 0.58));
        air_factor_ = std::max(air_factor_ * 0.92F, std::max(velocity_air, height_air));
    }

    const double vertical_delta = aim_y_ - eye_y;
    const double vertical_offset_scale = std::clamp(std::abs(vertical_delta) / 0.7, 0.0, 1.0);
    const double vertical_lead_amount = std::min(lead_amount, 0.7 + distance * 0.04);
    double vertical_lead = lead_y_ * vertical_lead_amount * (0.28 + 0.52 * vertical_offset_scale);
    const double vertical_lead_limit = 0.16 + distance * 0.055;
    vertical_lead = std::clamp(vertical_lead, -vertical_lead_limit, vertical_lead_limit);
    // the aim point is smoothed behind the target, lead it horizontally too or a strafing target is always missed
    // on the side it comes from
    const double horizontal_lead_limit = 0.25 + distance * 0.05;
    const double lead_dx = std::clamp(lead_x_ * lead_amount, -horizontal_lead_limit, horizontal_lead_limit);
    const double lead_dz = std::clamp(lead_z_ * lead_amount, -horizontal_lead_limit, horizontal_lead_limit);
    const double aim_delta_x = aim_x_ + lead_dx - frame.eye[0];
    const double aim_delta_z = aim_z_ + lead_dz - frame.eye[2];
    const double aim_delta_y = aim_y_ + vertical_lead - eye_y;
    const double horizontal = std::sqrt(aim_delta_x * aim_delta_x + aim_delta_z * aim_delta_z);
    float target_yaw = static_cast<float>(std::atan2(-aim_delta_x, aim_delta_z)) * kRadians;
    float target_pitch = -static_cast<float>(std::atan2(aim_delta_y, std::max(horizontal, 1.0e-4))) * kRadians;

    if (initialized_) {
        const float yaw_change = std::abs(logic::wrap_degrees(target_yaw - last_target_yaw_));
        const float pitch_change = std::abs(logic::wrap_degrees(target_pitch - last_target_pitch_));
        const float abrupt_threshold = frame.closest_area ? 20.0F : 12.0F;
        const float abrupt = std::clamp((std::max(yaw_change, pitch_change) - abrupt_threshold) / 50.0F, 0.0F, 1.0F);
        overshoot_ = std::max(overshoot_, abrupt);
        if (abrupt > 0.3F) {
            aim_strength_ *= 0.3F;
            aim_x_ = resolved_x;
            aim_y_ = resolved_y;
            aim_z_ = resolved_z;
        }
        float max_yaw_rate =
            (120.0F + static_cast<float>(relative_speed * 700.0)) * (1.0F + std::min(2.0F, yaw_change / 60.0F));
        float max_pitch_rate =
            (95.0F + static_cast<float>(std::abs(lead_y_) * 550.0)) * (1.0F + std::min(2.0F, pitch_change / 60.0F));
        max_yaw_rate *= 1.0F + smooth_step(10.0F, 35.0F, std::abs(logic::wrap_degrees(target_yaw - frame.yaw))) * 1.5F;
        max_yaw_rate = std::clamp(max_yaw_rate, 90.0F, 1080.0F);
        max_pitch_rate = std::clamp(max_pitch_rate, 70.0F, 500.0F);
        const float yaw_step = std::clamp(logic::wrap_degrees(target_yaw - last_target_yaw_),
                                          -max_yaw_rate * delta_time, max_yaw_rate * delta_time);
        const float pitch_step = std::clamp(logic::wrap_degrees(target_pitch - last_target_pitch_),
                                            -max_pitch_rate * delta_time, max_pitch_rate * delta_time);
        target_yaw = last_target_yaw_ + yaw_step;
        target_pitch = last_target_pitch_ + pitch_step;
    }
    overshoot_ *= std::pow(0.02F, delta_time);
    if (overshoot_ < 0.01F) {
        overshoot_ = 0.0F;
    }
    const float overshoot_multiplier = 1.0F + 3.0F * overshoot_;
    const float yaw_error = logic::wrap_degrees(target_yaw - frame.yaw);
    float pitch_error = logic::wrap_degrees(target_pitch - frame.pitch);
    if (!frame.aim_vertically) {
        pitch_error = 0.0F;
    }
    const float abs_yaw_error = std::abs(yaw_error);
    const float abs_pitch_error = std::abs(pitch_error);
    const float combined_error = std::sqrt(abs_yaw_error * abs_yaw_error + abs_pitch_error * abs_pitch_error);
    float desired_strength = 1.0F - smooth_step(1.5F, 8.0F, combined_error);
    if (initialized_) {
        const float closing_speed = -(abs_yaw_error - std::abs(last_yaw_diff_)) / delta_time;
        desired_strength = std::clamp(desired_strength + std::clamp(closing_speed / 20.0F, -0.3F, 0.3F), 0.0F, 1.0F);
    }
    const float strength_blend = desired_strength > aim_strength_ ? std::clamp(delta_time * 3.0F, 0.01F, 0.25F)
                                                                  : std::clamp(delta_time * 20.0F, 0.05F, 0.8F);
    aim_strength_ += (desired_strength - aim_strength_) * strength_blend;
    const float strength = aim_strength_;

    float target_yaw_rate = 0.0F;
    float target_pitch_rate = 0.0F;
    float player_yaw_rate = 0.0F;
    float player_pitch_rate = 0.0F;
    if (initialized_) {
        player_yaw_rate = logic::wrap_degrees(frame.yaw - last_player_yaw_) / delta_time;
        player_pitch_rate = logic::wrap_degrees(frame.pitch - last_player_pitch_) / delta_time;
        const float accel_blend = std::clamp(delta_time * 12.0F, 0.05F, 0.45F);
        yaw_accel_ += (logic::wrap_degrees(target_yaw - last_target_yaw_) / delta_time - yaw_accel_) * accel_blend;
        pitch_accel_ +=
            (logic::wrap_degrees(target_pitch - last_target_pitch_) / delta_time - pitch_accel_) * accel_blend;
        target_yaw_rate = yaw_accel_;
        target_pitch_rate = pitch_accel_;
    }
    const float horizontal_speed = frame.horizontal_speed * 0.75F;
    const float vertical_speed = frame.vertical_speed * 0.75F;
    const float horizontal_speed_factor = std::clamp((horizontal_speed - 10.0F) / 90.0F, 0.0F, 1.0F);
    const float vertical_speed_factor = std::clamp((vertical_speed - 10.0F) / 90.0F, 0.0F, 1.0F);
    if (sign(yaw_error) != sign(last_yaw_diff_) && std::abs(yaw_error) > 0.1F && std::abs(last_yaw_diff_) > 0.1F) {
        yaw_bias_ *= 0.3F;
    }
    if (sign(pitch_error) != sign(last_pitch_diff_) && std::abs(pitch_error) > 0.1F &&
        std::abs(last_pitch_diff_) > 0.1F) {
        pitch_bias_ *= 0.3F;
    }
    const float squared_strength = strength * strength;
    yaw_bias_ += yaw_error * delta_time * squared_strength * (1.0F - horizontal_speed_factor);
    pitch_bias_ += pitch_error * delta_time * squared_strength * (1.0F - vertical_speed_factor);
    const float retention = 1.0F - (1.0F - strength) * std::clamp(delta_time * 5.0F, 0.0F, 0.5F);
    yaw_bias_ *= retention;
    pitch_bias_ *= retention;
    const float yaw_bias_limit = 15.0F * (1.0F - horizontal_speed_factor * 0.9F);
    const float pitch_bias_limit = 10.0F * (1.0F - vertical_speed_factor * 0.9F);
    yaw_bias_ = std::clamp(yaw_bias_, -yaw_bias_limit, yaw_bias_limit);
    pitch_bias_ = std::clamp(pitch_bias_, -pitch_bias_limit, pitch_bias_limit);

    const float yaw_error_velocity = initialized_ ? (yaw_error - last_yaw_diff_) / delta_time : 0.0F;
    const float pitch_error_velocity = initialized_ ? (pitch_error - last_pitch_diff_) / delta_time : 0.0F;
    yaw_velocity_ = yaw_velocity_ * 0.85F + yaw_error_velocity * 0.15F;
    pitch_velocity_ = pitch_velocity_ * 0.85F + pitch_error_velocity * 0.15F;

    const float flick_threshold = frame.closest_area ? 1.5F : 0.5F;
    const float yaw_sign = sign(yaw_error);
    yaw_flick_ticks_ = yaw_sign != last_yaw_sign_ && std::abs(yaw_error) > flick_threshold
        ? std::min(yaw_flick_ticks_ + 1.0F, 8.0F)
        : std::max(0.0F, yaw_flick_ticks_ - delta_time * 3.0F);
    last_yaw_sign_ = yaw_sign;
    const float pitch_sign = sign(pitch_error);
    pitch_flick_ticks_ = pitch_sign != last_pitch_sign_ && std::abs(pitch_error) > flick_threshold
        ? std::min(pitch_flick_ticks_ + 1.0F, 8.0F)
        : std::max(0.0F, pitch_flick_ticks_ - delta_time * 3.0F);
    last_pitch_sign_ = pitch_sign;
    const float yaw_flick = std::clamp(yaw_flick_ticks_ / 5.0F, 0.0F, 1.0F);
    const float pitch_flick = std::clamp(pitch_flick_ticks_ / 5.0F, 0.0F, 1.0F);

    const float limited_horizontal = std::min(horizontal_speed, 10.0F);
    const float limited_vertical = std::min(vertical_speed, 10.0F);
    float horizontal_gain_input = (limited_horizontal - 1.0F) / 9.0F;
    float vertical_gain_input = (limited_vertical - 1.0F) / 9.0F;
    horizontal_gain_input *= horizontal_gain_input;
    vertical_gain_input *= vertical_gain_input;
    const float horizontal_gain = 0.15F + 0.85F * std::clamp(horizontal_gain_input, 0.0F, 1.0F);
    const float vertical_gain = 0.15F + 0.85F * std::clamp(vertical_gain_input, 0.0F, 1.0F);
    float yaw_error_gain = lerp(strength, 8.0F, 2.5F + limited_horizontal * 0.15F) * horizontal_gain;
    float pitch_error_gain = lerp(strength, 7.0F, 2.2F + limited_vertical * 0.13F) * vertical_gain;
    const float yaw_bias_gain = lerp(strength, 0.15F, 0.8F + limited_horizontal * 0.04F) * horizontal_gain;
    const float pitch_bias_gain = lerp(strength, 0.12F, 0.65F + limited_vertical * 0.035F) * vertical_gain;
    float yaw_velocity_gain = lerp(strength, 0.08F, 0.25F) * horizontal_gain;
    float pitch_velocity_gain = lerp(strength, 0.06F, 0.2F) * vertical_gain;
    const float target_yaw_rate_gain = (0.85F + limited_horizontal * 0.015F) * horizontal_gain;
    const float target_pitch_rate_gain = (0.82F + limited_vertical * 0.013F) * vertical_gain;
    const float player_yaw_compensation = lerp(strength, 0.1F, 0.3F);
    const float player_pitch_compensation = lerp(strength, 0.08F, 0.25F);
    yaw_error_gain *= 1.0F - 0.6F * yaw_flick;
    yaw_velocity_gain *= 1.0F + 2.0F * yaw_flick;
    pitch_error_gain *= 1.0F - 0.6F * pitch_flick;
    pitch_velocity_gain *= 1.0F + 2.0F * pitch_flick;

    float yaw_rate = yaw_error_gain * yaw_error + yaw_bias_gain * yaw_bias_ + yaw_velocity_gain * yaw_velocity_ +
        target_yaw_rate_gain * target_yaw_rate - player_yaw_compensation * player_yaw_rate;
    float pitch_rate = 0.0F;
    if (frame.aim_vertically) {
        pitch_rate = pitch_error_gain * pitch_error + pitch_bias_gain * pitch_bias_ +
            pitch_velocity_gain * pitch_velocity_ + target_pitch_rate_gain * target_pitch_rate -
            player_pitch_compensation * player_pitch_rate;
    } else {
        pitch_bias_ = 0.0F;
        pitch_velocity_ = 0.0F;
    }
    pitch_rate += pitch_drift(frame.pitch, delta_time, now);

    const float wide_yaw = smooth_step(8.0F, 40.0F, abs_yaw_error);
    const float wide_turn = 1.0F + wide_yaw * 2.5F;
    const float yaw_base_limit =
        (22.0F + limited_horizontal * 15.0F) * horizontal_gain * overshoot_multiplier * wide_turn;
    const float pitch_base_limit = (18.0F + limited_vertical * 13.0F) * vertical_gain * overshoot_multiplier;
    const float yaw_motion_limit =
        (std::abs(target_yaw_rate) * 0.4F + 18.0F) * (0.35F + horizontal_gain * 0.65F) * wide_turn;
    const float pitch_motion_limit = (std::abs(target_pitch_rate) * 0.38F + 14.0F) * (0.35F + vertical_gain * 0.65F);
    const float max_yaw_output =
        std::min(400.0F * overshoot_multiplier * wide_turn, std::max(yaw_base_limit, yaw_motion_limit));
    const float max_pitch_output =
        std::min(300.0F * overshoot_multiplier, std::max(pitch_base_limit, pitch_motion_limit));
    yaw_rate = std::clamp(yaw_rate, -max_yaw_output, max_yaw_output);
    pitch_rate = std::clamp(pitch_rate, -max_pitch_output, max_pitch_output);

    const float distance_scale = smooth_step(0.5F, 3.0F, static_cast<float>(distance));
    const float wide_base = lerp(wide_yaw, 0.15F, 0.65F);
    yaw_rate *= lerp(strength, wide_base + (1.0F - wide_base) * distance_scale, 0.4F + 0.6F * distance_scale);
    pitch_rate *= lerp(strength, 0.2F + 0.8F * distance_scale, 0.45F + 0.55F * distance_scale);

    const auto elapsed = now - noise_start_;
    const auto high_yaw = static_cast<float>(std::sin(elapsed * 62.83) * 0.4 + std::sin(elapsed * 47.12) * 0.25 +
                                             std::sin(elapsed * 78.54) * 0.15);
    const auto high_pitch =
        static_cast<float>(std::sin(elapsed * 56.55 + 1.3) * 0.35 + std::sin(elapsed * 43.98 + 0.7) * 0.2 +
                           std::sin(elapsed * 72.26 + 2.1) * 0.12);
    const auto medium_yaw = static_cast<float>(std::sin(elapsed * 12.57) * 0.8 + std::sin(elapsed * 7.85) * 0.5);
    const auto medium_pitch =
        static_cast<float>(std::sin(elapsed * 10.47 + 0.9) * 0.6 + std::sin(elapsed * 5.65 + 1.8) * 0.4);
    const auto low_yaw = static_cast<float>(std::sin(elapsed * 1.26) * 0.3);
    const auto low_pitch = static_cast<float>(std::sin(elapsed * 0.94 + 0.5) * 0.2);
    const float noise_strength = 0.15F + 0.85F * strength;
    const float speed_noise = 0.5F + 0.5F * (1.0F - horizontal_gain_input);
    yaw_rate += (high_yaw + medium_yaw + low_yaw) * noise_strength * speed_noise * 1.5F;
    if (frame.aim_vertically) {
        pitch_rate += (high_pitch + medium_pitch + low_pitch) * noise_strength * speed_noise;
    }

    const float unit = mouse_unit(frame.sensitivity);
    if (unit > 1.0e-5F) {
        const float yaw_units = yaw_rate * delta_time / unit;
        const float pitch_units = pitch_rate * delta_time / unit;
        const float pitch_blend = frame.aim_vertically ? vertical_speed_factor : 0.0F;
        if (horizontal_speed_factor > 0.0F) {
            const float correction =
                std::clamp(yaw_error / unit - pending_yaw_, -horizontal_speed * 2.0F, horizontal_speed * 2.0F);
            pending_yaw_ += yaw_units * (1.0F - horizontal_speed_factor) + correction * horizontal_speed_factor;
        } else {
            pending_yaw_ += yaw_units;
        }
        if (pitch_blend > 0.0F) {
            const float correction = std::clamp((frame.aim_vertically ? pitch_error / unit : 0.0F) - pending_pitch_,
                                                -vertical_speed * 2.0F, vertical_speed * 2.0F);
            pending_pitch_ += pitch_units * (1.0F - pitch_blend) + correction * pitch_blend;
        } else {
            pending_pitch_ += pitch_units;
        }
    }
    initialized_ = true;
    last_yaw_diff_ = yaw_error;
    last_pitch_diff_ = pitch_error;
    last_target_yaw_ = target_yaw;
    last_target_pitch_ = target_pitch;
    last_player_yaw_ = frame.yaw;
    last_player_pitch_ = frame.pitch;
}

Adaptive::Output Adaptive::take(float sensitivity) {
    const auto yaw_steps = static_cast<int>(pending_yaw_);
    const auto pitch_steps = static_cast<int>(pending_pitch_);
    pending_yaw_ -= static_cast<float>(yaw_steps);
    pending_pitch_ -= static_cast<float>(pitch_steps);
    const float unit = mouse_unit(sensitivity);
    return {static_cast<float>(yaw_steps) * unit, static_cast<float>(pitch_steps) * unit};
}

}
