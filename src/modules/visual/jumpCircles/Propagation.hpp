#pragma once

#include "modules/visual/jumpCircles/Sonar.hpp"

#include <span>

namespace bigtittes::engine::logic::jump_circles {

// Travel distance along connected block surfaces, computed once per jump.
// A front spends distance climbing a block instead of passing through its volume.
class Propagation {
public:
    Propagation(std::span<const Surface> surfaces, const Point& center);
    void append(std::size_t surface, float radius, float width, std::vector<Triangle>& out) const;
    [[nodiscard]] float distance_at(const Point& point) const;

private:
    struct Node {
        Point point;
        float distance;
    };
    using Face = std::array<std::size_t, 3>;
    std::vector<Node> nodes_;
    std::vector<std::vector<Face>> faces_;
};

}
