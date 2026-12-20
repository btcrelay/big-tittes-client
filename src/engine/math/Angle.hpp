#pragma once

#include <cmath>

namespace bigtittes::engine::logic {

inline constexpr double kDegreesPerRadian = 57.29577951308232;
inline constexpr double kRadiansPerDegree = 0.017453292519943295;

// degrees folded into [-180, 180)
[[nodiscard]] inline double wrap_degrees(double angle) {
    angle = std::fmod(angle + 180.0, 360.0);
    return (angle < 0.0 ? angle + 360.0 : angle) - 180.0;
}

[[nodiscard]] inline float wrap_degrees(float angle) {
    angle = std::fmod(angle + 180.0F, 360.0F);
    return (angle < 0.0F ? angle + 360.0F : angle) - 180.0F;
}

}
