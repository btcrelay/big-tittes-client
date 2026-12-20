#pragma once

#include "engine/sdk/world/vectors/Vec3.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace bigtittes::replay {

using engine::sdk::world::Vec3;
using Time = std::uint32_t;
using Color = std::uint32_t;

inline constexpr int kTileSize = 8;
inline constexpr int kTileCells = kTileSize * kTileSize * kTileSize;
inline constexpr std::size_t kMaxTiles = 1536;
inline constexpr std::size_t kMaxChanges = 120000;
inline constexpr std::size_t kMaxFrames = 2401;
inline constexpr std::size_t kMaxFootageFrameBytes = 768 * 1024;
inline constexpr std::size_t kMaxFootageBytes = 384 * 1024 * 1024;
inline constexpr int kFootageRate = 60;
inline constexpr int kFootageWidth = 1920;
inline constexpr int kFootageHeight = 1080;
inline constexpr std::size_t kMaxActors = 32;
inline constexpr std::size_t kMaxMarkers = 512;
inline constexpr std::size_t kMaxSoundEvents = 8192;
inline constexpr std::size_t kMaxParticleEvents = 8192;
inline constexpr std::size_t kMaxActorEvents = 8192;
inline constexpr std::size_t kMaxAnimationEvents = 4096;
inline constexpr std::size_t kMaxAnimationTargets = 128;
inline constexpr std::size_t kMaxAnimationExpression = 1024;
inline constexpr std::size_t kMaxResourceName = 256;
inline constexpr std::size_t kMaxItemEnchantments = 64;
inline constexpr std::size_t kMaxBlockNames = 4096;
inline constexpr std::size_t kMaxKeys = 128;
inline constexpr Time kMaxDuration = 120000;
inline constexpr std::size_t kMaxFootageFrames = kMaxDuration / 1000 * kFootageRate + 2;

enum class Material : std::uint8_t {
    air,
    grass,
    dirt,
    stone,
    sand,
    water,
    leaves,
    wood,
    glass,
    snow,
    ice,
    lava,
    brick,
    dark,
    pink,
    metal,
    crop,
    ore,
    wool,
    deepslate,
    unknown,
    count
};

struct Cell {
    int x = 0;
    int y = 0;
    int z = 0;
    bool operator==(const Cell&) const = default;
};

struct CellHash {
    std::size_t operator()(const Cell& cell) const noexcept;
};

[[nodiscard]] Cell tile_of(Cell cell);
[[nodiscard]] int cell_index(Cell cell);
[[nodiscard]] Cell cell_at(Cell tile, int index);
[[nodiscard]] Material material_of(std::string_view block);

struct Tile {
    Cell key;
    std::array<Material, kTileCells> blocks{};
    std::array<std::uint16_t, kTileCells> block_names{};
};

struct Change {
    Time time = 0;
    Cell tile;
    std::uint16_t cell = 0;
    Material material = Material::air;
    std::uint16_t block_name = 0;
};

struct Camera {
    Vec3 position;
    float pitch = 0;
    float yaw = 0;
    float fov = 70;
};

enum class ActorKind : std::uint8_t { player, creature, item, count };

struct EquipmentEnchantment {
    std::int16_t id = 0;
    std::int16_t level = 0;
};

struct EquipmentItem {
    std::string name;
    std::int16_t aux = 0;
    std::uint8_t count = 0;
    bool enchanted = false;
    int damage = 0;
    std::vector<EquipmentEnchantment> enchantments;
};

struct Actor {
    std::uint32_t id = 0;
    ActorKind kind = ActorKind::player;
    Vec3 feet;
    float width = 0.6F;
    float height = 1.8F;
    float yaw = 0;
    float pitch = 0;
    float gait = 0;
    Color tint = 0;
    bool crouching = false;
    std::uint64_t runtime_id = 0;
    std::int64_t unique_id = 0;
    std::string type;
    EquipmentItem main_hand;
    EquipmentItem off_hand;
    std::array<EquipmentItem, 4> armor;
};

struct Frame {
    Time time = 0;
    Camera pov;
    std::vector<Actor> actors;
};

enum class MarkerKind : std::uint8_t { manual, attack, jump, block, count };

struct Marker {
    Time time = 0;
    MarkerKind kind = MarkerKind::manual;
    std::string label;
};

enum class SoundAction : std::uint8_t { play, stop, count };

struct SoundEvent {
    Time time = 0;
    SoundAction action = SoundAction::play;
    std::string name;
    // Bedrock's PlaySound carries fixed-point coordinates. Keep the original integers for native playback.
    Cell packet_position;
    float volume = 1;
    float pitch = 1;
    std::int32_t loop_count = 0;
    bool stop_all = false;
    bool stop_music = false;
};

struct ParticleEvent {
    Time time = 0;
    std::string name;
    Vec3 position;
    std::int64_t actor_unique_id = -1;
    std::uint8_t dimension = 0;
};

struct ActorEvent {
    Time time = 0;
    std::uint64_t runtime_id = 0;
    std::uint8_t event = 0;
    std::int32_t data = 0;
};

struct AnimationEvent {
    Time time = 0;
    std::vector<std::uint64_t> runtime_ids;
    std::string animation;
    std::string next_state;
    std::string stop_expression;
    std::string controller;
    float blend_out = 0;
};

struct FootageFrame {
    Time time = 0;
    std::vector<std::uint8_t> game;
    // Empty when the BigTittes overlay did not change the final image.
    std::vector<std::uint8_t> with_modules;
};

enum class CameraMode : std::uint8_t { pov, follow, free, path, count };
enum class Ease : std::uint8_t { linear, smooth, cut, count };

struct Keyframe {
    Time time = 0;
    Camera camera;
    Ease ease = Ease::smooth;
};

struct Edit {
    Time in = 0;
    Time out = 0;
    float speed = 1;
    CameraMode mode = CameraMode::pov;
    std::uint32_t subject = 0;
    Camera free_camera;
    std::vector<Keyframe> keys;
    bool hide_actors = false;
    bool hide_modules = false;
};

struct Clip {
    std::string title;
    std::uint64_t created = 0;
    std::vector<Tile> tiles;
    std::vector<Change> changes;
    std::vector<Frame> frames;
    std::vector<Marker> markers;
    Edit edit;
    std::vector<SoundEvent> sounds;
    std::vector<ParticleEvent> particles;
    std::vector<ActorEvent> actor_events;
    std::vector<std::string> block_names;
    std::vector<AnimationEvent> animations;
    std::vector<FootageFrame> footage;

    [[nodiscard]] Time duration() const;
};

struct ClipInfo {
    std::filesystem::path path;
    std::string title;
    std::uint64_t created = 0;
    Time duration = 0;
};

[[nodiscard]] std::string clock_label(Time time, bool milliseconds = false);
void trim_capture_gaps(Clip& clip);
[[nodiscard]] Frame evaluate(const Clip& clip, double time);
[[nodiscard]] Camera camera_at(const Edit& edit, const Frame& frame, double time);
void set_key(Edit& edit, Keyframe key);

[[nodiscard]] bool save_clip(const std::filesystem::path& path, const Clip& clip, std::string& error);
[[nodiscard]] bool load_clip(const std::filesystem::path& path, Clip& clip, std::string& error);
[[nodiscard]] std::vector<ClipInfo> list_clips(const std::filesystem::path& folder, std::string& error);

}
