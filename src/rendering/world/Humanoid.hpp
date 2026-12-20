#pragma once

namespace bigtittes::rendering::world::humanoid {

inline constexpr int parts = 6;
inline constexpr int edges = 12;

// Shared biped pose for ESP and frozen trail afterimages, angles in degrees.
struct Pose {
    float body_yaw = 0.0F;
    float head_yaw = 0.0F;
    float pitch = 0.0F;
    float swing = 0.0F;
    float swing_amount = 0.0F;
    bool slim = false;
};

void frame(const float* low, const float* high, float* origin, float& scale);
void corners(const Pose& pose, const float* origin, float scale, int part, float (*out)[3], float inflation = 0.0F);
void edge(int index, int& from, int& to);

}
