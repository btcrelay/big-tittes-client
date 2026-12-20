#pragma once

#include <cstdint>

namespace bigtittes::engine::hook::camera_transform {

// the camera the frame renders, right after the game built its transform
struct Transform {
    std::uintptr_t address = 0;
    std::uint32_t identifier = 0;
    float rotation[4]{};
    float position[3]{};
};

// client thread, once per frame after the camera transforms are built; write through `address` to move the view
using TransformListener = void (*)(Transform& camera);

void listen_transform(TransformListener listener);
void write_rotation(const Transform& camera, const float* rotation);
void write_position(const Transform& camera, const float* position);
// set while a module keeps the camera inside blocks on purpose, so the in-wall overlay stays off
void set_clipping(bool clipping);
[[nodiscard]] bool clipping();
// yaw and pitch in degrees out of the view quaternion, and back
void angles_of(const float* rotation, float& yaw, float& pitch);
void rotation_of(float yaw, float pitch, float* rotation);
// the unit look direction out of the transform's quaternion
void forward_of(const float* rotation, float* forward);

}
