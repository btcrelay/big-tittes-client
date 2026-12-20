#pragma once

namespace bigtittes::engine::hook::impl::chams::inside {

// 0..1 fade of the full-screen Nebula while the camera sits inside a part of another player's model
[[nodiscard]] float nebula_strength();

// one cube of the player model (head, body, an arm or a leg) as an oriented box in world space
struct Part {
    float center[3]{};
    float axes[3][3]{};
    float half[3]{};
};
// the last part the camera was inside, kept through the fade out
[[nodiscard]] Part nebula_part();

}
