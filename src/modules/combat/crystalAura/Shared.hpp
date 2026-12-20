#pragma once

#include "modules/combat/crystalAura/CrystalAura.hpp"
#include "engine/hook/rotation/Turn.hpp"
#include "modules/misc/blockIn/Placement.hpp"
#include "modules/misc/clutch/Simulation.hpp"
#include "engine/sdk/actor/View.hpp"

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace bigtittes::engine::hook::impl::crystal_aura {

using client::feature::impl::combat::CrystalAura;
using logic::block_in::Box;
using logic::block_in::Pos;
using logic::block_in::Vec;
using logic::block_in::World;
using Clock = std::chrono::steady_clock;

// ExplosionType.CRYSTAL
inline constexpr float kCrystalPower = 6.0F;
// normal reach ray: the managed rotation through the vanilla block and entity reach
inline constexpr double kBlockReach = 4.5;
inline constexpr double kEntityReach = 3.0;

// one entity of this tick: its box, feet and last tick's feet
struct Entity {
    std::uint32_t identifier = 0;
    Box box;
    Vec feet;
    Vec previous;
    bool crystal = false;
    bool player = false;
    bool on_ground = false;
};

// everything one tick reads once: the player, the blocks around and the entities
struct Context {
    std::uintptr_t player = 0;
    sdk::actor::View view;
    std::uint32_t self = 0;
    // last tick's feet, for the moving-closer checks
    Vec previous;
    std::vector<Entity> entities;
    World* world = nullptr;

    [[nodiscard]] Vec eye() const {
        return {view.x, view.y + sdk::actor::kEyeHeight, view.z};
    }
    [[nodiscard]] const Entity* find(std::uint32_t identifier) const;
    [[nodiscard]] const Entity* self_entity() const;
};

// a DirectionalPosition: a block and one of its faces
struct Face {
    Pos pos;
    int facing = 1;
    bool operator==(const Face&) const = default;
};

struct RayHit {
    enum class Kind { miss, block, entity } kind = Kind::miss;
    Pos pos;
    int face = -1;
    Vec point;
    const Entity* entity = nullptr;
};

// geometry
[[nodiscard]] double distance(const Vec& a, const Vec& b);
[[nodiscard]] bool intersects(const Box& a, const Box& b);
[[nodiscard]] bool inside(double value, double low, double high);
// the point of the box closest to `from` (RotationUtil.M)
[[nodiscard]] Vec nearest_point(const Vec& from, const Box& box);
[[nodiscard]] Vec interaction_point(const Face& face);
// RayTraceUtil.b: the first block or entity (not ours) on the segment
[[nodiscard]] RayHit trace_segment(Context& context, const Vec& from, const Vec& to);
// rotationManager.getNormalReachRayTrace along a look
[[nodiscard]] RayHit normal_reach(Context& context, float yaw, float pitch);
// every entity of the tick whose box meets `bounds`, ours included like the game's entity getter
[[nodiscard]] std::vector<const Entity*> entities_in(const Context& context, const Box& bounds);
[[nodiscard]] bool crystal_base(World& world, const Pos& pos);

// inventory
[[nodiscard]] int find_crystal_slot(std::uintptr_t player);
[[nodiscard]] int find_obsidian_slot(std::uintptr_t player);
[[nodiscard]] int count_crystals(std::uintptr_t player);
[[nodiscard]] bool holding_crystal(std::uintptr_t player);

// damage, CrystalAura's own explosion maths (1.12+ factor 7)
[[nodiscard]] float block_density(World& world, const Vec& explosion, const Box& box);
// the damage the explosion does to us after armour, resistance and blast protection; -1 out of reach
[[nodiscard]] float self_damage(Context& context, const Vec& explosion);
[[nodiscard]] bool self_damage_safe(Context& context, const Vec& explosion, bool prevent_suicide, double maximum);
// raw damage on a body over the explosion's maximum, -1 out of reach
[[nodiscard]] float efficiency(World& world, const Vec& explosion, const Vec& feet, const Box& box);

// BlockPathPlanner's simulated target: three ticks of its movement with the keys let go, optionally lifted
// like a hit just landed (and pushed away from us when `knockback`)
[[nodiscard]] logic::clutch::Body predict(Context& context, const Entity& target, bool attack_lift, bool knockback);

// the shared aim: the adaptive controller with a fixed target rotation
void aim(std::optional<rotation::Turn>& turn, const sdk::actor::View& view, const Vec& eye, const Vec& point,
         float speed, bool silent);
void managed_look(const std::optional<rotation::Turn>& turn, const sdk::actor::View& view, float& yaw, float& pitch);
[[nodiscard]] Vec blend_aim(const Vec& center, const Vec& precise, double accuracy);

// clicks the game would make on the crosshair: use on a block face, attack on an entity
bool use_on(std::uintptr_t player, const Pos& pos, int face);
// the use with another hotbar slot, held only for the use and given back in the same tick
bool use_from(std::uintptr_t player, int slot, const Pos& pos, int face);
// a use_from went out lately, so the server's answer selecting that slot may still be on its way
[[nodiscard]] bool used_from_recently();
void attack_entity(std::uintptr_t player, const Entity& entity);
// the crystal's unique id for the client-side removal Predict does
[[nodiscard]] std::int64_t unique_id(std::uintptr_t player, std::uint32_t identifier);
[[nodiscard]] bool singleplayer(std::uintptr_t player);
[[nodiscard]] bool freecam_on();

}
