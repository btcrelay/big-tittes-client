#include "rendering/world/Humanoid.hpp"

#include "engine/math/Angle.hpp"

#include <cmath>

namespace bigtittes::rendering::world::humanoid {
namespace {

// the player model's cubes in model pixels: x right, y up, z forward, around the part's pivot. the model is 32
// pixels tall and gets scaled to the player's box height
struct Part {
    float pivot[3];
    float low[3];
    float high[3];
    // 0 none, 1 head, 2 right arm, 3 left arm, 4 right leg, 5 left leg
    int motion;
};

constexpr float kModelHeight = 32.0F;
constexpr float kRadians = engine::logic::kRadiansPerDegree;
constexpr Part kParts[]{
    {{0.0F, 24.0F, 0.0F}, {-4.0F, -12.0F, -2.0F}, {4.0F, 0.0F, 2.0F}, 0},
    {{0.0F, 24.0F, 0.0F}, {-4.0F, 0.0F, -4.0F}, {4.0F, 8.0F, 4.0F}, 1},
    {{5.0F, 22.0F, 0.0F}, {-1.0F, -10.0F, -2.0F}, {3.0F, 2.0F, 2.0F}, 2},
    {{-5.0F, 22.0F, 0.0F}, {-3.0F, -10.0F, -2.0F}, {1.0F, 2.0F, 2.0F}, 3},
    {{1.9F, 12.0F, 0.0F}, {-2.0F, -12.0F, -2.0F}, {2.0F, 0.0F, 2.0F}, 4},
    {{-1.9F, 12.0F, 0.0F}, {-2.0F, -12.0F, -2.0F}, {2.0F, 0.0F, 2.0F}, 5},
};

// tilts a model point about the right axis (positive drops whatever is in front), then turns it about up
// (positive turns the front to the right)
void rotate(float* point, float tilt, float turn) {
    const float x = point[0];
    const float y = point[1] * std::cos(tilt) - point[2] * std::sin(tilt);
    const float z = point[1] * std::sin(tilt) + point[2] * std::cos(tilt);
    point[0] = x * std::cos(turn) + z * std::sin(turn);
    point[1] = y;
    point[2] = z * std::cos(turn) - x * std::sin(turn);
}

}

void edge(int edge, int& from, int& to) {
    static constexpr int kEdges[edges][2]{{0, 1}, {1, 3}, {3, 2}, {2, 0}, {4, 5}, {5, 7},
                                          {7, 6}, {6, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    from = kEdges[edge][0];
    to = kEdges[edge][1];
}

void frame(const float* low, const float* high, float* origin, float& scale) {
    origin[0] = (low[0] + high[0]) * 0.5F;
    origin[1] = low[1];
    origin[2] = (low[2] + high[2]) * 0.5F;
    scale = (high[1] - low[1]) / kModelHeight;
}

void corners(const Pose& player, const float* origin, float scale, int part_index, float (*out)[3], float inflation) {
    constexpr float kPi = 3.14159265F;
    const Part& part = kParts[part_index];
    const float yaw = player.body_yaw * kRadians;
    const float forward[2]{-std::sin(yaw), std::cos(yaw)};
    const float right[2]{-std::cos(yaw), -std::sin(yaw)};
    // java's biped walk: legs swing 1.4 times the amount, arms opposite to their leg
    const float leg = std::cos(player.swing * 0.6662F) * 1.4F * player.swing_amount;
    const float arm = std::cos(player.swing * 0.6662F + kPi) * player.swing_amount;
    float tilt = 0.0F;
    float turn = 0.0F;
    switch (part.motion) {
    case 1:
        tilt = player.pitch * kRadians;
        turn = std::remainder(player.head_yaw - player.body_yaw, 360.0F) * kRadians;
        break;
    case 2:
        tilt = arm;
        break;
    case 3:
        tilt = -arm;
        break;
    case 4:
        tilt = leg;
        break;
    case 5:
        tilt = -leg;
        break;
    default:
        break;
    }
    for (int corner = 0; corner < 8; ++corner) {
        float point[3]{corner & 1 ? part.high[0] : part.low[0], corner & 2 ? part.high[1] : part.low[1],
                       corner & 4 ? part.high[2] : part.low[2]};
        if (player.slim && part.motion == 2 && (corner & 1))
            point[0] -= 1.0F;
        if (player.slim && part.motion == 3 && !(corner & 1))
            point[0] += 1.0F;
        for (int axis = 0; axis < 3; ++axis)
            point[axis] += corner & (1 << axis) ? inflation : -inflation;
        rotate(point, tilt, turn);
        const float model[3]{part.pivot[0] + point[0], part.pivot[1] + point[1], part.pivot[2] + point[2]};
        out[corner][0] = origin[0] + (model[0] * right[0] + model[2] * forward[0]) * scale;
        out[corner][1] = origin[1] + model[1] * scale;
        out[corner][2] = origin[2] + (model[0] * right[1] + model[2] * forward[1]) * scale;
    }
}

}
