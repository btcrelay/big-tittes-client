#include "modules/combat/crystalAura/Shared.hpp"

#include "modules/Manager.hpp"
#include "modules/misc/freecam/Freecam.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "modules/misc/clutch/Planner.hpp"
#include "modules/movement/scaffold/Services.hpp"
#include "engine/sdk/actor/Attack.hpp"
#include "engine/sdk/actor/Attributes.hpp"
#include "engine/sdk/actor/Effects.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/actor/NameTag.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/world/Session.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>

namespace bigtittes::engine::hook::impl::crystal_aura {
namespace {

constexpr std::uint32_t kUniqueId = sdk::entity::type_hash("ActorUniqueIDComponent");
constexpr int kProtection = 0;
constexpr int kBlastProtection = 3;
constexpr int kArmorSlots = 4;
// Entity.getCollisionBorderSize, what the crosshair ray grows boxes by
constexpr double kCollisionBorder = 0.1;

// the entry fraction of the segment from `from` along `delta` into the box, if it enters within [0, 1]
std::optional<double> enter(const Vec& from, const Vec& delta, const Box& box, double grow) {
    double near = 0.0;
    double far = 1.0;
    const double origin[3]{from.x, from.y, from.z};
    const double step[3]{delta.x, delta.y, delta.z};
    for (int axis = 0; axis < 3; ++axis) {
        const double low = box.low[axis] - grow;
        const double high = box.high[axis] + grow;
        if (std::abs(step[axis]) < 1.0e-12) {
            if (origin[axis] < low || origin[axis] > high) {
                return std::nullopt;
            }
            continue;
        }
        double first = (low - origin[axis]) / step[axis];
        double second = (high - origin[axis]) / step[axis];
        if (first > second) {
            std::swap(first, second);
        }
        near = std::max(near, first);
        far = std::min(far, second);
        if (near > far + 1.0e-9) {
            return std::nullopt;
        }
    }
    return near;
}

RayHit entity_hit(Context& context, const Vec& from, const Vec& to, double limit, double grow) {
    const Vec delta{to.x - from.x, to.y - from.y, to.z - from.z};
    RayHit best;
    double best_fraction = limit;
    for (const Entity& entity : context.entities) {
        if (entity.identifier == context.self) {
            continue;
        }
        if (const auto fraction = enter(from, delta, entity.box, grow); fraction && *fraction <= best_fraction) {
            best_fraction = *fraction;
            best.kind = RayHit::Kind::entity;
            best.entity = &entity;
            best.point = {from.x + delta.x * *fraction, from.y + delta.y * *fraction, from.z + delta.z * *fraction};
        }
    }
    return best;
}

float armor_reduction(float damage, float armor, float toughness) {
    const float scale = 2.0F + toughness / 4.0F;
    const float effective = std::clamp(armor - damage / scale, armor * 0.2F, 20.0F);
    return damage * (1.0F - effective / 25.0F);
}

// EnchantmentHelper's max level over the worn armour
int max_enchant(Context& context, int id) {
    int best = 0;
    for (int slot = 0; slot < kArmorSlots; ++slot) {
        for (const auto& [enchant, level] : sdk::actor::stack_enchants(targeting::armor_stack(context.player, context.self, slot))) {
            if (enchant == id) {
                best = std::max(best, level);
            }
        }
    }
    return best;
}

float damage_reductions(Context& context, float damage) {
    float armor = 0.0F;
    float toughness = 0.0F;
    for (int slot = 0; slot < kArmorSlots; ++slot) {
        sdk::actor::HeldItem item;
        if (sdk::actor::armor_item(sdk::Actor::from_address(context.player), slot, item) && item.count > 0) {
            armor += static_cast<float>(sdk::actor::armor_defense(item.name));
            toughness += static_cast<float>(sdk::actor::armor_toughness(item.name));
        }
    }
    damage = armor_reduction(damage, armor, toughness);
    if (const auto resistance = sdk::actor::effect(sdk::Actor::from_address(context.player), sdk::actor::Effect::resistance)) {
        const int remaining = 25 - (resistance->amplifier + 1) * 5;
        damage = std::max(damage * static_cast<float>(remaining) / 25.0F, 0.0F);
    }
    if (damage <= 0.0F) {
        return 0.0F;
    }
    const float protection = static_cast<float>(max_enchant(context, kProtection) + 2 * max_enchant(context, kBlastProtection));
    if (protection > 0.0F) {
        damage *= 1.0F - std::clamp(protection, 0.0F, 20.0F) / 25.0F;
    }
    return std::max(damage, 0.0F);
}

// the explosion's reach box and the normalised distance from the feet, -1 when the feet are outside either
double normalized_distance(const Vec& explosion, const Vec& feet) {
    const double diameter = kCrystalPower * 2.0;
    const auto within = [&](double value, double centre) {
        return inside(value, std::floor(centre - diameter - 1.0), std::floor(centre + diameter + 1.0));
    };
    if (!within(feet.x, explosion.x) || !within(feet.y, explosion.y) || !within(feet.z, explosion.z)) {
        return -1.0;
    }
    const double normalized = distance(feet, explosion) / diameter;
    return normalized <= 1.0 ? normalized : -1.0;
}

float raw_damage(double normalized, float density) {
    const double diameter = kCrystalPower * 2.0;
    const double impact = (1.0 - normalized) * density;
    return static_cast<float>((impact * impact + impact) / 2.0 * 7.0 * diameter + 1.0);
}

}

const Entity* Context::find(std::uint32_t identifier) const {
    for (const Entity& entity : entities) {
        if (entity.identifier == identifier) {
            return &entity;
        }
    }
    return nullptr;
}

const Entity* Context::self_entity() const {
    return find(self);
}

double distance(const Vec& a, const Vec& b) {
    return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
}

bool intersects(const Box& a, const Box& b) {
    for (int axis = 0; axis < 3; ++axis) {
        if (a.high[axis] <= b.low[axis] || a.low[axis] >= b.high[axis]) {
            return false;
        }
    }
    return true;
}

bool inside(double value, double low, double high) {
    return value >= low && value <= high;
}

Vec nearest_point(const Vec& from, const Box& box) {
    return {std::clamp(from.x, box.low[0], box.high[0]), std::clamp(from.y, box.low[1], box.high[1]),
            std::clamp(from.z, box.low[2], box.high[2])};
}

Vec interaction_point(const Face& face) {
    const double x = face.pos.x;
    const double y = face.pos.y;
    const double z = face.pos.z;
    switch (face.facing) {
    case 0:
        return {x + 0.5, y, z + 0.5};
    case 2:
        return {x + 0.5, y + 0.75, z};
    case 3:
        return {x + 0.5, y + 0.75, z + 1.0};
    case 4:
        return {x, y + 0.75, z + 0.5};
    case 5:
        return {x + 1.0, y + 0.75, z + 0.5};
    default:
        return {x + 0.5, y + 1.0, z + 0.5};
    }
}

RayHit trace_segment(Context& context, const Vec& from, const Vec& to) {
    const auto block = context.world->raycast(from, to);
    double limit = 1.0 + 1.0e-6;
    RayHit hit;
    if (block.block) {
        hit.kind = RayHit::Kind::block;
        hit.pos = block.pos;
        hit.face = block.face;
        hit.point = block.point;
        const double length = distance(from, to);
        limit = length > 0.0 ? distance(from, block.point) / length : 0.0;
    }
    if (RayHit entity = entity_hit(context, from, to, limit, 0.0); entity.kind == RayHit::Kind::entity) {
        return entity;
    }
    return hit;
}

RayHit normal_reach(Context& context, float yaw, float pitch) {
    const Vec eye = context.eye();
    const auto block = logic::clutch::trace(*context.world, eye, yaw, pitch, kBlockReach);
    RayHit hit;
    double reach = kEntityReach;
    if (block.block) {
        hit.kind = RayHit::Kind::block;
        hit.pos = block.pos;
        hit.face = block.face;
        hit.point = block.point;
        reach = std::min(reach, distance(eye, block.point));
    }
    const Vec direction = logic::clutch::look(yaw, pitch);
    const Vec end{eye.x + direction.x * kEntityReach, eye.y + direction.y * kEntityReach, eye.z + direction.z * kEntityReach};
    if (RayHit entity = entity_hit(context, eye, end, reach / kEntityReach, kCollisionBorder);
        entity.kind == RayHit::Kind::entity) {
        return entity;
    }
    return hit;
}

std::vector<const Entity*> entities_in(const Context& context, const Box& bounds) {
    std::vector<const Entity*> out;
    for (const Entity& entity : context.entities) {
        if (intersects(entity.box, bounds)) {
            out.push_back(&entity);
        }
    }
    return out;
}

bool crystal_base(World& world, const Pos& pos) {
    const std::string& name = world.name(pos);
    return name.find("obsidian") != std::string::npos || name.find("bedrock") != std::string::npos;
}

int find_crystal_slot(std::uintptr_t player) {
    for (int slot = 0; slot < 9; ++slot) {
        sdk::actor::HeldItem item;
        if (sdk::actor::hotbar_item(sdk::Actor::from_address(player), slot, item) && item.count > 0 && item.name.find("end_crystal") != std::string::npos) {
            return slot;
        }
    }
    return -1;
}

int find_obsidian_slot(std::uintptr_t player) {
    for (int slot = 0; slot < 9; ++slot) {
        sdk::actor::HeldItem item;
        if (sdk::actor::hotbar_item(sdk::Actor::from_address(player), slot, item) && item.count > 0 && item.block &&
            item.name.find("obsidian") != std::string::npos) {
            return slot;
        }
    }
    return -1;
}

int count_crystals(std::uintptr_t player) {
    int count = 0;
    for (int slot = 0; slot < 9; ++slot) {
        sdk::actor::HeldItem item;
        if (sdk::actor::hotbar_item(sdk::Actor::from_address(player), slot, item) && item.name.find("end_crystal") != std::string::npos) {
            count += item.count;
        }
    }
    return count;
}

bool holding_crystal(std::uintptr_t player) {
    sdk::actor::HeldItem item;
    return sdk::actor::held_item(sdk::Actor::from_address(player), item) && item.count > 0 && item.name.find("end_crystal") != std::string::npos;
}

float block_density(World& world, const Vec& explosion, const Box& box) {
    const double size[3]{box.high[0] - box.low[0], box.high[1] - box.low[1], box.high[2] - box.low[2]};
    const double x_step = 1.0 / (size[0] * 2.0 + 1.0);
    const double y_step = 1.0 / (size[1] * 2.0 + 1.0);
    const double z_step = 1.0 / (size[2] * 2.0 + 1.0);
    const double x_offset = (1.0 - std::floor(1.0 / x_step) * x_step) / 2.0;
    const double z_offset = (1.0 - std::floor(1.0 / z_step) * z_step) / 2.0;
    if (x_step < 0.0 || y_step < 0.0 || z_step < 0.0) {
        return 0.0F;
    }
    int open = 0;
    int total = 0;
    for (double x = 0.0; x <= 1.0; x += x_step) {
        for (double y = 0.0; y <= 1.0; y += y_step) {
            for (double z = 0.0; z <= 1.0; z += z_step) {
                const Vec sample{box.low[0] + (box.high[0] - box.low[0]) * x + x_offset,
                                 box.low[1] + (box.high[1] - box.low[1]) * y,
                                 box.low[2] + (box.high[2] - box.low[2]) * z + z_offset};
                if (!world.raycast(sample, explosion).block) {
                    ++open;
                }
                ++total;
            }
        }
    }
    return static_cast<float>(open) / static_cast<float>(total);
}

float self_damage(Context& context, const Vec& explosion) {
    const Vec feet{context.view.x, context.view.y, context.view.z};
    const double normalized = normalized_distance(explosion, feet);
    if (normalized < 0.0) {
        return -1.0F;
    }
    const Box box{{context.view.low[0], context.view.low[1], context.view.low[2]},
                  {context.view.high[0], context.view.high[1], context.view.high[2]}};
    return damage_reductions(context, raw_damage(normalized, block_density(*context.world, explosion, box)));
}

bool self_damage_safe(Context& context, const Vec& explosion, bool prevent_suicide, double maximum) {
    const float damage = self_damage(context, explosion);
    if (damage <= 0.0F) {
        return true;
    }
    const auto health = sdk::actor::attribute(sdk::Actor::from_address(context.player), sdk::actor::Attribute::health);
    const auto absorption = sdk::actor::attribute(sdk::Actor::from_address(context.player), sdk::actor::Attribute::absorption);
    const float effective = (health ? health->current : 0.0F) + (absorption ? absorption->current : 0.0F);
    if (prevent_suicide && effective <= damage) {
        return false;
    }
    return damage <= maximum;
}

float efficiency(World& world, const Vec& explosion, const Vec& feet, const Box& box) {
    const double normalized = normalized_distance(explosion, feet);
    if (normalized < 0.0) {
        return -1.0F;
    }
    const float maximum = static_cast<float>(7.0 * kCrystalPower * 2.0 + 1.0);
    return raw_damage(normalized, block_density(world, explosion, box)) / maximum;
}

logic::clutch::Body predict(Context& context, const Entity& target, bool attack_lift, bool knockback) {
    logic::clutch::Body body;
    body.x = target.feet.x;
    body.y = target.feet.y;
    body.z = target.feet.z;
    body.half_width = (target.box.high[0] - target.box.low[0]) * 0.5;
    body.height = target.box.high[1] - target.box.low[1];
    body.on_ground = target.on_ground;
    double motion[3]{target.feet.x - target.previous.x, target.feet.y - target.previous.y, target.feet.z - target.previous.z};
    if (attack_lift) {
        constexpr double kLift = 0.4;
        motion[1] = target.on_ground ? std::min(kLift, motion[1] / 2.0 + kLift) : kLift;
        if (knockback) {
            const double dx = context.view.x - target.feet.x;
            const double dz = context.view.z - target.feet.z;
            const double horizontal = std::sqrt(dx * dx + dz * dz);
            motion[0] = motion[0] / 2.0 - dx / horizontal * 0.3;
            motion[2] = motion[2] / 2.0 - dz / horizontal * 0.3;
        }
    }
    logic::clutch::Simulation simulation(*context.world, body, {});
    simulation.clear_input();
    simulation.finish();
    std::copy(std::begin(motion), std::end(motion), simulation.body().motion);
    for (int tick = 0; tick < 3; ++tick) {
        simulation.tick();
    }
    return simulation.body();
}

Vec blend_aim(const Vec& center, const Vec& precise, double accuracy) {
    return {std::lerp(center.x, precise.x, accuracy), std::lerp(center.y, precise.y, accuracy),
            std::lerp(center.z, precise.z, accuracy)};
}

void managed_look(const std::optional<rotation::Turn>& turn, const sdk::actor::View& view, float& yaw, float& pitch) {
    if (turn) {
        rotation::look(*turn, view, yaw, pitch);
        return;
    }
    yaw = view.yaw;
    pitch = view.pitch;
}

void aim(std::optional<rotation::Turn>& turn, const sdk::actor::View& view, const Vec& eye, const Vec& point, float speed,
         bool silent) {
    if (!turn || turn->silent != silent) {
        turn = rotation::start(view, silent);
    }
    turn->speed = speed;
    turn->complete = false;
    turn->clamp_to_remaining = true;
    turn->tolerance = 0.0F;
    turn->scale_axes = true;
    turn->acceleration = rotation::Acceleration::linear;
    turn->has_point = false;
    float yaw = 0.0F;
    float pitch = 0.0F;
    managed_look(turn, view, yaw, pitch);
    logic::clutch::rotation_to(eye, point, yaw, turn->target_yaw, turn->target_pitch);
}

bool use_on(std::uintptr_t player, const Pos& pos, int face) {
    return logic::scaffold::build_block(player, pos.x, pos.y, pos.z, face);
}

namespace {
std::atomic<Clock::rep> used_from_at{0};
}

bool use_from(std::uintptr_t player, int slot, const Pos& pos, int face) {
    const auto player_ref = sdk::Actor::from_address(player);
    // the use packet carries the slot it was made with and the server selects it, so the real select back right
    // after tells it the hand again; the client never sees the slot change between two frames
    const int held = sdk::actor::quiet_select(player_ref, slot);
    if (held == -1) {
        return false;
    }
    const bool used = use_on(player, pos, face);
    sdk::actor::select_slot(player_ref, held);
    used_from_at = Clock::now().time_since_epoch().count();
    return used;
}

bool used_from_recently() {
    const Clock::duration since = Clock::now().time_since_epoch() - Clock::duration{used_from_at.load()};
    return since < std::chrono::seconds(1);
}

void attack_entity(std::uintptr_t player, const Entity& entity) {
    const auto player_ref = sdk::Actor::from_address(player);
    // the attack slot doesn't animate the arm, a real click swings first
    sdk::actor::swing(player_ref);
    const float position[3]{static_cast<float>(entity.feet.x), static_cast<float>(entity.feet.y),
                            static_cast<float>(entity.feet.z)};
    (void)sdk::actor::attack(player_ref, sdk::actor::actor_of(player_ref, entity.identifier), position);
}

std::int64_t unique_id(std::uintptr_t player, std::uint32_t identifier) {
    std::int64_t unique = 0;
    const std::uintptr_t actor = sdk::actor::actor_of(sdk::Actor::from_address(player), identifier).address();
    if (actor == 0 || !sdk::entity::read_bytes(sdk::entity::find_component(sdk::Actor::from_address(actor), kUniqueId, sizeof(unique)), &unique, sizeof(unique))) {
        return 0;
    }
    return unique;
}

bool singleplayer(std::uintptr_t player) {
    return sdk::world::world_kind(sdk::LocalPlayer::from_address(player)) == sdk::world::WorldKind::local;
}

bool freecam_on() {
    auto* freecam = client::feature::Manager::instance().find<client::feature::impl::misc::Freecam>();
    return freecam != nullptr && freecam->is_enabled();
}

}
