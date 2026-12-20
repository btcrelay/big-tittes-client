#include "modules/visual/cosmetics/Cosmetics.hpp"

#include "engine/math/Angle.hpp"
#include "modules/Manager.hpp"
#include "rendering/world/View.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

namespace bigtittes::client::feature::impl::visual {
namespace {

namespace humanoid = rendering::world::humanoid;

constexpr float kPi = 3.14159265F;
constexpr float kTau = 6.28318530F;
constexpr int kMaxPoints = 48;

struct Rgba {
    float r = 1.0F;
    float g = 1.0F;
    float b = 1.0F;
    float a = 1.0F;
};

Rgba mix(const Rgba& from, const Rgba& to, float t) {
    t = std::clamp(t, 0.0F, 1.0F);
    return {from.r + (to.r - from.r) * t, from.g + (to.g - from.g) * t, from.b + (to.b - from.b) * t,
            from.a + (to.a - from.a) * t};
}

Rgba with_alpha(Rgba color, float alpha) {
    color.a = alpha;
    return color;
}

Rgba lighten(const Rgba& color, float amount) {
    return {color.r + (1.0F - color.r) * amount, color.g + (1.0F - color.g) * amount,
            color.b + (1.0F - color.b) * amount, color.a};
}

ImU32 to_u32(const Rgba& color) {
    return ImGui::ColorConvertFloat4ToU32({std::clamp(color.r, 0.0F, 1.0F), std::clamp(color.g, 0.0F, 1.0F),
                                           std::clamp(color.b, 0.0F, 1.0F), std::clamp(color.a, 0.0F, 1.0F)});
}

float distance_sq(const float* a, const float* b) {
    float sum = 0.0F;
    for (int axis = 0; axis < 3; ++axis) {
        const float delta = a[axis] - b[axis];
        sum += delta * delta;
    }
    return sum;
}

// model space: x right, y up, z forward, origin between the feet, 32 pixels tall (same as rendering::world::humanoid)
struct Frame {
    float origin[3]{};
    float right[2]{};
    float forward[2]{};
    float scale = 0.0F;

    void at(float x, float y, float z, float* out) const {
        out[0] = origin[0] + (x * right[0] + z * forward[0]) * scale;
        out[1] = origin[1] + y * scale;
        out[2] = origin[2] + (x * right[1] + z * forward[1]) * scale;
    }

    void offset(float x, float y, float z, float* out) const {
        out[0] = (x * right[0] + z * forward[0]) * scale;
        out[1] = y * scale;
        out[2] = (x * right[1] + z * forward[1]) * scale;
    }
};

Frame make_frame(const float* origin, float scale, float body_yaw) {
    const float yaw = body_yaw * static_cast<float>(engine::logic::kRadiansPerDegree);
    Frame frame;
    std::copy(origin, origin + 3, frame.origin);
    frame.scale = scale;
    frame.forward[0] = -std::sin(yaw);
    frame.forward[1] = std::cos(yaw);
    frame.right[0] = -std::cos(yaw);
    frame.right[1] = -std::sin(yaw);
    return frame;
}

struct Prim {
    ImVec2 points[kMaxPoints];
    ImVec2 center{};
    int count = 0;
    ImU32 color = 0;
    float thickness = 0.0F;
    float radius = 0.0F;
    bool closed = false;
    float depth = 0.0F;
};

// thickness > 0 draws a line strip, otherwise the points fill a convex polygon
void push_world(std::vector<Prim>& out, const float (*world)[3], int count, ImU32 color, float thickness, bool closed,
                const float* camera) {
    if (count < 2 || count > kMaxPoints) {
        return;
    }
    Prim prim;
    prim.count = count;
    prim.color = color;
    prim.thickness = thickness;
    prim.closed = closed;
    float sum[3]{};
    for (int index = 0; index < count; ++index) {
        if (!rendering::world::project(world[index], prim.points[index])) {
            return;
        }
        for (int axis = 0; axis < 3; ++axis) {
            sum[axis] += world[index][axis];
        }
    }
    for (int axis = 0; axis < 3; ++axis) {
        sum[axis] /= static_cast<float>(count);
    }
    prim.depth = distance_sq(camera, sum);
    out.push_back(prim);
}

void push_circle(std::vector<Prim>& out, const ImVec2& center, float radius, ImU32 color, float depth) {
    if (!(radius > 0.0F)) {
        return;
    }
    Prim prim;
    prim.center = center;
    prim.radius = radius;
    prim.color = color;
    prim.depth = depth;
    out.push_back(prim);
}

void push_star(std::vector<Prim>& out, const ImVec2& center, float radius, ImU32 color, float depth) {
    if (!(radius > 0.0F)) {
        return;
    }
    Prim prim;
    prim.count = 4;
    prim.points[0] = {center.x, center.y - radius};
    prim.points[1] = {center.x + radius * 0.42F, center.y};
    prim.points[2] = {center.x, center.y + radius};
    prim.points[3] = {center.x - radius * 0.42F, center.y};
    prim.color = color;
    prim.depth = depth;
    out.push_back(prim);
}

void draw_halo(std::vector<Prim>& out, const Frame& frame, const Rgba& primary, const Rgba& accent, float scale,
               float alpha, double seconds, float model_px, bool glow, const float* camera) {
    constexpr int kSegments = 40;
    float ring[kSegments][3]{};
    const float radius = 6.4F * scale;
    const float bob = 0.7F * static_cast<float>(std::sin(seconds * 2.4));
    const float tilt = 0.18F * static_cast<float>(std::sin(seconds * 0.9 + 0.4));
    for (int index = 0; index < kSegments; ++index) {
        const float angle = kTau * static_cast<float>(index) / kSegments;
        const float x = std::cos(angle) * radius;
        const float z = std::sin(angle) * radius;
        frame.at(x, 34.4F + bob + z * tilt, z, ring[index]);
    }
    const Rgba color = mix(primary, accent, 0.25F);
    if (glow) {
        push_world(out, ring, kSegments, to_u32(with_alpha(color, 0.16F * alpha)), std::max(2.0F, 2.6F * model_px),
                   true, camera);
    }
    push_world(out, ring, kSegments, to_u32(with_alpha(color, 0.48F * alpha)), std::max(1.3F, 1.15F * model_px),
               true, camera);
    push_world(out, ring, kSegments, to_u32(with_alpha(lighten(color, 0.65F), 0.95F * alpha)),
               std::max(0.9F, 0.5F * model_px), true, camera);
}

void draw_crown(std::vector<Prim>& out, const Frame& frame, const Rgba& primary, const Rgba& accent, float scale,
                float alpha, double seconds, float model_px, bool glow, const float* camera) {
    constexpr int kBand = 16;
    constexpr int kSpikes = 8;
    const float radius = 4.9F * scale;
    const float bottom_y = 28.6F;
    const float top_y = 30.4F;
    const float sway = 0.04F * static_cast<float>(std::sin(seconds * 1.3));
    float lower[kBand][3]{};
    float upper[kBand][3]{};
    for (int index = 0; index < kBand; ++index) {
        const float angle = kTau * static_cast<float>(index) / kBand + sway;
        frame.at(std::cos(angle) * radius, bottom_y, std::sin(angle) * radius, lower[index]);
        frame.at(std::cos(angle) * radius * 0.97F, top_y, std::sin(angle) * radius * 0.97F, upper[index]);
    }
    const Rgba gold = mix(primary, accent, 0.35F);
    const ImU32 band_color = to_u32(with_alpha(gold, 0.72F * alpha));
    for (int index = 0; index < kBand; ++index) {
        const int next = (index + 1) % kBand;
        float panel[4][3]{};
        std::copy(lower[index], lower[index] + 3, panel[0]);
        std::copy(lower[next], lower[next] + 3, panel[1]);
        std::copy(upper[next], upper[next] + 3, panel[2]);
        std::copy(upper[index], upper[index] + 3, panel[3]);
        push_world(out, panel, 4, band_color, 0.0F, false, camera);
    }
    const float thickness = std::max(1.2F, 0.34F * model_px);
    const ImU32 edge_color = to_u32(with_alpha(lighten(gold, 0.45F), 0.9F * alpha));
    if (glow) {
        const ImU32 halo = to_u32(with_alpha(gold, 0.14F * alpha));
        const float halo_width = std::max(2.2F, 1.8F * model_px);
        push_world(out, lower, kBand, halo, halo_width, true, camera);
        push_world(out, upper, kBand, halo, halo_width, true, camera);
    }
    push_world(out, lower, kBand, edge_color, thickness, true, camera);
    push_world(out, upper, kBand, edge_color, thickness * 0.85F, true, camera);

    for (int index = 0; index < kSpikes; ++index) {
        const float angle = kTau * static_cast<float>(index) / kSpikes + sway;
        const float half = kTau / kSpikes * 0.34F;
        const float height = (index % 2 == 0 ? 5.4F : 3.8F) * scale;
        float spike[3][3]{};
        frame.at(std::cos(angle - half) * radius * 0.98F, top_y, std::sin(angle - half) * radius * 0.98F, spike[0]);
        frame.at(std::cos(angle + half) * radius * 0.98F, top_y, std::sin(angle + half) * radius * 0.98F, spike[1]);
        frame.at(std::cos(angle) * radius * 0.9F, top_y + height, std::sin(angle) * radius * 0.9F, spike[2]);
        const Rgba spike_color = mix(gold, accent, index % 2 == 0 ? 0.25F : 0.55F);
        push_world(out, spike, 3, to_u32(with_alpha(spike_color, 0.82F * alpha)), 0.0F, false, camera);
        if (glow) {
            push_world(out, spike, 3, to_u32(with_alpha(lighten(spike_color, 0.4F), 0.10F * alpha)),
                       std::max(2.0F, 1.6F * model_px), true, camera);
        }
        push_world(out, spike, 3, to_u32(with_alpha(lighten(spike_color, 0.55F), 0.75F * alpha)),
                   std::max(1.0F, 0.24F * model_px), true, camera);
        ImVec2 gem{};
        if (rendering::world::project(spike[2], gem)) {
            const float depth = distance_sq(camera, spike[2]);
            const float radius_px = std::max(1.2F, 0.55F * model_px);
            if (glow) {
                push_circle(out, gem, radius_px * 2.1F, to_u32(with_alpha(lighten(spike_color, 0.5F), 0.16F * alpha)),
                            depth);
            }
            push_circle(out, gem, radius_px, to_u32(with_alpha(lighten(accent, 0.65F), 0.95F * alpha)), depth);
        }
    }
}

void draw_wings(std::vector<Prim>& out, const Frame& frame, const humanoid::Pose& pose, std::uint32_t identifier,
                const Rgba& primary, const Rgba& accent, float scale, float alpha, double seconds, float model_px,
                bool glow, const float* camera) {
    const float phase = static_cast<float>(identifier % 17) * 0.37F;
    const float flap = 0.26F * static_cast<float>(std::sin(seconds * 2.3 + phase)) +
                       0.07F * static_cast<float>(std::sin(seconds * 4.7 + phase * 1.7));
    const float swing_lift = 0.10F * pose.swing_amount * std::sin(pose.swing * 1.3F);
    const float angle = 0.50F + flap + swing_lift;
    const float length = 17.0F * scale;
    const float edge_width = std::max(1.0F, 0.24F * model_px);
    for (int side = -1; side <= 1; side += 2) {
        const float direction = static_cast<float>(side);
        const float root_x = direction * 3.8F * scale;
        const float root_y = 24.4F;
        const float root_z = -2.8F * scale;
        const auto bone = [&](float t, float* point) {
            const float arch = 1.3F * std::sin(kPi * std::clamp(t, 0.0F, 1.0F));
            const float x = root_x + direction * length * t * std::cos(angle);
            const float y = root_y + length * t * std::sin(angle) + arch;
            const float ripple = static_cast<float>(std::sin(static_cast<double>(t) * 6.0 + seconds * 1.6 + phase));
            const float z = root_z - 2.4F * t * scale - 0.5F * scale * t * ripple;
            frame.at(x, y, z, point);
        };
        constexpr int kPrimaries = 5;
        for (int index = 0; index < kPrimaries; ++index) {
            const float t0 = 0.16F + 0.155F * static_cast<float>(index);
            const float t1 = t0 + 0.21F;
            const float mid = (t0 + t1) * 0.5F;
            const float arch = std::sin(kPi * std::clamp(mid, 0.0F, 1.0F));
            const float feather = (6.2F + 8.2F * arch + 1.4F * (1.0F - mid)) * scale;
            const float lean = 0.46F + 0.20F * mid;
            const float norm = std::sqrt(lean * lean + 1.0F);
            float tip_offset[3]{};
            frame.offset(direction * lean / norm * feather, -feather / norm, -(1.2F + 0.35F * index) * scale,
                         tip_offset);
            float tri[3][3]{};
            bone(t0, tri[0]);
            bone(t1, tri[1]);
            bone(mid, tri[2]);
            for (int axis = 0; axis < 3; ++axis) {
                tri[2][axis] += tip_offset[axis];
            }
            const Rgba color = mix(primary, accent, 0.15F + 0.7F * static_cast<float>(index) / (kPrimaries - 1));
            push_world(out, tri, 3, to_u32(with_alpha(color, 0.62F * alpha)), 0.0F, false, camera);
            if (glow) {
                push_world(out, tri, 3, to_u32(with_alpha(lighten(color, 0.35F), 0.10F * alpha)),
                           std::max(2.0F, 1.9F * model_px), true, camera);
            }
            push_world(out, tri, 3, to_u32(with_alpha(lighten(color, 0.55F), 0.72F * alpha)), edge_width, true,
                       camera);
        }
        constexpr int kCoverts = 3;
        for (int index = 0; index < kCoverts; ++index) {
            const float t0 = 0.10F + 0.16F * static_cast<float>(index);
            const float t1 = t0 + 0.22F;
            const float mid = (t0 + t1) * 0.5F;
            const float feather = (4.4F + 3.7F * std::sin(kPi * mid)) * scale;
            const float lean = 0.20F + 0.18F * mid;
            const float norm = std::sqrt(lean * lean + 1.0F);
            float tip_offset[3]{};
            frame.offset(direction * lean / norm * feather, -feather / norm, -1.7F * scale, tip_offset);
            float tri[3][3]{};
            bone(t0, tri[0]);
            bone(t1, tri[1]);
            bone(mid, tri[2]);
            for (int axis = 0; axis < 3; ++axis) {
                tri[2][axis] += tip_offset[axis];
            }
            const Rgba color = mix(accent, primary, 0.25F + 0.18F * index);
            push_world(out, tri, 3, to_u32(with_alpha(color, 0.72F * alpha)), 0.0F, false, camera);
            push_world(out, tri, 3, to_u32(with_alpha(lighten(color, 0.45F), 0.6F * alpha)), edge_width * 0.9F, true,
                       camera);
        }
        float arm[9][3]{};
        for (int index = 0; index < 9; ++index) {
            bone(static_cast<float>(index) / 8.0F, arm[index]);
        }
        const Rgba bone_color = lighten(mix(primary, accent, 0.3F), 0.5F);
        if (glow) {
            push_world(out, arm, 9, to_u32(with_alpha(bone_color, 0.12F * alpha)), std::max(2.0F, 1.7F * model_px),
                       false, camera);
        }
        push_world(out, arm, 9, to_u32(with_alpha(bone_color, 0.85F * alpha)), std::max(1.1F, 0.36F * model_px),
                   false, camera);
    }
}

bool camera_behind(const Frame& frame, const float* camera) {
    const float dx = camera[0] - frame.origin[0];
    const float dz = camera[2] - frame.origin[2];
    const float front = dx * frame.forward[0] + dz * frame.forward[1];
    const float lateral = std::abs(dx * frame.right[0] + dz * frame.right[1]);
    return front < 0.55F * lateral + 0.05F;
}

void draw_cape(std::vector<Prim>& out, const Frame& frame, const Rgba& primary, const Rgba& accent, float scale,
               float alpha, double seconds, float model_px, bool glow, const float* camera) {
    constexpr int kCols = 4;
    constexpr int kRows = 8;
    float grid[kRows + 1][kCols + 1][3]{};
    for (int row = 0; row <= kRows; ++row) {
        const float v = static_cast<float>(row) / kRows;
        const float y = 24.6F - v * 21.8F;
        const float half = (4.3F + 1.8F * v) * scale;
        const float sway = static_cast<float>(std::sin(seconds * 2.4 - v * 4.2)) * (0.25F + 1.9F * v) * scale;
        const float ripple =
            0.8F * v * scale * static_cast<float>(std::sin(seconds * 3.1 - v * 3.0 + 1.0));
        for (int column = 0; column <= kCols; ++column) {
            const float u = static_cast<float>(column) / kCols * 2.0F - 1.0F;
            const float x = u * half + sway + ripple * u;
            const float z = -2.4F * scale - v * 2.4F * scale -
                            (0.4F + 1.0F * v) * scale * static_cast<float>(std::sin(seconds * 2.9 - v * 3.4));
            frame.at(x, y, z, grid[row][column]);
        }
    }
    for (int row = 0; row < kRows; ++row) {
        const float v = (static_cast<float>(row) + 0.5F) / kRows;
        for (int column = 0; column < kCols; ++column) {
            float quad[4][3]{};
            std::copy(grid[row][column], grid[row][column] + 3, quad[0]);
            std::copy(grid[row][column + 1], grid[row][column + 1] + 3, quad[1]);
            std::copy(grid[row + 1][column + 1], grid[row + 1][column + 1] + 3, quad[2]);
            std::copy(grid[row + 1][column], grid[row + 1][column] + 3, quad[3]);
            Rgba cell = mix(primary, accent, v * 0.85F);
            const float shade = 0.78F + 0.22F * (1.0F - v);
            cell = {cell.r * shade, cell.g * shade, cell.b * shade, cell.a};
            push_world(out, quad, 4, to_u32(with_alpha(cell, (0.82F - 0.12F * v) * alpha)), 0.0F, false, camera);
        }
    }
    float top[kCols + 1][3]{};
    float bottom[kCols + 1][3]{};
    for (int column = 0; column <= kCols; ++column) {
        std::copy(grid[0][column], grid[0][column] + 3, top[column]);
        std::copy(grid[kRows][column], grid[kRows][column] + 3, bottom[column]);
    }
    const Rgba trim = lighten(accent, 0.25F);
    if (glow) {
        push_world(out, bottom, kCols + 1, to_u32(with_alpha(trim, 0.14F * alpha)), std::max(2.2F, 2.0F * model_px),
                   false, camera);
    }
    push_world(out, top, kCols + 1, to_u32(with_alpha(lighten(primary, 0.4F), 0.8F * alpha)),
               std::max(1.1F, 0.36F * model_px), false, camera);
    push_world(out, bottom, kCols + 1, to_u32(with_alpha(trim, 0.9F * alpha)), std::max(1.3F, 0.5F * model_px),
               false, camera);
}

void draw_sparkles(std::vector<Prim>& out, const Frame& frame, std::uint32_t identifier, const Rgba& primary,
                   const Rgba& accent, float scale, float alpha, double seconds, bool glow, const float* camera) {
    constexpr int kCount = 12;
    const float phase = static_cast<float>(identifier % 13) * 0.5F;
    for (int index = 0; index < kCount; ++index) {
        const double raw = static_cast<double>(index) / kCount + seconds * 0.075 + phase * 0.008;
        const float u = static_cast<float>(raw - std::floor(raw));
        const float edge_fade = std::sin(kPi * u);
        if (edge_fade < 0.05F) {
            continue;
        }
        const double orbit = index * 2.39996 + seconds * (0.55 + 0.12 * (index % 4)) + phase;
        const float radius = (7.3F + 2.3F * static_cast<float>(std::sin(seconds * 1.3 + index * 1.9))) * scale;
        const float x = std::cos(static_cast<float>(orbit)) * radius;
        const float z = std::sin(static_cast<float>(orbit)) * radius;
        const float height = 2.0F + u * 29.5F;
        float center[3]{};
        frame.at(x, height, z, center);
        float up_offset[3]{};
        frame.offset(0.0F, 0.9F * scale, 0.0F, up_offset);
        const float above[3]{center[0] + up_offset[0], center[1] + up_offset[1], center[2] + up_offset[2]};
        ImVec2 at{};
        ImVec2 up{};
        if (!rendering::world::project(center, at) || !rendering::world::project(above, up)) {
            continue;
        }
        const float unit = std::hypot(up.x - at.x, up.y - at.y);
        const float twinkle = 0.62F + 0.38F * static_cast<float>(std::sin(seconds * 4.0 + index * 1.7));
        const float fade = alpha * edge_fade * twinkle;
        const Rgba color = mix(primary, accent, static_cast<float>((index * 37) % 10) / 9.0F);
        const float depth = distance_sq(camera, center);
        const float star = std::max(2.2F, unit) * (0.75F + 0.25F * twinkle);
        if (glow) {
            push_star(out, at, star * 2.0F, to_u32(with_alpha(color, 0.13F * fade)), depth);
        }
        push_star(out, at, star, to_u32(with_alpha(lighten(color, 0.25F), 0.9F * fade)), depth);
        push_circle(out, at, std::max(0.8F, star * 0.26F), to_u32(with_alpha(lighten(color, 0.8F), fade)), depth);
    }
}

}

Cosmetics::Cosmetics() : Base("visual.cosmetics", "Cosmetics", Category::visual) {
    describe("Client-side vanity drawn over players: halo, wings, cape, crown and orbiting sparkles.");
    halo_.describe("Glowing floating ring above the head.");
    wings_.describe("Animated feathered wings on the back.");
    cape_.describe("A flowing cape down the back, hidden when viewed from the front.");
    crown_.describe("A spiked crown circling the head.");
    sparkles_.describe("Orbiting star sparkles rising around the body.");
    color_.describe("Primary cosmetic color.");
    accent_.describe("Secondary color used for gradients and highlights.");
    mode_.describe("Gradient blends Color into Accent, Solid uses Color only, Rainbow cycles hues over time.");
    scale_.describe("Size multiplier for every cosmetic.");
    players_.describe("Also draws cosmetics on other players.");
    glow_.describe("Soft luminous halos around the shapes.");
}

void Cosmetics::reset() {
    players_shown_.clear();
    world_ = 0;
    received_ = {};
}

void Cosmetics::on_disable() {
    std::lock_guard lock(mutex_);
    reset();
}

void Cosmetics::publish(std::uintptr_t world, std::vector<Shown> players) {
    std::lock_guard lock(mutex_);
    if (world_ != world) {
        reset();
    }
    world_ = world;
    players_shown_ = std::move(players);
    received_ = Clock::now();
}

void Cosmetics::render() {
    std::lock_guard lock(mutex_);
    if (!rendering::world::ready()) {
        reset();
        return;
    }
    const auto now = Clock::now();
    if (now - received_ > std::chrono::milliseconds(300)) {
        return;
    }
    float camera[3]{};
    if (!rendering::world::ahead(0.0F, camera)) {
        return;
    }
    const double seconds = std::chrono::duration<double>(now.time_since_epoch()).count();
    const int style = mode_.index();
    const float size = static_cast<float>(scale_.value());
    const bool draw_glow = glow_.value();
    const bool draw_halo_enabled = halo_.value();
    const bool draw_wings_enabled = wings_.value();
    const bool draw_cape_enabled = cape_.value();
    const bool draw_crown_enabled = crown_.value();
    const bool draw_sparkles_enabled = sparkles_.value();
    if (!draw_halo_enabled && !draw_wings_enabled && !draw_cape_enabled && !draw_crown_enabled &&
        !draw_sparkles_enabled) {
        return;
    }

    Rgba primary;
    Rgba secondary;
    if (style == 2) {
        const float hue = static_cast<float>(std::fmod(seconds * 0.08, 1.0));
        ImGui::ColorConvertHSVtoRGB(hue, 0.62F, 1.0F, primary.r, primary.g, primary.b);
        ImGui::ColorConvertHSVtoRGB(static_cast<float>(std::fmod(static_cast<double>(hue) + 0.14, 1.0)), 0.62F,
                                    1.0F, secondary.r, secondary.g, secondary.b);
        primary.a = 1.0F;
        secondary.a = 1.0F;
    } else {
        const auto& value = color_.value();
        primary = {value[0], value[1], value[2], value[3]};
        if (style == 1) {
            secondary = primary;
        } else {
            const auto& other = accent_.value();
            secondary = {other[0], other[1], other[2], other[3]};
        }
    }
    const float alpha = std::clamp((primary.a + secondary.a) * 0.5F, 0.0F, 1.0F);
    if (alpha <= 0.01F) {
        return;
    }

    std::vector<Prim> prims;
    prims.reserve(players_shown_.size() * 192 + 64);
    for (const Shown& player : players_shown_) {
        float shift[3]{};
        if (!rendering::world::render_offset(player.identifier, player.position, shift)) {
            const float partial = rendering::world::partial_tick();
            for (int axis = 0; axis < 3; ++axis) {
                shift[axis] = (player.previous[axis] - player.position[axis]) * (1.0F - partial);
            }
        }
        float origin[3]{};
        float model_scale = 0.0F;
        humanoid::frame(player.low, player.high, origin, model_scale);
        if (!(model_scale > 0.0F)) {
            continue;
        }
        for (int axis = 0; axis < 3; ++axis) {
            origin[axis] += shift[axis];
        }
        const float height = player.high[1] - player.low[1];
        const float top[3]{origin[0], origin[1] + height, origin[2]};
        ImVec2 feet_screen{};
        ImVec2 top_screen{};
        if (!rendering::world::project(origin, feet_screen) || !rendering::world::project(top, top_screen)) {
            continue;
        }
        const float pixels = std::hypot(top_screen.x - feet_screen.x, top_screen.y - feet_screen.y);
        const float model_px = pixels * model_scale / height;
        if (!(model_px > 0.01F) || model_px > 500.0F) {
            continue;
        }
        const Frame frame = make_frame(origin, model_scale, player.body_yaw);
        if (draw_halo_enabled) {
            draw_halo(prims, frame, primary, secondary, size, alpha, seconds, model_px, draw_glow, camera);
        }
        if (draw_wings_enabled) {
            draw_wings(prims, frame, player, player.identifier, primary, secondary, size, alpha, seconds, model_px,
                       draw_glow, camera);
        }
        if (draw_crown_enabled) {
            draw_crown(prims, frame, primary, secondary, size, alpha, seconds, model_px, draw_glow, camera);
        }
        if (draw_cape_enabled && camera_behind(frame, camera)) {
            draw_cape(prims, frame, primary, secondary, size, alpha, seconds, model_px, draw_glow, camera);
        }
        if (draw_sparkles_enabled) {
            draw_sparkles(prims, frame, player.identifier, primary, secondary, size, alpha, seconds, draw_glow,
                          camera);
        }
    }
    if (prims.empty()) {
        return;
    }
    std::stable_sort(prims.begin(), prims.end(),
                     [](const Prim& left, const Prim& right) { return left.depth > right.depth; });
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    for (const Prim& prim : prims) {
        if (prim.radius > 0.0F) {
            draw->AddCircleFilled(prim.center, prim.radius, prim.color, 10);
        } else if (prim.thickness > 0.0F) {
            draw->AddPolyline(prim.points, prim.count, prim.color,
                              prim.closed ? ImDrawFlags_Closed : ImDrawFlags_None, prim.thickness);
        } else if (prim.count == 3) {
            draw->AddTriangleFilled(prim.points[0], prim.points[1], prim.points[2], prim.color);
        } else if (prim.count == 4) {
            draw->AddQuadFilled(prim.points[0], prim.points[1], prim.points[2], prim.points[3], prim.color);
        }
    }
}

const Registration<Cosmetics> registration;

}
