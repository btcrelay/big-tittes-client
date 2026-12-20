#include "engine/hook/Manager.hpp"
#include "engine/hook/authInput/AuthInput.hpp"
#include "engine/hook/container/Screen.hpp"
#include "engine/hook/localPlayer/Turn.hpp"

#include "modules/Manager.hpp"
#include "modules/misc/mlg/Mlg.hpp"
#include "modules/movement/fly/Fly.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/math/Angle.hpp"
#include "modules/movement/scaffold/Services.hpp"
#include "engine/sdk/actor/Attributes.hpp"
#include "engine/sdk/actor/Effects.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/actor/Movement.hpp"
#include "engine/sdk/actor/View.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/ui/Screen.hpp"
#include "engine/sdk/world/Block.hpp"
#include "platform/Input.hpp"
#include "rendering/Overlay.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

namespace bigtittes::engine::hook::impl::mlg {
namespace {

using client::feature::impl::misc::Mlg;
using Clock = std::chrono::steady_clock;
using platform::input::Action;

using namespace sdk::entity::component;

constexpr std::uintptr_t kDelta = 24;
constexpr std::string_view kInventoryItems = "inventory_items";
constexpr std::string_view kHotbarItems = "hotbar_items";
constexpr std::string_view kWaterBucket = "water_bucket";
constexpr std::string_view kBucket = "bucket";
constexpr std::string_view kCobweb = "web";
// what the original never swaps out of the hotbar to make room
constexpr std::string_view kNonRemovable[]{"water_bucket", "bucket", "web"};
using sdk::actor::kHotbarSlots;
constexpr int kInventorySlots = 27;
constexpr int kMaxSimulatedTicks = 50;
constexpr int kWorldBottom = -64;
constexpr int kProtection = 0;
constexpr int kFeatherFalling = 2;
// the game's survival pick range (GameMode::getPickRange 5.6), not java's 4.5: a tick drops you 3 blocks, and a
// web only catches you if a tick ends with you inside it, so every block of reach counts
constexpr double kReach = 5.6;
constexpr float kRadians = logic::kDegreesPerRadian;
constexpr auto kTick = std::chrono::milliseconds(50);
constexpr auto kScreenGone = std::chrono::milliseconds(250);
constexpr auto kOpenGrace = std::chrono::milliseconds(1500);

enum class Phase { idle, equipping, aiming, conserving_water };
enum class Result { success, pending, failure };

struct Block {
    int x = 0;
    int y = 0;
    int z = 0;
};

struct State {
    Phase phase = Phase::idle;
    double accumulated_fall = 0.0;
    double last_y = 0.0;
    bool have_last_y = false;
    std::optional<Block> target;
    std::optional<Block> last_place;
    std::string item;
    bool aiming = false;
    float aim_yaw = 0.0F;
    float aim_pitch = 0.0F;
    bool use_down = false;
    Clock::time_point placement_timer{};
    Clock::time_point conserve_timer{};
    Clock::time_point click_timer{};
    double click_wait = 0.0;
    Clock::time_point ticked_at{};
    // inventory screen work: opened by us, a swap to make, a close to do
    bool gui_opened = false;
    Clock::time_point opened_at{};
    Clock::time_point screen_ticked{};
    std::optional<container::Move> swap;
    bool close_requested = false;
};

std::mutex state_mutex;
State state;
std::atomic_bool silent_rotation{false};
std::atomic<float> silent_yaw{0.0F};
std::atomic<float> silent_pitch{0.0F};

Mlg* module() {
    return client::feature::Manager::instance().enabled<Mlg>();
}

std::string block_name(std::uintptr_t player, int x, int y, int z) {
    return sdk::world::bare_block_name(sdk::world::block_at(sdk::LocalPlayer::from_address(player), x, y, z));
}

bool liquid(std::string_view name) {
    return name.find("water") != std::string_view::npos || name.find("lava") != std::string_view::npos;
}

struct Body {
    float position[3]{};
    float motion[3]{};
    float box[6]{};
    bool on_ground = false;
};

bool read_body(sdk::Actor player, Body& out) {
    const std::uintptr_t vector = sdk::entity::find_component(player, kStateVector, kStateVectorSize);
    return sdk::entity::read_floats(vector, out.position, 3) &&
        sdk::entity::read_floats(vector + kDelta, out.motion, 3) &&
        sdk::entity::read_floats(sdk::entity::find_component(player, kShape, kShapeSize), out.box, 6) &&
        ((out.on_ground = sdk::entity::has_component(player, kOnGround)), true);
}

// where the fall ends: the player's box dropped tick by tick (gravity 0.08, drag 0.98, air drag 0.91 sideways) until
// it meets a solid block under its footprint; the highest such block is the landing block
std::optional<Block> predict_landing(std::uintptr_t player, const Body& body) {
    double low[3]{body.box[0], body.box[1], body.box[2]};
    double high[3]{body.box[3], body.box[4], body.box[5]};
    double motion[3]{body.motion[0], body.motion[1], body.motion[2]};
    for (int tick = 0; tick <= kMaxSimulatedTicks; ++tick) {
        motion[1] = (motion[1] - 0.08) * 0.98;
        const double next_y = low[1] + motion[1];
        std::optional<Block> landing;
        for (int x = static_cast<int>(std::floor(low[0] + motion[0]));
             x <= static_cast<int>(std::floor(high[0] + motion[0] - 1.0e-4)); ++x) {
            for (int z = static_cast<int>(std::floor(low[2] + motion[2]));
                 z <= static_cast<int>(std::floor(high[2] + motion[2] - 1.0e-4)); ++z) {
                for (int y = static_cast<int>(std::floor(low[1])); y >= static_cast<int>(std::floor(next_y)); --y) {
                    if (sdk::world::solid_at(sdk::LocalPlayer::from_address(player), x, y, z) && y + 1 > next_y && (!landing || y > landing->y)) {
                        landing = Block{x, y, z};
                    }
                }
            }
        }
        if (landing) {
            return landing;
        }
        for (const int axis : {0, 2}) {
            low[axis] += motion[axis];
            high[axis] += motion[axis];
            motion[axis] *= 0.91;
        }
        low[1] = next_y;
        high[1] += motion[1];
        if (low[1] <= kWorldBottom) {
            return std::nullopt;
        }
    }
    return std::nullopt;
}

// straight down from the feet to the first block that isn't passable, measured like the original (to its bottom)
float ground_distance(std::uintptr_t player, const Body& body) {
    if (body.on_ground || body.motion[1] == 0.0F) {
        return 0.0F;
    }
    const int x = static_cast<int>(std::floor(body.position[0]));
    const int z = static_cast<int>(std::floor(body.position[2]));
    for (int y = static_cast<int>(std::floor(body.box[1])); y > kWorldBottom; --y) {
        if (sdk::world::solid_at(sdk::LocalPlayer::from_address(player), x, y, z)) {
            return body.box[1] - static_cast<float>(y);
        }
    }
    return 100000.0F;
}

int enchant(const std::vector<std::pair<int, int>>& enchants, int id) {
    for (const auto& [enchant, level] : enchants) {
        if (enchant == id) {
            return level;
        }
    }
    return 0;
}

// fall damage after jump boost, the armour's protection and feather falling, and resistance
float fall_damage(sdk::Actor player, float distance) {
    float reduction = 0.0F;
    if (const auto boost = sdk::actor::effect(player, sdk::actor::Effect::jump_boost)) {
        reduction = static_cast<float>(boost->amplifier) + 1.0F;
    }
    float damage = std::ceil(distance - 3.0F - reduction);
    if (damage <= 0.0F) {
        return 0.0F;
    }
    std::uint32_t self = 0;
    if (!sdk::entity::read_bytes(player.address() + kContextIdentifier, &self, sizeof(self))) {
        return damage;
    }
    int points = 0;
    for (int piece = 0; piece < 4; ++piece) {
        const auto enchants = sdk::actor::stack_enchants(targeting::armor_stack(player.address(), self, piece));
        if (const int protection = enchant(enchants, kProtection); protection > 0) {
            points += static_cast<int>(std::floor((6.0F + protection * protection) / 3.0F * 0.75F));
        }
        if (const int feather = enchant(enchants, kFeatherFalling); feather > 0) {
            points += static_cast<int>(std::floor((6.0F + feather * feather) / 3.0F * 2.5F));
        }
    }
    points = std::min(points, 20);
    damage *= (25.0F - static_cast<float>(points)) / 25.0F;
    if (const auto resistance = sdk::actor::effect(player, sdk::actor::Effect::resistance)) {
        damage *= std::max(0.0F, 25.0F - static_cast<float>(resistance->amplifier + 1) * 5.0F) / 25.0F;
    }
    return damage;
}

bool should_activate(const Mlg& mlg, std::uintptr_t player, const Body& body) {
    const auto player_ref = sdk::Actor::from_address(player);
    if (rendering::is_menu_visible() || !rendering::is_game_cursor_locked()) {
        return false;
    }
    const int fx = static_cast<int>(std::floor(body.position[0]));
    const int fz = static_cast<int>(std::floor(body.position[2]));
    const std::string feet = block_name(player, fx, static_cast<int>(std::floor(body.box[1] + 0.1F)), fz);
    if (state.accumulated_fall < 2.0 || body.motion[1] == 0.0F || sdk::actor::is_creative(player_ref) ||
        sdk::actor::is_flying() || sdk::actor::in_liquid(player_ref) || feet == "web" || feet == "ladder" ||
        feet == "vine" || body.on_ground) {
        return false;
    }
    const auto* fly = client::feature::Manager::instance().find<client::feature::impl::movement::Fly>();
    if (fly != nullptr && fly->is_enabled()) {
        return false;
    }
    float predicted = 0.0F;
    if (const auto landing = predict_landing(player, body)) {
        for (int offset = 0; offset <= 3; ++offset) {
            if (liquid(block_name(player, landing->x, landing->y + offset, landing->z))) {
                return false;
            }
        }
        predicted = body.box[1] - static_cast<float>(landing->y + 1);
    }
    const float distance = std::max(predicted, ground_distance(player, body));
    if (distance <= 0.0F) {
        return false;
    }
    const float damage = fall_damage(player_ref, distance);
    const auto health = sdk::actor::attribute(player_ref, sdk::actor::Attribute::health);
    const float remaining = (health ? health->current : 20.0F) - damage;
    if (mlg.on_x_damage() && damage >= static_cast<float>(mlg.health())) {
        return true;
    }
    return mlg.on_lethal_fall() && remaining <= 0.0F;
}

bool hotbar(sdk::Actor player, int slot, sdk::actor::HeldItem& item) {
    return sdk::actor::hotbar_item(player, slot, item) && item.count > 0 && !item.name.empty() && item.name != "air";
}

bool inventory(sdk::Actor player, int slot, sdk::actor::HeldItem& item) {
    return sdk::actor::inventory_item(player, kHotbarSlots + slot, item) && item.count > 0 && !item.name.empty() &&
        item.name != "air";
}

int find_hotbar(std::uintptr_t player, std::string_view name) {
    sdk::actor::HeldItem item;
    for (int slot = 0; slot < kHotbarSlots; ++slot) {
        if (hotbar(sdk::Actor::from_address(player), slot, item) && item.name == name) {
            return slot;
        }
    }
    return -1;
}

int find_inventory(std::uintptr_t player, std::string_view name) {
    sdk::actor::HeldItem item;
    for (int slot = 0; slot < kInventorySlots; ++slot) {
        if (inventory(sdk::Actor::from_address(player), slot, item) && item.name == name) {
            return slot;
        }
    }
    return -1;
}

// an empty hotbar slot, or one holding something the original is allowed to swap away
int replace_slot(std::uintptr_t player) {
    const auto player_ref = sdk::Actor::from_address(player);
    sdk::actor::HeldItem item;
    for (int slot = 0; slot < kHotbarSlots; ++slot) {
        if (!hotbar(player_ref, slot, item)) {
            return slot;
        }
    }
    for (int slot = 0; slot < kHotbarSlots; ++slot) {
        if (hotbar(player_ref, slot, item) &&
            std::none_of(std::begin(kNonRemovable), std::end(kNonRemovable), [&](std::string_view kept) {
                return item.name == kept;
            })) {
            return slot;
        }
    }
    return -1;
}

bool click_ready(const Mlg& mlg) {
    return mlg.click_delay_max() <= 0.0 ||
        Clock::now() - state.click_timer >= std::chrono::duration<double, std::milli>(state.click_wait);
}

bool screen_up() {
    return Clock::now() - state.screen_ticked < kScreenGone;
}

Result close_inventory(const Mlg& mlg) {
    if (!screen_up()) {
        state.gui_opened = false;
        state.close_requested = false;
        return Result::success;
    }
    if (!state.gui_opened) {
        return Result::failure;
    }
    if (click_ready(mlg)) {
        state.close_requested = true;
    }
    return Result::pending;
}

Result open_inventory(const Mlg& mlg, std::uintptr_t player) {
    if (screen_up()) {
        state.gui_opened = true;
        return Result::success;
    }
    if (state.gui_opened && Clock::now() - state.opened_at < kOpenGrace) {
        return Result::pending;
    }
    if (click_ready(mlg) && sdk::ui::open_inventory(sdk::LocalPlayer::from_address(player))) {
        state.click_timer = Clock::now();
        state.click_wait = mlg.click_delay();
        state.gui_opened = true;
        state.opened_at = Clock::now();
    }
    return Result::pending;
}

// hotbar: select it; inventory: open the screen, swap it onto the hotbar, the next tick finds it there
Result equip(const Mlg& mlg, std::uintptr_t player, std::string_view name, bool hotbar_only_ok, int inventory_slot,
             int hotbar_slot) {
    const auto player_ref = sdk::Actor::from_address(player);
    if (hotbar_slot >= 0) {
        if (const Result closed = close_inventory(mlg); closed != Result::success) {
            return closed;
        }
        if (sdk::actor::selected_slot(player_ref) != hotbar_slot) {
            sdk::actor::select_slot(player_ref, hotbar_slot);
        }
        return Result::success;
    }
    if (!mlg.check_inventory() || inventory_slot < 0 || hotbar_only_ok) {
        return Result::failure;
    }
    const int target = replace_slot(player);
    if (target < 0) {
        return Result::failure;
    }
    // queued before the screen opens: the turn listener stops while it's up, so no later tick would queue it
    if (!state.swap && !state.close_requested) {
        state.swap = container::Move{kInventoryItems, inventory_slot, kHotbarItems, target};
    }
    const Result opened = open_inventory(mlg, player);
    (void)name;
    return opened == Result::failure ? Result::failure : Result::pending;
}

// the original's slot choice: a water bucket in the hotbar, then a cobweb, then the inventory in the same order
Result equip_available(const Mlg& mlg, std::uintptr_t player) {
    if (mlg.use_buckets()) {
        if (const int slot = find_hotbar(player, kWaterBucket); slot >= 0) {
            state.item = kWaterBucket;
            return equip(mlg, player, kWaterBucket, false, -1, slot);
        }
    }
    if (mlg.use_cobwebs()) {
        if (const int slot = find_hotbar(player, kCobweb); slot >= 0) {
            state.item = kCobweb;
            return equip(mlg, player, kCobweb, false, -1, slot);
        }
    }
    if (!mlg.check_inventory()) {
        return Result::failure;
    }
    if (mlg.use_buckets()) {
        if (const int slot = find_inventory(player, kWaterBucket); slot >= 0) {
            state.item = kWaterBucket;
            return equip(mlg, player, kWaterBucket, false, slot, -1);
        }
    }
    if (mlg.use_cobwebs()) {
        if (const int slot = find_inventory(player, kCobweb); slot >= 0) {
            state.item = kCobweb;
            return equip(mlg, player, kCobweb, false, slot, -1);
        }
    }
    return Result::failure;
}

// where the look goes: on top of the block for placing, the middle of the water block for picking it back up
void aim_at(const Body& body, const std::optional<Block>& block, bool pickup, float current_yaw) {
    if (!block) {
        state.aim_yaw = current_yaw;
        state.aim_pitch = 90.0F;
    } else {
        const double point[3]{block->x + 0.5, block->y + (pickup ? 0.5 : 1.0), block->z + 0.5};
        const double dx = point[0] - body.position[0];
        const double dy = point[1] - body.position[1];
        const double dz = point[2] - body.position[2];
        state.aim_yaw = static_cast<float>(std::atan2(-dx, dz) * kRadians);
        state.aim_pitch = static_cast<float>(-std::atan2(dy, std::hypot(dx, dz)) * kRadians);
    }
    state.aiming = true;
}

bool aimed(const sdk::actor::View& player) {
    return std::abs(logic::wrap_degrees(state.aim_yaw - player.yaw)) <= 1.0 &&
        std::abs(state.aim_pitch - player.pitch) <= 1.0;
}

// the original's liquid raytrace for the pickup: from the eye along the look, true when it meets that water before
// anything solid. the game's own hit result skips liquids
bool looking_at_water(std::uintptr_t player, const Body& body, const sdk::actor::View& view, const Block& water) {
    const double yaw = view.yaw / kRadians;
    const double pitch = view.pitch / kRadians;
    const double direction[3]{-std::sin(yaw) * std::cos(pitch), -std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
    for (double travelled = 0.0; travelled <= kReach; travelled += 0.05) {
        const int x = static_cast<int>(std::floor(body.position[0] + direction[0] * travelled));
        const int y = static_cast<int>(std::floor(body.position[1] + direction[1] * travelled));
        const int z = static_cast<int>(std::floor(body.position[2] + direction[2] * travelled));
        const std::string name = block_name(player, x, y, z);
        if (x == water.x && y == water.y && z == water.z && liquid(name)) {
            return true;
        }
        if (sdk::world::solid_at(sdk::LocalPlayer::from_address(player), x, y, z)) {
            return false;
        }
    }
    return false;
}

// the block the placement ray hits, along the real look or the silent rotation. our own ray from this frame's eye
// instead of the game's hit result, which trails the position and loses the tick a web needs
bool placement_hit(const Mlg& mlg, const sdk::actor::View& view, logic::scaffold::Hit& hit) {
    hit = mlg.silent_aim() ? logic::scaffold::raycast(view, state.aim_yaw, state.aim_pitch, kReach)
                           : logic::scaffold::raycast(view, view.yaw, view.pitch, kReach);
    return hit.block;
}

bool looking_at(const logic::scaffold::Hit& hit, const std::optional<Block>& target, bool pickup) {
    if (!hit.block || hit.face != 1) {
        return false;
    }
    if (!target) {
        return true;
    }
    const int dx = std::abs(hit.x - target->x);
    const int dy = std::abs(hit.y - target->y);
    const int dz = std::abs(hit.z - target->z);
    return pickup ? (dx == 0 && dy <= 1 && dz == 0) : (dx <= 1 && dy <= 1 && dz <= 1);
}

void release_use() {
    if (state.use_down) {
        platform::input::send(Action::use, false);
        state.use_down = false;
    }
}

// a use press still down survives the reset and lets go on the next tick: pressing and releasing in one frame is
// a click the game never sees
void reset() {
    if (state.aiming) {
        logic::scaffold::release_rotation();
    }
    silent_rotation = false;
    const bool gui = state.gui_opened;
    const auto screen_ticked = state.screen_ticked;
    const bool use_down = state.use_down;
    state = {};
    state.use_down = use_down;
    state.gui_opened = gui;
    state.close_requested = gui;
    state.screen_ticked = screen_ticked;
}

// one press of use, like the original's tap of the use key
void press_use() {
    platform::input::send(Action::use, true);
    state.use_down = true;
}

Result place(const Mlg& mlg, std::uintptr_t player, const Body& body, const sdk::actor::View& view,
             const std::optional<Block>& target, bool pickup, std::optional<Clock::time_point> timeout) {
    if (timeout && Clock::now() - *timeout >= std::chrono::milliseconds(1000)) {
        return Result::failure;
    }
    if (const Result closed = close_inventory(mlg); closed != Result::success) {
        return closed;
    }
    if (pickup) {
        if (!target || !looking_at_water(player, body, view, *target)) {
            return Result::pending;
        }
        press_use();
        return Result::success;
    }
    logic::scaffold::Hit hit;
    if (!placement_hit(mlg, view, hit) || !looking_at(hit, target, false)) {
        return Result::pending;
    }
    // the game's own build call, right now: a replayed use press lands a frame or more later, and at 3 blocks a tick
    // that's the ground. with silent aim the server already has the silent rotation
    if (!logic::scaffold::build_block(player, hit.x, hit.y, hit.z, 1)) {
        return Result::pending;
    }
    state.last_place = Block{hit.x, hit.y + 1, hit.z};
    return Result::success;
}

void logic_tick(Mlg& mlg, std::uintptr_t player) {
    const auto player_ref = sdk::Actor::from_address(player);
    Body body;
    sdk::actor::View view;
    if (!read_body(player_ref, body) || !sdk::actor::read_view(player_ref, view)) {
        return;
    }
    if (state.use_down) {
        platform::input::send(Action::use, false);
        state.use_down = false;
    }
    const double y = body.position[1];
    if (state.have_last_y) {
        const double change = y - state.last_y;
        if (change > 0.0) {
            state.accumulated_fall = 0.0;
        } else if (change < 0.0) {
            state.accumulated_fall -= change;
        }
    }
    if (body.on_ground) {
        state.accumulated_fall = 0.0;
    }
    state.last_y = y;
    state.have_last_y = true;

    if (state.phase == Phase::idle && !should_activate(mlg, player, body)) {
        return;
    }
    if (body.on_ground && (state.phase == Phase::equipping || state.phase == Phase::aiming)) {
        reset();
        return;
    }
    if (body.box[1] < kWorldBottom) {
        reset();
        return;
    }
    if (state.phase == Phase::aiming || state.phase == Phase::equipping) {
        state.target = predict_landing(player, body);
        const Result equipped = equip_available(mlg, player);
        if (equipped == Result::failure) {
            reset();
            return;
        }
        if (equipped == Result::pending) {
            return;
        }
        if (state.phase == Phase::equipping) {
            state.phase = Phase::aiming;
        }
    }
    switch (state.phase) {
    case Phase::idle:
        state.phase = Phase::equipping;
        break;
    case Phase::equipping:
        break;
    case Phase::aiming: {
        aim_at(body, state.target, false, view.yaw);
        if (mlg.silent_aim()) {
            silent_yaw = state.aim_yaw;
            silent_pitch = state.aim_pitch;
            silent_rotation = true;
        } else {
            logic::scaffold::rotate_to(state.aim_yaw, state.aim_pitch, mlg.aim_speed(), 0.1F, true);
            logic::scaffold::Hit hit;
            if (!(placement_hit(mlg, view, hit) && looking_at(hit, state.target, false)) && !aimed(view)) {
                return;
            }
        }
        const Result placed = place(mlg, player, body, view, state.target, false, std::nullopt);
        if (placed == Result::failure) {
            reset();
            return;
        }
        if (placed == Result::pending) {
            return;
        }
        if (state.item == kWaterBucket && mlg.pick_up_water()) {
            state.placement_timer = Clock::now();
            state.conserve_timer = Clock::now();
            state.phase = Phase::conserving_water;
            break;
        }
        reset();
        return;
    }
    case Phase::conserving_water: {
        if (Clock::now() - state.conserve_timer < std::chrono::milliseconds(100)) {
            return;
        }
        if (!state.last_place) {
            reset();
            return;
        }
        silent_rotation = false;
        aim_at(body, state.last_place, true, view.yaw);
        logic::scaffold::rotate_to(state.aim_yaw, state.aim_pitch, mlg.aim_speed(), 0.1F, true);
        sdk::actor::HeldItem held;
        const bool holding = sdk::actor::held_item(player_ref, held) && held.name == kBucket;
        if (!holding) {
            const int slot = find_hotbar(player, kBucket);
            const Result equipped =
                equip(mlg, player, kBucket, false,
                      slot < 0 ? (mlg.check_inventory() ? find_inventory(player, kBucket) : -1) : -1, slot);
            if (equipped == Result::failure) {
                reset();
                return;
            }
            if (equipped == Result::pending) {
                return;
            }
        }
        if (Clock::now() - state.placement_timer < std::chrono::milliseconds(150)) {
            return;
        }
        const Result placed = place(mlg, player, body, view, state.last_place, true, state.conserve_timer);
        if (placed == Result::failure || placed == Result::success) {
            reset();
        }
        return;
    }
    }
}

void on_turn(sdk::LocalPlayer local_player_ref, float* delta) {
    const auto player = local_player_ref.address();
    Mlg* mlg = module();
    std::lock_guard lock(state_mutex);
    if (mlg == nullptr || player == 0) {
        if (state.phase != Phase::idle || state.aiming) {
            reset();
        }
        release_use();
        return;
    }
    const auto now = Clock::now();
    // while aiming, every frame: falling 3 blocks a tick, the reach window is shorter than a 50 ms step
    if (now - state.ticked_at >= kTick || state.phase == Phase::aiming) {
        state.ticked_at = now;
        logic_tick(*mlg, player);
    }
    if (state.aiming && !silent_rotation.load()) {
        sdk::actor::View view;
        if (sdk::actor::read_view(sdk::as_actor(local_player_ref), view)) {
            logic::scaffold::apply_rotation(view, delta);
        }
    }
}

// the inventory screen we opened: run the queued swap after the click delay, close it when asked
void on_screen(void* controller) {
    Mlg* mlg = module();
    if (mlg == nullptr || !container::is_inventory(controller)) {
        return;
    }
    std::lock_guard lock(state_mutex);
    state.screen_ticked = Clock::now();
    if (!state.gui_opened) {
        return;
    }
    if (state.swap && click_ready(*mlg)) {
        container::perform(controller, *state.swap);
        state.swap = std::nullopt;
        state.click_timer = Clock::now();
        state.click_wait = mlg->click_delay();
        // the turn listener stops while a screen is up, so the tick that would find the item and close never comes
        state.close_requested = true;
        return;
    }
    if (state.close_requested && !state.swap && click_ready(*mlg)) {
        container::close(controller);
        state.close_requested = false;
        state.gui_opened = false;
        // our own close: don't let the next equip mistake the fading screen for one the player opened
        state.screen_ticked = {};
    }
}

void on_auth(std::uintptr_t packet) {
    if (!silent_rotation.load() || packet == 0) {
        return;
    }
    const float rotation[2]{silent_pitch.load(), silent_yaw.load()};
    sdk::entity::write_bytes(packet + auth_input::rotation, rotation, sizeof(rotation));
}

void install() {
    local_player::listen_turn(&on_turn);
    container::listen_tick(&on_screen);
    auth_input::listen_write(&on_auth);
}

void remove() {
    std::lock_guard lock(state_mutex);
    reset();
    release_use();
}

}

const Registration registration{install, nullptr, remove};

}
