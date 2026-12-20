#pragma once

namespace bigtittes::rendering::ui {

struct BubbleBounds {
    float x;
    float y;
    float size;
};

void render_bubble();
[[nodiscard]] BubbleBounds bubble_bounds();
[[nodiscard]] bool bubble_contains(float x, float y);

}
