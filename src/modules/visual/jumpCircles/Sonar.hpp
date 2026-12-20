#pragma once

#include <array>
#include <vector>

namespace bigtittes::engine::logic::jump_circles {

using Point = std::array<float, 3>;

// An exposed axis-aligned block face; u/v are the other axes in cyclic order.
struct Surface {
    int axis = 1;
    int normal = 1;
    float plane = 0.0F;
    float low[2]{};
    float high[2]{};
};

struct Vertex {
    Point point{};
    float intensity = 0.0F;
};
using Triangle = std::array<Vertex, 3>;

// Intersects a spherical wave with a block face, then clips the glowing band to
// that face. A wall gets a rising arc instead of a flat ring through the block.
void append(const Surface& surface, const Point& center, float radius, float width, std::vector<Triangle>& out);

class Trigger {
public:
    bool update(bool grounded, const Point& feet, float vertical_motion, double seconds, Point& origin);
    void reset();

private:
    bool initialized_ = false;
    bool grounded_ = false;
    Point feet_{};
    double last_jump_ = -1.0;
};

}
