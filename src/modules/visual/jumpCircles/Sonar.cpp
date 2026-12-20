#include "modules/visual/jumpCircles/Sonar.hpp"

#include <algorithm>
#include <cmath>

namespace bigtittes::engine::logic::jump_circles {
namespace {
constexpr float kPi = 3.14159265359F;
constexpr int kSegments = 384;
struct Flat {
    float p[2];
    float intensity;
};

int clip(const Flat* input, int count, Flat* output, int axis, float boundary, bool keep_high) {
    int written = 0;
    for (int i = 0; i < count; ++i) {
        const Flat& a = input[i];
        const Flat& b = input[(i + 1) % count];
        const bool inside_a = keep_high ? a.p[axis] >= boundary : a.p[axis] <= boundary;
        const bool inside_b = keep_high ? b.p[axis] >= boundary : b.p[axis] <= boundary;
        if (inside_a)
            output[written++] = a;
        if (inside_a != inside_b) {
            const float t = (boundary - a.p[axis]) / (b.p[axis] - a.p[axis]);
            Flat cut{};
            for (int c = 0; c < 2; ++c)
                cut.p[c] = a.p[c] + (b.p[c] - a.p[c]) * t;
            cut.intensity = a.intensity + (b.intensity - a.intensity) * t;
            output[written++] = cut;
        }
    }
    return written;
}
}

void append(const Surface& surface, const Point& center, float radius, float width, std::vector<Triangle>& out) {
    if (radius <= 0.0F || width <= 0.0F)
        return;
    const int u = (surface.axis + 1) % 3, v = (surface.axis + 2) % 3;
    const float distance = std::abs(surface.plane - center[surface.axis]);
    if (distance > radius + width)
        return;
    float near_squared = distance * distance, far_squared = distance * distance;
    for (int axis = 0; axis < 2; ++axis) {
        const float value = center[axis == 0 ? u : v];
        const float near = value - std::clamp(value, surface.low[axis], surface.high[axis]);
        const float far = std::max(std::abs(value - surface.low[axis]), std::abs(value - surface.high[axis]));
        near_squared += near * near;
        far_squared += far * far;
    }
    if (near_squared > (radius + width) * (radius + width) ||
        (radius > width && far_squared < (radius - width) * (radius - width)))
        return;
    float start = -kPi, end = kPi;
    const bool inside = center[u] >= surface.low[0] && center[u] <= surface.high[0] && center[v] >= surface.low[1] &&
        center[v] <= surface.high[1];
    if (!inside) {
        const float middle = std::atan2((surface.low[1] + surface.high[1]) * 0.5F - center[v],
                                        (surface.low[0] + surface.high[0]) * 0.5F - center[u]);
        start = 100.0F;
        end = -100.0F;
        for (int corner = 0; corner < 4; ++corner) {
            const float angle = std::atan2((corner & 2 ? surface.high[1] : surface.low[1]) - center[v],
                                           (corner & 1 ? surface.high[0] : surface.low[0]) - center[u]);
            const float unwrapped = middle + std::remainder(angle - middle, 2.0F * kPi);
            start = std::min(start, unwrapped);
            end = std::max(end, unwrapped);
        }
    }
    constexpr float offsets[]{-1.0F, -0.65F, -0.3F, -0.12F, 0.0F, 0.12F, 0.3F, 0.65F, 1.0F};
    constexpr float intensity[]{0.0F, 0.04F, 0.18F, 0.65F, 1.0F, 0.65F, 0.18F, 0.04F, 0.0F};
    constexpr float step = 2.0F * kPi / kSegments;
    const int first = static_cast<int>(std::floor(start / step));
    const int last = static_cast<int>(std::ceil(end / step));
    for (int band = 0; band < 8; ++band) {
        const float r0 = std::max(0.0F, radius + offsets[band] * width);
        const float r1 = std::max(0.0F, radius + offsets[band + 1] * width);
        if (r1 <= distance)
            continue;
        const float flat0 = std::sqrt(std::max(0.0F, r0 * r0 - distance * distance));
        const float flat1 = std::sqrt(std::max(0.0F, r1 * r1 - distance * distance));
        for (int segment = first; segment < last; ++segment) {
            const float a = segment * step, b = (segment + 1) * step;
            Flat polygon[12]{{{center[u] + flat0 * std::cos(a), center[v] + flat0 * std::sin(a)}, intensity[band]},
                             {{center[u] + flat1 * std::cos(a), center[v] + flat1 * std::sin(a)}, intensity[band + 1]},
                             {{center[u] + flat1 * std::cos(b), center[v] + flat1 * std::sin(b)}, intensity[band + 1]},
                             {{center[u] + flat0 * std::cos(b), center[v] + flat0 * std::sin(b)}, intensity[band]}};
            Flat scratch[12]{};
            int count = 4;
            for (int axis = 0; axis < 2 && count >= 3; ++axis) {
                count = clip(polygon, count, scratch, axis, surface.low[axis], true);
                count = clip(scratch, count, polygon, axis, surface.high[axis], false);
            }
            for (int i = 1; i + 1 < count; ++i) {
                Triangle triangle;
                const int indices[]{0, i, i + 1};
                for (int corner = 0; corner < 3; ++corner) {
                    const auto& source = polygon[indices[corner]];
                    triangle[corner].point[surface.axis] = surface.plane + surface.normal * 0.012F;
                    triangle[corner].point[u] = source.p[0];
                    triangle[corner].point[v] = source.p[1];
                    triangle[corner].intensity = source.intensity;
                }
                out.push_back(triangle);
            }
        }
    }
}

bool Trigger::update(bool grounded, const Point& feet, float vertical_motion, double seconds, Point& origin) {
    float gap = 0.0F;
    for (int axis = 0; axis < 3; ++axis)
        gap += (feet[axis] - feet_[axis]) * (feet[axis] - feet_[axis]);
    const bool jumped =
        initialized_ && grounded_ && !grounded && vertical_motion > 0.05F && gap < 16.0F && seconds - last_jump_ > 0.18;
    if (jumped) {
        origin = feet_;
        last_jump_ = seconds;
    }
    feet_ = feet;
    grounded_ = grounded;
    initialized_ = true;
    return jumped;
}

void Trigger::reset() {
    *this = Trigger{};
}

}
