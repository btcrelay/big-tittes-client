#include "modules/hud/replay/Clip.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>

namespace bigtittes::replay {
namespace {

int tile_axis(int value) {
    return value / kTileSize - (value % kTileSize < 0);
}

float angle(float a, float b, float t) {
    return a + std::remainder(b - a, 360.0F) * t;
}

Camera mix(const Camera& a, const Camera& b, float t) {
    return {a.position.lerp(b.position, t), std::lerp(a.pitch, b.pitch, t), angle(a.yaw, b.yaw, t),
            std::lerp(a.fov, b.fov, t)};
}

const Actor* find_actor(const Frame& frame, std::uint32_t id) {
    const auto actor = std::ranges::find(frame.actors, id, &Actor::id);
    return actor == frame.actors.end() ? nullptr : &*actor;
}

}

std::size_t CellHash::operator()(const Cell& cell) const noexcept {
    return static_cast<std::uint32_t>(cell.x) * 73856093U ^ static_cast<std::uint32_t>(cell.y) * 19349663U ^
        static_cast<std::uint32_t>(cell.z) * 83492791U;
}

Cell tile_of(Cell cell) {
    return {tile_axis(cell.x), tile_axis(cell.y), tile_axis(cell.z)};
}

int cell_index(Cell cell) {
    const Cell tile = tile_of(cell);
    return (cell.y - tile.y * kTileSize) * kTileSize * kTileSize + (cell.z - tile.z * kTileSize) * kTileSize + cell.x -
        tile.x * kTileSize;
}

Cell cell_at(Cell tile, int index) {
    return {tile.x * kTileSize + index % kTileSize, tile.y * kTileSize + index / (kTileSize * kTileSize),
            tile.z * kTileSize + (index / kTileSize) % kTileSize};
}

Material material_of(std::string_view block) {
    using M = Material;
    if (block.empty() || block == "air" || block == "cave_air" || block == "void_air")
        return M::air;
    if (block == "grass" || block == "grass_block" || block == "mycelium" || block == "podzol" ||
        block.find("moss") != block.npos)
        return M::grass;
    if (block.find("flower") != block.npos || block.find("sapling") != block.npos ||
        block.find("tallgrass") != block.npos || block.find("short_grass") != block.npos ||
        block.find("torch") != block.npos || block.find("button") != block.npos)
        return M::air;
    static constexpr std::pair<std::string_view, M> rules[]{
        {"cherry_leaves", M::pink}, {"lava", M::lava},           {"water", M::water},   {"ice", M::ice},
        {"snow", M::snow},          {"deepslate", M::deepslate}, {"obsidian", M::dark}, {"blackstone", M::dark},
        {"bedrock", M::dark},       {"dirt", M::dirt},           {"mud", M::dirt},      {"sand", M::sand},
        {"end_stone", M::sand},     {"leaves", M::leaves},       {"glass", M::glass},   {"planks", M::wood},
        {"log", M::wood},           {"wood", M::wood},           {"bamboo", M::wood},   {"brick", M::brick},
        {"terracotta", M::brick},   {"netherrack", M::brick},    {"ore", M::ore},       {"iron", M::metal},
        {"gold", M::metal},         {"copper", M::metal},        {"wool", M::wool},     {"wheat", M::crop},
        {"cactus", M::crop},        {"grass", M::crop},          {"stone", M::stone},   {"andesite", M::stone},
        {"gravel", M::stone},       {"granite", M::stone},       {"diorite", M::stone}};
    for (const auto& [part, material] : rules) {
        if (block.find(part) != block.npos)
            return material;
    }
    return M::unknown;
}

Time Clip::duration() const {
    return frames.empty() ? 0 : frames.back().time;
}

void trim_capture_gaps(Clip& clip) {
    constexpr Time interruption = 1000;
    constexpr Time snapshot_interval = 50;
    std::vector<Time> times;
    times.reserve(clip.frames.size() + clip.footage.size());
    for (const auto& frame : clip.frames)
        times.push_back(frame.time);
    for (const auto& frame : clip.footage)
        times.push_back(frame.time);
    std::ranges::sort(times);

    struct Gap {
        Time in;
        Time out;
    };
    std::vector<Gap> gaps;
    for (std::size_t i = 1; i < times.size(); ++i) {
        if (times[i] - times[i - 1] < interruption)
            continue;
        const Gap gap{times[i - 1] + snapshot_interval, times[i]};
        const auto key = std::ranges::lower_bound(clip.edit.keys, gap.in, {}, &Keyframe::time);
        // Keep authored timing when the gap contains a camera key or the whole selected range.
        if ((key != clip.edit.keys.end() && key->time < gap.out) ||
            (clip.edit.in >= gap.in && clip.edit.out <= gap.out))
            continue;
        gaps.push_back(gap);
    }
    if (gaps.empty())
        return;

    const auto retime = [&](Time time) {
        Time removed = 0;
        for (const auto& gap : gaps) {
            if (time <= gap.in)
                break;
            removed += std::min(time, gap.out) - gap.in;
        }
        return time - removed;
    };
    const auto retime_samples = [&](auto& samples) {
        for (auto& sample : samples)
            sample.time = retime(sample.time);
    };
    retime_samples(clip.frames);
    retime_samples(clip.footage);
    retime_samples(clip.changes);
    retime_samples(clip.markers);
    retime_samples(clip.sounds);
    retime_samples(clip.particles);
    retime_samples(clip.actor_events);
    retime_samples(clip.animations);
    retime_samples(clip.edit.keys);
    clip.edit.in = retime(clip.edit.in);
    clip.edit.out = retime(clip.edit.out);
}

std::string clock_label(Time time, bool milliseconds) {
    char text[32]{};
    const auto minutes = time / 60000;
    const auto seconds = (time / 1000) % 60;
    if (milliseconds)
        std::snprintf(text, sizeof(text), "%02u:%02u.%03u", minutes, seconds, time % 1000);
    else
        std::snprintf(text, sizeof(text), "%02u:%02u", minutes, seconds);
    return text;
}

Frame evaluate(const Clip& clip, double time) {
    if (clip.frames.empty())
        return {};
    const auto next = std::upper_bound(clip.frames.begin(), clip.frames.end(), time, [](double at, const Frame& frame) {
        return at < frame.time;
    });
    if (next == clip.frames.begin())
        return *next;
    const Frame& previous = *std::prev(next);
    if (next == clip.frames.end() || next->time - previous.time > 500)
        return previous;
    const float t = static_cast<float>((time - previous.time) / (next->time - previous.time));
    Frame out = previous;
    out.time = static_cast<Time>(time);
    if (previous.pov.position.distance_squared(next->pov.position) < 144)
        out.pov = mix(previous.pov, next->pov, t);
    for (auto& actor : out.actors) {
        const Actor* following = find_actor(*next, actor.id);
        if (!following || following->kind != actor.kind || actor.feet.distance_squared(following->feet) >= 144)
            continue;
        actor.feet = actor.feet.lerp(following->feet, t);
        actor.yaw = angle(actor.yaw, following->yaw, t);
        actor.pitch = std::lerp(actor.pitch, following->pitch, t);
        actor.gait = std::lerp(actor.gait, following->gait, t);
    }
    return out;
}

Camera camera_at(const Edit& edit, const Frame& frame, double time) {
    if (edit.mode == CameraMode::free)
        return edit.free_camera;
    if (edit.mode == CameraMode::follow) {
        const Actor* subject = find_actor(frame, edit.subject);
        if (!subject)
            return frame.pov;
        const float yaw = subject->yaw * std::numbers::pi_v<float> / 180;
        const Vec3 behind{std::sin(yaw), 0.0F, -std::cos(yaw)};
        const Vec3 shoulder{std::cos(yaw), 0.0F, std::sin(yaw)};
        return {subject->feet + behind * 4.5F + shoulder * 1.0F + Vec3{0, subject->height + 1, 0}, 24,
                subject->yaw - 12, 72};
    }
    if (edit.mode != CameraMode::path || edit.keys.empty())
        return frame.pov;
    const auto next = std::upper_bound(edit.keys.begin(), edit.keys.end(), time, [](double at, const Keyframe& key) {
        return at < key.time;
    });
    if (next == edit.keys.begin())
        return next->camera;
    const auto& from = *std::prev(next);
    if (next == edit.keys.end() || next->ease == Ease::cut)
        return from.camera;
    float t = static_cast<float>((time - from.time) / (next->time - from.time));
    if (next->ease == Ease::smooth)
        t = t * t * (3 - 2 * t);
    return mix(from.camera, next->camera, t);
}

void set_key(Edit& edit, Keyframe key) {
    auto entry = std::ranges::lower_bound(edit.keys, key.time, {}, &Keyframe::time);
    if (entry != edit.keys.end() && entry->time == key.time)
        *entry = key;
    else if (edit.keys.size() < kMaxKeys)
        edit.keys.insert(entry, key);
}

}
