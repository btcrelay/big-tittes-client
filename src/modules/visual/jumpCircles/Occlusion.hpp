#pragma once

#include "modules/visual/jumpCircles/Sonar.hpp"

#include <span>

namespace bigtittes::engine::logic::jump_circles {

// Clips wave geometry against block-face shadow volumes from the current eye.
// All inputs are immutable terrain snapshots; no engine reads on the render thread.
class Occlusion {
public:
    explicit Occlusion(const Point& camera) : camera_(camera) {
    }
    void add(std::span<const Surface> surfaces);
    [[nodiscard]] bool visible(const Point& point) const;
    void select(const Surface& surface);
    void append_visible(const Triangle& triangle, std::vector<Triangle>& out) const;

private:
    struct Plane {
        Point normal;
        float distance;
    };
    // the five planes of a face's shadow, plus the face's own box: only a face lying between the eye and what's
    // being tested can hide it, and the box rules every other face out with a few compares
    struct Shadow {
        std::array<Plane, 5> planes;
        Point low;
        Point high;
    };
    [[nodiscard]] static bool overlaps(const Shadow& shadow, const Point& low, const Point& high);
    [[nodiscard]] float distance(const Plane& plane, const Point& point) const;
    Point camera_;
    std::vector<Shadow> shadows_;
    std::vector<const Shadow*> selected_;
    // scratch for append_visible, kept between calls: it runs for every wave triangle of every frame
    mutable std::vector<Triangle> remaining_;
    mutable std::vector<Triangle> next_;
    mutable std::vector<Vertex> pending_;
    mutable std::vector<Vertex> inside_;
    mutable std::vector<Vertex> outside_;
};

}
