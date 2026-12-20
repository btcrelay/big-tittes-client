#include "modules/visual/jumpCircles/Occlusion.hpp"

#include <algorithm>
#include <cmath>

namespace bigtittes::engine::logic::jump_circles {
namespace {
using Polygon = std::vector<Vertex>;

Vertex interpolate(const Vertex& a, const Vertex& b, float t) {
    Vertex result;
    for (int axis = 0; axis < 3; ++axis)
        result.point[axis] = a.point[axis] + (b.point[axis] - a.point[axis]) * t;
    result.intensity = a.intensity + (b.intensity - a.intensity) * t;
    return result;
}

template <typename Distance>
void split(const Polygon& input, Polygon& inside, Polygon& outside, Distance distance) {
    inside.clear();
    outside.clear();
    for (std::size_t i = 0; i < input.size(); ++i) {
        const auto& a = input[i];
        const auto& b = input[(i + 1) % input.size()];
        const float da = distance(a.point), db = distance(b.point);
        (da >= 0.0F ? inside : outside).push_back(a);
        if ((da >= 0.0F) != (db >= 0.0F)) {
            const auto cut = interpolate(a, b, da / (da - db));
            inside.push_back(cut);
            outside.push_back(cut);
        }
    }
}

void triangulate(const Polygon& polygon, std::vector<Triangle>& out) {
    for (std::size_t i = 1; i + 1 < polygon.size(); ++i)
        out.push_back({polygon[0], polygon[i], polygon[i + 1]});
}
}

float Occlusion::distance(const Plane& plane, const Point& point) const {
    float result = -plane.distance;
    for (int axis = 0; axis < 3; ++axis)
        result += plane.normal[axis] * (point[axis] - camera_[axis]);
    return result;
}

void Occlusion::add(std::span<const Surface> surfaces) {
    for (const auto& surface : surfaces) {
        const int axis = surface.axis, u = (axis + 1) % 3, v = (axis + 2) % 3;
        if ((camera_[axis] - surface.plane) * surface.normal <= 0.0001F)
            continue;
        Point corners[4]{};
        for (int i = 0; i < 4; ++i) {
            corners[i][axis] = surface.plane;
            corners[i][u] = (i == 1 || i == 2) ? surface.high[0] : surface.low[0];
            corners[i][v] = i >= 2 ? surface.high[1] : surface.low[1];
        }
        Point middle = corners[0];
        middle[u] = (surface.low[0] + surface.high[0]) * 0.5F;
        middle[v] = (surface.low[1] + surface.high[1]) * 0.5F;
        Shadow shadow{};
        // Begin just behind the face, so the wave's surface offset cannot hide itself.
        shadow.planes[0].normal[axis] = -static_cast<float>(surface.normal);
        shadow.planes[0].distance = (camera_[axis] - surface.plane) * surface.normal + 0.002F;
        bool valid = true;
        for (int i = 0; i < 4; ++i) {
            Point a{}, b{};
            for (int c = 0; c < 3; ++c) {
                a[c] = corners[i][c] - camera_[c];
                b[c] = corners[(i + 1) % 4][c] - camera_[c];
            }
            auto& plane = shadow.planes[i + 1];
            plane.normal = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
            const float length = std::sqrt(plane.normal[0] * plane.normal[0] + plane.normal[1] * plane.normal[1] +
                                           plane.normal[2] * plane.normal[2]);
            if (length < 1.0e-6F) {
                valid = false;
                break;
            }
            for (float& value : plane.normal)
                value /= length;
            if (distance(plane, middle) < 0.0F)
                for (float& value : plane.normal)
                    value = -value;
        }
        if (valid) {
            for (int c = 0; c < 3; ++c) {
                shadow.low[c] = std::min({corners[0][c], corners[1][c], corners[2][c], corners[3][c]});
                shadow.high[c] = std::max({corners[0][c], corners[1][c], corners[2][c], corners[3][c]});
            }
            shadows_.push_back(shadow);
        }
    }
}

bool Occlusion::overlaps(const Shadow& shadow, const Point& low, const Point& high) {
    for (int axis = 0; axis < 3; ++axis) {
        if (shadow.high[axis] < low[axis] || shadow.low[axis] > high[axis])
            return false;
    }
    return true;
}

bool Occlusion::visible(const Point& point) const {
    // the segment from the eye to the point stays inside their box
    Point low{}, high{};
    for (int axis = 0; axis < 3; ++axis) {
        low[axis] = std::min(camera_[axis], point[axis]);
        high[axis] = std::max(camera_[axis], point[axis]);
    }
    for (const auto& shadow : shadows_) {
        if (!overlaps(shadow, low, high))
            continue;
        if (std::all_of(shadow.planes.begin(), shadow.planes.end(), [&](const Plane& plane) {
                return distance(plane, point) >= 0.0F;
            }))
            return false;
    }
    return true;
}

void Occlusion::select(const Surface& surface) {
    selected_.clear();
    const int axis = surface.axis, u = (axis + 1) % 3, v = (axis + 2) % 3;
    Point corners[4]{};
    for (int i = 0; i < 4; ++i) {
        corners[i][axis] = surface.plane + surface.normal * 0.012F;
        corners[i][u] = (i & 1) ? surface.high[0] : surface.low[0];
        corners[i][v] = (i & 2) ? surface.high[1] : surface.low[1];
    }
    // every sight line onto the surface stays inside the box around the eye and its corners
    Point low = camera_, high = camera_;
    for (const auto& corner : corners) {
        for (int c = 0; c < 3; ++c) {
            low[c] = std::min(low[c], corner[c]);
            high[c] = std::max(high[c], corner[c]);
        }
    }
    for (const auto& shadow : shadows_) {
        if (!overlaps(shadow, low, high))
            continue;
        bool separated = false;
        for (const auto& plane : shadow.planes) {
            if (std::all_of(std::begin(corners), std::end(corners), [&](const Point& p) {
                    return distance(plane, p) <= 0.0F;
                })) {
                separated = true;
                break;
            }
        }
        if (!separated)
            selected_.push_back(&shadow);
    }
}

void Occlusion::append_visible(const Triangle& triangle, std::vector<Triangle>& out) const {
    if (selected_.empty()) {
        out.push_back(triangle);
        return;
    }
    auto& remaining = remaining_;
    auto& next = next_;
    auto& pending = pending_;
    auto& inside = inside_;
    auto& outside = outside_;
    remaining.assign(1, triangle);
    Point low = camera_, high = camera_;
    for (const auto& vertex : triangle) {
        for (int c = 0; c < 3; ++c) {
            low[c] = std::min(low[c], vertex.point[c]);
            high[c] = std::max(high[c], vertex.point[c]);
        }
    }
    for (const Shadow* shadow : selected_) {
        if (!overlaps(*shadow, low, high))
            continue;
        next.clear();
        for (const auto& piece : remaining) {
            bool separated = false;
            for (const auto& plane : shadow->planes) {
                if (std::all_of(piece.begin(), piece.end(), [&](const Vertex& p) {
                        return distance(plane, p.point) <= 0.0F;
                    })) {
                    separated = true;
                    break;
                }
            }
            if (separated) {
                next.push_back(piece);
                continue;
            }
            pending.assign(piece.begin(), piece.end());
            for (const auto& plane : shadow->planes) {
                split(pending, inside, outside, [&](const Point& p) {
                    return distance(plane, p);
                });
                triangulate(outside, next);
                pending.swap(inside);
                if (pending.size() < 3)
                    break;
            }
            // Only the polygon inside every shadow plane is hidden.
        }
        remaining.swap(next);
        if (remaining.empty())
            return;
    }
    out.insert(out.end(), remaining.begin(), remaining.end());
}

}
