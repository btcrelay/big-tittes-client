#include "modules/visual/jumpCircles/Propagation.hpp"
#include "modules/visual/jumpCircles/Occlusion.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <queue>
#include <unordered_map>

namespace bigtittes::engine::logic::jump_circles {
namespace {
constexpr float kInfinity = std::numeric_limits<float>::infinity();
using Key = std::array<std::int64_t, 3>;
struct Hash {
    std::size_t operator()(const Key& key) const {
        std::size_t value = 0;
        for (auto coordinate : key)
            value ^= std::hash<std::int64_t>{}(coordinate) + 0x9e3779b9 + (value << 6) + (value >> 2);
        return value;
    }
};
float length(const Point& a, const Point& b) {
    float square = 0;
    for (int i = 0; i < 3; ++i)
        square += (a[i] - b[i]) * (a[i] - b[i]);
    return std::sqrt(square);
}
struct Sample {
    Vertex vertex;
    float distance;
};
int clip(const Sample* input, int count, Sample* out, float boundary, bool high) {
    int written = 0;
    for (int i = 0; i < count; ++i) {
        const auto& a = input[i];
        const auto& b = input[(i + 1) % count];
        const bool keep_a = high ? a.distance >= boundary : a.distance <= boundary;
        const bool keep_b = high ? b.distance >= boundary : b.distance <= boundary;
        if (keep_a)
            out[written++] = a;
        if (keep_a != keep_b) {
            const float t = (boundary - a.distance) / (b.distance - a.distance);
            Sample cut{};
            cut.distance = boundary;
            for (int c = 0; c < 3; ++c)
                cut.vertex.point[c] = a.vertex.point[c] + (b.vertex.point[c] - a.vertex.point[c]) * t;
            out[written++] = cut;
        }
    }
    return written;
}
}

Propagation::Propagation(std::span<const Surface> surfaces, const Point& center) : faces_(surfaces.size()) {
    std::unordered_map<Key, std::size_t, Hash> lookup;
    std::vector<std::vector<std::size_t>> patches;
    for (std::size_t index = 0; index < surfaces.size(); ++index) {
        const auto& surface = surfaces[index];
        if (surface.axis == 1 && surface.normal < 0)
            continue;
        const int axis = surface.axis, u = (axis + 1) % 3, v = (axis + 2) % 3;
        const int columns = std::max(1, static_cast<int>(std::ceil((surface.high[0] - surface.low[0]) * 4)));
        const int rows = std::max(1, static_cast<int>(std::ceil((surface.high[1] - surface.low[1]) * 4)));
        std::vector<std::size_t> patch;
        for (int y = 0; y <= rows; ++y)
            for (int x = 0; x <= columns; ++x) {
                Point point{};
                point[axis] = surface.plane;
                point[u] = surface.low[0] + (surface.high[0] - surface.low[0]) * x / columns;
                point[v] = surface.low[1] + (surface.high[1] - surface.low[1]) * y / rows;
                Key key{};
                for (int c = 0; c < 3; ++c)
                    key[c] = std::llround(static_cast<double>(point[c]) * 4096);
                auto [found, inserted] = lookup.try_emplace(key, nodes_.size());
                if (inserted)
                    nodes_.push_back({point, kInfinity});
                patch.push_back(found->second);
            }
        for (int y = 0; y < rows; ++y)
            for (int x = 0; x < columns; ++x) {
                const auto a = patch[y * (columns + 1) + x], b = patch[y * (columns + 1) + x + 1];
                const auto c = patch[(y + 1) * (columns + 1) + x], d = patch[(y + 1) * (columns + 1) + x + 1];
                faces_[index].push_back({a, b, d});
                faces_[index].push_back({a, d, c});
            }
        for (int y = 0; y < rows; y += 4)
            for (int x = 0; x < columns; x += 4) {
                std::vector<std::size_t> connections;
                for (int yy = y; yy <= std::min(y + 4, rows); ++yy)
                    for (int xx = x; xx <= std::min(x + 4, columns); ++xx)
                        connections.push_back(patch[yy * (columns + 1) + xx]);
                patches.push_back(std::move(connections));
            }
    }
    std::vector<std::vector<std::size_t>> incident(nodes_.size());
    for (std::size_t i = 0; i < patches.size(); ++i)
        for (auto node : patches[i])
            incident[node].push_back(i);
    Point eye = center;
    eye[1] += 0.02F;
    Occlusion occlusion(eye);
    occlusion.add(surfaces);
    using Entry = std::pair<float, std::size_t>;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> queue;
    // Unobstructed floor keeps a circular front; hidden floor must be reached
    // through the connected sides/top instead of receiving a straight-line seed.
    for (std::size_t i = 0; i < nodes_.size(); ++i) {
        auto& node = nodes_[i];
        Point lifted = node.point;
        lifted[1] += 0.012F;
        if (std::abs(node.point[1] - center[1]) < 0.025F && occlusion.visible(lifted)) {
            node.distance = length(node.point, center);
            queue.emplace(node.distance, i);
        }
    }
    while (!queue.empty()) {
        const auto [distance, index] = queue.top();
        queue.pop();
        if (distance != nodes_[index].distance)
            continue;
        for (auto patch : incident[index])
            for (auto neighbor : patches[patch]) {
                const float candidate = distance + length(nodes_[index].point, nodes_[neighbor].point);
                if (candidate + 0.00001F < nodes_[neighbor].distance) {
                    nodes_[neighbor].distance = candidate;
                    queue.emplace(candidate, neighbor);
                }
            }
    }
}

float Propagation::distance_at(const Point& point) const {
    float best = kInfinity, result = kInfinity;
    for (const auto& node : nodes_) {
        const float gap = length(point, node.point);
        if (gap < best) {
            best = gap;
            result = node.distance;
        }
    }
    return result;
}

void Propagation::append(std::size_t surface, float radius, float width, std::vector<Triangle>& out) const {
    if (surface >= faces_.size() || radius <= 0 || width <= 0)
        return;
    constexpr float offsets[]{-1, -0.65F, -0.3F, -0.12F, 0, 0.12F, 0.3F, 0.65F, 1};
    constexpr float intensity[]{0, 0.04F, 0.18F, 0.65F, 1, 0.65F, 0.18F, 0.04F, 0};
    for (const auto& face : faces_[surface]) {
        Sample source[3];
        float low = kInfinity, high = -kInfinity;
        for (int i = 0; i < 3; ++i) {
            const auto& node = nodes_[face[i]];
            source[i] = {{node.point, 0}, node.distance};
            low = std::min(low, node.distance);
            high = std::max(high, node.distance);
        }
        if (!std::isfinite(high) || low > radius + width || high < radius - width)
            continue;
        for (int band = 0; band < 8; ++band) {
            const float a = radius + offsets[band] * width, b = radius + offsets[band + 1] * width;
            if (low > b || high < a)
                continue;
            Sample scratch[8], polygon[8];
            const int first = clip(source, 3, scratch, a, true);
            const int count = clip(scratch, first, polygon, b, false);
            for (int i = 0; i < count; ++i)
                polygon[i].vertex.intensity = intensity[band] +
                    (intensity[band + 1] - intensity[band]) *
                        std::clamp((polygon[i].distance - a) / (b - a), 0.0F, 1.0F);
            for (int i = 1; i + 1 < count; ++i)
                out.push_back({polygon[0].vertex, polygon[i].vertex, polygon[i + 1].vertex});
        }
    }
}

}
