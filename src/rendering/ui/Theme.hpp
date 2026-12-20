#pragma once

#include <imgui.h>

namespace bigtittes::rendering::ui::theme {

[[nodiscard]] constexpr ImU32 rgb(int r, int g, int b, int a = 255) {
    return IM_COL32(r, g, b, a);
}

inline constexpr ImU32 r = rgb(20, 20, 20);
inline constexpr ImU32 i = rgb(26, 25, 26);
inline constexpr ImU32 m = rgb(31, 30, 31);
inline constexpr ImU32 H = rgb(37, 36, 38);
inline constexpr ImU32 R = rgb(35, 34, 35);
inline constexpr ImU32 y = rgb(54, 53, 54);
inline constexpr ImU32 K = rgb(54, 53, 54);
inline constexpr ImU32 l = rgb(54, 53, 54, 128);
inline constexpr ImU32 h = rgb(89, 88, 89);
inline constexpr ImU32 W = rgb(122, 122, 122);
inline constexpr ImU32 Z = rgb(163, 163, 163);
inline constexpr ImU32 V = rgb(173, 173, 173);
inline constexpr ImU32 A = rgb(209, 209, 209);
inline constexpr ImU32 f = rgb(209, 209, 209);
inline constexpr ImU32 I = rgb(236, 129, 44);
inline constexpr ImU32 s = rgb(255, 255, 255, 22);
inline constexpr ImU32 k = rgb(255, 255, 255, 10);
inline constexpr ImU32 E = rgb(255, 255, 255, 5);
inline constexpr ImU32 chip = rgb(255, 255, 255, 17);
inline constexpr ImU32 white = rgb(255, 255, 255);

struct Accent {
    ImU32 start = rgb(252, 196, 25);
    ImU32 end = rgb(226, 50, 190);
    bool gradient = true;
    ImU32 text = rgb(240, 240, 240);
};

[[nodiscard]] const Accent& accent();
void sync();

[[nodiscard]] ImU32 lerp(ImU32 from, ImU32 to, float t);
[[nodiscard]] ImU32 accent_at(float t);
void shade_accent(ImDrawList* draw, int start, float x0, float x1);

}
