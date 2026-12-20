#include "rendering/world/View.hpp"

#include "engine/math/Angle.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/Options.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/actor/Status.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "rendering/ui/Canvas.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <mutex>

namespace bigtittes::rendering::world {
namespace {

using Clock = std::chrono::steady_clock;

using namespace engine::sdk::entity::component;
constexpr std::uint32_t kRenderPosition = engine::sdk::entity::type_hash("RenderPositionComponent");
constexpr std::size_t kRenderPositionSize = 12;
// a render position further than this from the tick position is stale (respawn, teleport) and gets ignored
constexpr float kMaxRenderOffset = 4.0F;
constexpr float kRadians = engine::logic::kRadiansPerDegree;
constexpr float kNear = 0.05F;
constexpr auto kTick = std::chrono::milliseconds(50);
constexpr auto kCaptureAge = std::chrono::milliseconds(200);
constexpr float kWorldLimit = 32'000'000.0F;

// a point relative to the camera origin maps to X = x . d + x[3] (same for Y, W); the screen is center + (X, -Y) / W.
// the game's view * projection and the fallback camera built from the player both fit this shape
struct Camera {
    bool valid = false;
    std::optional<CameraEye> eye;
    float origin[3]{};
    float x[4]{};
    float y[4]{};
    float w[4]{};
    ImVec2 center{};
};

struct Clip {
    float x = 0.0F;
    float y = 0.0F;
    float w = 0.0F;
};

Camera camera;
float alpha = 1.0F;
float last_previous[3]{};
Clock::time_point ticked_at{};

std::uintptr_t read_pointer(std::uintptr_t address) {
    std::uintptr_t value = 0;
    return address != 0 && engine::sdk::entity::read_bytes(address, &value, sizeof(value)) ? value : 0;
}

bool finite(const float* values, int count) {
    for (int index = 0; index < count; ++index) {
        if (!std::isfinite(values[index]) || std::abs(values[index]) > 1.0e4F) {
            return false;
        }
    }
    return true;
}

Clip clip(const float* point) {
    const float d[3]{point[0] - camera.origin[0], point[1] - camera.origin[1], point[2] - camera.origin[2]};
    return {camera.x[0] * d[0] + camera.x[1] * d[1] + camera.x[2] * d[2] + camera.x[3],
            camera.y[0] * d[0] + camera.y[1] * d[1] + camera.y[2] * d[2] + camera.y[3],
            camera.w[0] * d[0] + camera.w[1] * d[1] + camera.w[2] * d[2] + camera.w[3]};
}

ImVec2 to_screen(const Clip& point) {
    return {camera.center.x + point.x / point.w, camera.center.y - point.y / point.w};
}

struct Raw {
    engine::sdk::LocalPlayer player;
    std::uintptr_t registry = 0;
    Clock::time_point sampled_at{};
    float view[16]{};
    float projection[16]{};
    float origin[3]{};
};

// the eye point moves every frame while walking; read at present time it can already belong to the next frame,
// which shows up as boxes swimming around static blocks. a copy taken during the level render stays in step
std::mutex captured_mutex;
Raw captured;
// the frame being presented was recorded one renderLevel earlier than the newest capture
Raw presented;

bool current(const Raw& raw, engine::sdk::LocalPlayer player, std::uintptr_t registry, Clock::time_point now) {
    return player && registry != 0 && raw.player == player && raw.registry == registry &&
        now - raw.sampled_at < kCaptureAge;
}

std::optional<CameraEye> eye_of(const Raw& raw) {
    const float* view = raw.view;
    // View transforms positions relative to the render origin. Undo its local translation to find the optical eye.
    const auto cross = [](const float* a, const float* b) -> std::array<float, 3> {
        return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
    };
    const auto first = cross(view + 4, view + 8);
    const auto second = cross(view + 8, view);
    const auto third = cross(view, view + 4);
    const float determinant = view[0] * first[0] + view[1] * first[1] + view[2] * first[2];
    if (raw.registry == 0 || std::abs(determinant) < 1.0e-6F) {
        return std::nullopt;
    }
    CameraEye eye{raw.player, raw.registry};
    const std::array inverse_columns{first, second, third};
    for (int axis = 0; axis < 3; ++axis) {
        const auto& column = inverse_columns[axis];
        eye.position[axis] =
            raw.origin[axis] - (view[12] * column[0] + view[13] * column[1] + view[14] * column[2]) / determinant;
    }
    if (!std::all_of(eye.position.begin(), eye.position.end(),
                     [](float value) { return std::abs(value) <= kWorldLimit; })) {
        return std::nullopt;
    }
    return eye;
}

bool read_game(engine::sdk::LocalPlayer player, Raw& raw) {
    auto client = engine::sdk::actor::local_client();
    if (!client) {
        client = engine::sdk::actor::client_of(player);
    }
    if (layout::Camera::ClientMatrices == 0 || !client) {
        return false;
    }
    const std::uintptr_t matrices =
        read_pointer(read_pointer(client.address() + layout::Camera::ClientMatrices) + layout::Camera::Matrices);
    const std::uintptr_t source =
        read_pointer(read_pointer(client.address() + layout::Camera::ClientCamera) + layout::Camera::Camera);
    float* view = raw.view;
    float* projection = raw.projection;
    float* origin = raw.origin;
    if (matrices == 0 || source == 0 ||
        !engine::sdk::entity::read_bytes(matrices + layout::Camera::View, view, sizeof(raw.view)) ||
        !engine::sdk::entity::read_bytes(matrices + layout::Camera::Projection, projection, sizeof(raw.projection)) ||
        !engine::sdk::entity::read_bytes(source + layout::Camera::Origin, origin, sizeof(raw.origin)) ||
        !finite(view, 16) || !finite(projection, 16) ||
        !std::all_of(origin, origin + 3, [](float value) { return std::abs(value) <= kWorldLimit; })) {
        return false;
    }
    // the live projection carries this frame's fov; only its x/y scale is taken, and only when the aspect agrees
    float live[16]{};
    if (layout::Camera::LiveProjection != 0 &&
        engine::sdk::entity::read_bytes(source + layout::Camera::LiveProjection, live, sizeof(live)) &&
        live[0] > 0.01F && live[5] > 0.01F && live[0] < 1000.0F && live[5] < 1000.0F && projection[0] > 0.01F &&
        projection[5] > 0.01F) {
        const float ratio = live[5] / live[0];
        if (std::abs(projection[5] / projection[0] - ratio) < ratio * 0.01F) {
            projection[0] = live[0];
            projection[5] = live[5];
        }
    }
    raw.player = player;
    raw.registry = engine::sdk::entity::registry_of(engine::sdk::as_actor(player));
    raw.sampled_at = Clock::now();
    return true;
}

// windows: the frame's own view and projection, so bobbing, f5, zoom and sprint fov all line up
bool from_game(engine::sdk::LocalPlayer player, const ImVec2& display) {
    Raw raw;
    const auto registry = engine::sdk::entity::registry_of(engine::sdk::as_actor(player));
    {
        std::lock_guard lock(captured_mutex);
        if (current(presented, player, registry, Clock::now())) {
            raw = presented;
        }
    }
    if (!raw.player && !read_game(player, raw)) {
        return false;
    }
    const float* view = raw.view;
    const float* projection = raw.projection;
    const float* origin = raw.origin;
    // glm keeps matrices column-major, so with the floats taken row by row a point transforms as d * view * projection
    float combined[16]{};
    for (int row = 0; row < 4; ++row) {
        for (int column = 0; column < 4; ++column) {
            float sum = 0.0F;
            for (int k = 0; k < 4; ++k) {
                sum += view[row * 4 + k] * projection[k * 4 + column];
            }
            combined[row * 4 + column] = sum;
        }
    }
    const float half_width = display.x * 0.5F;
    const float half_height = display.y * 0.5F;
    for (int row = 0; row < 4; ++row) {
        camera.x[row] = combined[row * 4 + 0] * half_width;
        camera.y[row] = combined[row * 4 + 1] * half_height;
        camera.w[row] = combined[row * 4 + 3];
    }
    std::copy(origin, origin + 3, camera.origin);
    camera.eye = eye_of(raw);
    return true;
}

// fallback: eye and rotation from the player, fov from the options; drifts with view bobbing and f5
bool from_player(engine::sdk::LocalPlayer player, const float* state, const ImVec2& display) {
    float rotation[2]{};
    if (!engine::sdk::entity::read_floats(
            engine::sdk::entity::find_component(engine::sdk::as_actor(player), kActorRotation, kActorRotationSize), rotation, 2) ||
        !std::isfinite(rotation[1])) {
        return false;
    }
    for (int axis = 0; axis < 3; ++axis) {
        camera.origin[axis] = state[axis + 3] + (state[axis] - state[axis + 3]) * alpha;
    }
    const float pitch = rotation[0] * kRadians;
    const float yaw = rotation[1] * kRadians;
    const float forward[3]{-std::sin(yaw) * std::cos(pitch), -std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
    // forward x world up; for yaw 0 (facing +z) that's -x, the player's right
    const float right[3]{-std::cos(yaw), 0.0F, -std::sin(yaw)};
    const float up[3]{right[1] * forward[2] - right[2] * forward[1], right[2] * forward[0] - right[0] * forward[2],
                      right[0] * forward[1] - right[1] * forward[0]};
    const float focal = display.y * 0.5F / std::tan(engine::sdk::options::field_of_view() * kRadians * 0.5F);
    for (int axis = 0; axis < 3; ++axis) {
        camera.x[axis] = right[axis] * focal;
        camera.y[axis] = up[axis] * focal;
        camera.w[axis] = forward[axis];
    }
    camera.x[3] = camera.y[3] = camera.w[3] = 0.0F;
    return true;
}

bool project_corners(const float* low, const float* high, std::array<ImVec2, 8>& out) {
    for (int index = 0; index < 8; ++index) {
        const float point[3]{index & 1 ? high[0] : low[0], index & 2 ? high[1] : low[1], index & 4 ? high[2] : low[2]};
        const Clip projected = clip(point);
        // a corner behind the camera can't be drawn as a convex face; the box is skipped for that frame
        if (projected.w < kNear) {
            return false;
        }
        out[index] = to_screen(projected);
    }
    return true;
}

}

void update() {
    camera.valid = false;
    camera.eye.reset();
    const auto player = engine::sdk::actor::local_player();
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    if (!player || !engine::sdk::actor::in_world() || display.x <= 0.0F || display.y <= 0.0F) {
        return;
    }
    float state[6]{};
    if (!engine::sdk::entity::read_floats(engine::sdk::entity::find_component(engine::sdk::as_actor(player), kStateVector, kStateVectorSize),
                                          state, 6) ||
        !std::isfinite(state[0])) {
        return;
    }
    const auto now = Clock::now();
    // the previous position moves once per game tick, which is the only tick clock readable here
    if (state[3] != last_previous[0] || state[4] != last_previous[1] || state[5] != last_previous[2]) {
        std::copy(state + 3, state + 6, last_previous);
        ticked_at = now;
    }
    alpha = std::clamp(std::chrono::duration<float>(now - ticked_at) / kTick, 0.0F, 1.0F);
    camera.center = {display.x * 0.5F, display.y * 0.5F};
    if (from_game(player, display)) {
        // the game's origin is already this frame's interpolated eye; reading back how far it sits along the tick's
        // movement gives the game's own partial tick, so boxes move in step with the world
        const float dx = state[0] - state[3];
        const float dz = state[2] - state[5];
        const float moved = dx * dx + dz * dz;
        if (moved > 1.0e-4F) {
            alpha = std::clamp(((camera.origin[0] - state[3]) * dx + (camera.origin[2] - state[5]) * dz) / moved, 0.0F,
                               1.0F);
        }
        camera.valid = true;
        return;
    }
    camera.valid = from_player(player, state, display);
}

void capture() {
    const auto player = engine::sdk::actor::local_player();
    Raw raw;
    const bool valid = player && read_game(player, raw);
    std::lock_guard lock(captured_mutex);
    presented = valid && current(captured, raw.player, raw.registry, raw.sampled_at) ? captured : raw;
    captured = valid ? raw : Raw{};
}

std::optional<CameraEye> latest_camera_eye(engine::sdk::LocalPlayer player) {
    const auto registry = engine::sdk::entity::registry_of(engine::sdk::as_actor(player));
    std::lock_guard lock(captured_mutex);
    return current(captured, player, registry, Clock::now()) ? eye_of(captured) : std::nullopt;
}

std::optional<CameraEye> rendered_camera_eye() {
    return camera.eye;
}

bool ready() {
    return camera.valid;
}

float partial_tick() {
    return alpha;
}

bool ahead(float distance, float* out) {
    if (!camera.valid) {
        return false;
    }
    // the depth row of the camera transform points where the camera looks
    const float length = std::sqrt(camera.w[0] * camera.w[0] + camera.w[1] * camera.w[1] + camera.w[2] * camera.w[2]);
    if (!(length > 0.0F)) {
        return false;
    }
    for (int axis = 0; axis < 3; ++axis) {
        out[axis] = camera.origin[axis] + camera.w[axis] / length * distance;
    }
    return true;
}

bool project(const float* point, ImVec2& out) {
    if (!camera.valid) {
        return false;
    }
    const Clip projected = clip(point);
    if (projected.w < kNear) {
        return false;
    }
    out = to_screen(projected);
    return true;
}

#ifdef _WIN32
bool mask_translation(const float* from, const float* to, std::array<float, 4>& translation) {
    if (!camera.valid)
        return false;
    const Clip source = clip(from);
    const Clip destination = clip(to);
    if (!(source.w > kNear && destination.w > kNear))
        return false;
    const float w = destination.w - source.w;
    const float x = (destination.x - source.x) / camera.center.x;
    const float y = (destination.y - source.y) / camera.center.y;
    translation = {(x + w) * 0.5F, (w - y) * 0.5F, w, 1.0F / source.w};
    return finite(translation.data(), 4);
}

bool screen_rays(const float* point, ScreenRays& out) {
    if (!camera.valid)
        return false;
    const float a[9]{camera.x[0], camera.x[1], camera.x[2], camera.y[0], camera.y[1], camera.y[2],
                     camera.w[0], camera.w[1], camera.w[2]};
    const float c0 = a[4] * a[8] - a[5] * a[7], c1 = a[5] * a[6] - a[3] * a[8], c2 = a[3] * a[7] - a[4] * a[6];
    const float determinant = a[0] * c0 + a[1] * c1 + a[2] * c2;
    if (std::abs(determinant) < 1.0e-12F)
        return false;
    const float scale = 1.0F / determinant;
    // inverse = adjugate / determinant, kept row-major so the shader does a plain mul
    out.inverse = {c0 * scale, (a[2] * a[7] - a[1] * a[8]) * scale, (a[1] * a[5] - a[2] * a[4]) * scale,
                   c1 * scale, (a[0] * a[8] - a[2] * a[6]) * scale, (a[2] * a[3] - a[0] * a[5]) * scale,
                   c2 * scale, (a[1] * a[6] - a[0] * a[7]) * scale, (a[0] * a[4] - a[1] * a[3]) * scale};
    const float translation[3]{camera.x[3], camera.y[3], camera.w[3]};
    for (int row = 0; row < 3; ++row) {
        out.eye[row] = -(out.inverse[row * 3] * translation[0] + out.inverse[row * 3 + 1] * translation[1] +
                         out.inverse[row * 3 + 2] * translation[2]);
        out.point[row] = point[row] - camera.origin[row];
    }
    out.center = {camera.center.x, camera.center.y};
    return finite(out.inverse.data(), 9) && finite(out.eye.data(), 3);
}
#endif

bool render_offset(std::uint32_t identifier, const float* tick_position, float* offset) {
    const auto player = engine::sdk::actor::local_player();
    float drawn[3]{};
    if (!player ||
        !engine::sdk::entity::read_floats(
            engine::sdk::entity::find_component(engine::sdk::as_actor(player), identifier, kRenderPosition, kRenderPositionSize), drawn, 3)) {
        return false;
    }
    float squared = 0.0F;
    for (int axis = 0; axis < 3; ++axis) {
        offset[axis] = drawn[axis] - tick_position[axis];
        squared += offset[axis] * offset[axis];
    }
    return std::isfinite(squared) && squared < kMaxRenderOffset * kMaxRenderOffset;
}

void box_filled(ImDrawList* draw, const float* low, const float* high, ImU32 color) {
    std::array<ImVec2, 8> screen{};
    if (!camera.valid || !project_corners(low, high, screen)) {
        return;
    }
    // corner index bits: 1 = high x, 2 = high y, 4 = high z
    static constexpr int kFaces[6][4]{{0, 1, 3, 2}, {4, 6, 7, 5}, {0, 4, 5, 1},
                                      {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 5, 7, 3}};
    // back faces project with the opposite winding, and the anti-aliased fringe only works for one of them
    const ImDrawListFlags flags = draw->Flags;
    draw->Flags &= ~ImDrawListFlags_AntiAliasedFill;
    for (const auto& face : kFaces) {
        draw->AddQuadFilled(screen[face[0]], screen[face[1]], screen[face[2]], screen[face[3]], color);
    }
    draw->Flags = flags;
}

void box_outline(ImDrawList* draw, const float* low, const float* high, ImU32 color, float thickness) {
    std::array<ImVec2, 8> screen{};
    if (!camera.valid || !project_corners(low, high, screen)) {
        return;
    }
    static constexpr int kEdges[12][2]{{0, 1}, {1, 3}, {3, 2}, {2, 0}, {4, 5}, {5, 7},
                                       {7, 6}, {6, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    for (const auto& edge : kEdges) {
        draw->AddLine(screen[edge[0]], screen[edge[1]], color, thickness);
    }
}

void line(ImDrawList* draw, const float* from, const float* to, ImU32 color, float thickness) {
    if (!camera.valid) {
        return;
    }
    Clip a = clip(from);
    Clip b = clip(to);
    if (a.w < kNear && b.w < kNear) {
        return;
    }
    // clip the end behind the camera onto the near plane, in clip space so it stays straight on screen
    if (a.w < kNear || b.w < kNear) {
        Clip& behind = a.w < kNear ? a : b;
        const Clip& front = a.w < kNear ? b : a;
        const float t = (kNear - front.w) / (behind.w - front.w);
        behind = {front.x + (behind.x - front.x) * t, front.y + (behind.y - front.y) * t, kNear};
    }
    draw->AddLine(to_screen(a), to_screen(b), color, thickness);
}

void text(ImDrawList* draw, const float* point, std::string_view label, ImU32 color, float scale) {
    ImVec2 at{};
    if (!project(point, at)) {
        return;
    }
    using ui::canvas::Font;
    const float width = ui::canvas::text_width(Font::regular, scale, label);
    ui::canvas::text(draw, Font::regular, scale, {at.x - width * 0.5F, at.y}, color, label);
}

}
