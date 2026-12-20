#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/combat/crystalAura/Modes.hpp"
#include "engine/hook/gameMode/Attack.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/hook/packetReceive/PacketReceive.hpp"
#include "engine/hook/silentRotation/SilentRotation.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/actor/NameTag.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "rendering/Overlay.hpp"

#include <array>

namespace bigtittes::engine::hook::impl::crystal_aura {
namespace {

constexpr std::uint32_t kStateVector = sdk::entity::type_hash("StateVectorComponent");
constexpr std::size_t kStateVectorSize = 36;
constexpr std::uint32_t kOnGround = sdk::entity::type_hash("OnGroundFlagComponent");
constexpr std::uint32_t kHurtTime = sdk::entity::type_hash("MobHurtTimeComponent");
constexpr std::uintptr_t kContextIdentifier = 0x18;
constexpr auto kTick = std::chrono::milliseconds(50);

struct State {
    Auto automatic;
    Manual manual;
    bool was_manual = false;
    bool active = false;
    std::uintptr_t player = 0;
    Clock::time_point ticked_at{};
};

State state;

CrystalAura* module() {
    auto* aura = client::feature::Manager::instance().find<CrystalAura>();
    return aura != nullptr && aura->is_enabled() ? aura : nullptr;
}

std::uint32_t identifier_of(std::uintptr_t actor) {
    std::uint32_t identifier = 0;
    (void)sdk::entity::read_bytes(actor + kContextIdentifier, &identifier, sizeof(identifier));
    return identifier;
}

// the StateVector holds the eye for players; last tick's position moves with it, so the feet shift by the same
Vec previous_feet(sdk::Actor player, std::uint32_t identifier, const Vec& feet) {
    float vector[6]{};
    if (!sdk::entity::read_floats(sdk::entity::find_component(player, identifier, kStateVector, kStateVectorSize), vector, 6)) {
        return feet;
    }
    return {feet.x + vector[3] - vector[0], feet.y + vector[4] - vector[1], feet.z + vector[5] - vector[2]};
}

std::vector<Entity> snapshot(sdk::Actor player) {
    std::vector<Entity> out;
    std::array<targeting::Target, targeting::max_targets> living{};
    const std::size_t count = targeting::living(player.address(), living);
    for (std::size_t index = 0; index < count; ++index) {
        const targeting::Target& target = living[index];
        Entity entity;
        entity.identifier = target.identifier;
        entity.player = target.player;
        entity.box = {{target.low[0], target.low[1], target.low[2]}, {target.high[0], target.high[1], target.high[2]}};
        entity.feet = {(target.low[0] + target.high[0]) * 0.5, target.low[1], (target.low[2] + target.high[2]) * 0.5};
        entity.previous = previous_feet(player, target.identifier, entity.feet);
        entity.on_ground = sdk::entity::has_component(player, target.identifier, kOnGround);
        out.push_back(entity);
    }
    for (const targeting::Entity& crystal : targeting::entities_of_type(player.address(), "ender_crystal")) {
        Entity entity;
        entity.identifier = crystal.identifier;
        entity.crystal = true;
        float low[3]{};
        float high[3]{};
        if (!targeting::vanilla_box(player.address(), crystal.identifier, low, high)) {
            continue;
        }
        entity.box = {{low[0], low[1], low[2]}, {high[0], high[1], high[2]}};
        entity.feet = {crystal.position[0], crystal.position[1], crystal.position[2]};
        entity.previous = {crystal.previous[0], crystal.previous[1], crystal.previous[2]};
        out.push_back(entity);
    }
    return out;
}

void stop() {
    if (!state.active) {
        return;
    }
    state.automatic.release(state.player);
    state.manual.clear(state.player);
    silent_rotation::release(&state);
    state.active = false;
}

void on_turn(sdk::LocalPlayer local_player_ref, float* delta) {
    const auto player_actor = sdk::as_actor(local_player_ref);
    const auto player = local_player_ref.address();
    CrystalAura* aura = module();
    if (aura == nullptr || player == 0) {
        stop();
        if (aura != nullptr) {
            aura->publish({}, {});
        }
        return;
    }
    sdk::actor::View view;
    if (!sdk::actor::read_view(player_actor, view)) {
        return;
    }
    state.active = true;
    std::optional<rotation::Turn>& turn = aura->manual() ? state.manual.turn() : state.automatic.turn();
    // another module holding the server rotation wins, the silent aim just waits for it
    if (!turn || !turn->silent) {
        silent_rotation::release(&state);
    }
    if (turn && delta != nullptr && !(turn->silent && silent_rotation::held_by_other(&state))) {
        rotation::step(*turn, view, delta, &state);
    }
    const auto now = Clock::now();
    if (now - state.ticked_at < kTick) {
        return;
    }
    state.ticked_at = now;
    if (player != state.player) {
        state.automatic.world_change(player);
        state.manual.clear(player);
        state.player = player;
    }
    if (aura->manual() != state.was_manual) {
        state.automatic.release(player);
        state.manual.clear(player);
        state.was_manual = aura->manual();
    }

    Context context;
    context.player = player;
    context.view = view;
    context.self = identifier_of(player);
    context.entities = snapshot(player_actor);
    const Vec feet{view.x, view.y, view.z};
    context.previous = previous_feet(player_actor, context.self, feet);
    World world(player, feet, {{view.low[0], view.low[1], view.low[2]}, {view.high[0], view.high[1], view.high[2]}},
                sdk::actor::kEyeHeight, {});
    context.world = &world;

    // a screen in front of the game: the reference resets on any open GuiScreen
    if (!rendering::is_game_cursor_locked() || rendering::is_menu_visible()) {
        state.automatic.release(player);
        state.manual.clear(player);
        aura->publish({}, aura->manual() ? "Manual" : "");
        return;
    }
    if (aura->manual()) {
        state.manual.tick(*aura, context);
        state.manual.post_tick(*aura, context);
        aura->publish(state.manual.shown(*aura, context), "Manual");
    } else {
        state.automatic.tick(*aura, context);
        state.automatic.post_tick(*aura, context);
        aura->publish(state.automatic.shown(context), state.automatic.suffix());
    }
}

// the attack the game sends, ours or the player's: what the reference read off the UseEntity packet
void on_attack(std::uintptr_t, std::uintptr_t target) {
    CrystalAura* aura = module();
    const std::uintptr_t player = sdk::actor::local_player().address();
    if (aura == nullptr || target == 0 || player == 0) {
        return;
    }
    Attacked attack;
    attack.identifier = identifier_of(target);
    attack.crystal = targeting::entity_type(player, attack.identifier) == "ender_crystal";
    attack.living = !attack.crystal;
    std::int32_t hurt = 0;
    (void)sdk::entity::read_bytes(sdk::entity::find_component(sdk::Actor::from_address(target), kHurtTime, sizeof(hurt)), &hurt, sizeof(hurt));
    attack.hurt_time = hurt;
    attack.unique_id = attack.crystal ? unique_id(player, attack.identifier) : 0;
    if (aura->manual()) {
        state.manual.attacked(*aura, player, attack);
    } else {
        state.automatic.attacked(*aura, player, attack);
    }
}

// the server answers a blatant use by putting the used slot in the hand, the hand stays on what the player holds
bool on_receive(int id, std::uintptr_t packet) {
    const CrystalAura* aura = module();
    if (aura == nullptr || !aura->blatant() || !used_from_recently()) {
        return false;
    }
    return id == packet_receive::player_hotbar ||
        (id == packet_receive::mob_equipment && packet_receive::targets_local(packet));
}

void install() {
    local_player::listen_turn(&on_turn);
    packet_receive::listen_receive(&on_receive);
    game_mode::listen_attack(&on_attack);
}

}

const Registration registration{install, nullptr, stop};

}
