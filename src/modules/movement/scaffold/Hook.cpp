#include "engine/hook/Manager.hpp"
#include "engine/hook/Backend.hpp"

#include "modules/Manager.hpp"
#include "engine/hook/firstPerson/View.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "modules/movement/scaffold/Blatant.hpp"
#include "modules/movement/scaffold/GodBridge.hpp"
#include "modules/movement/scaffold/Services.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/actor/MoveInput.hpp"
#include "engine/sdk/actor/View.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "rendering/Overlay.hpp"
#include "rendering/ui/Canvas.hpp"
#include "platform/Input.hpp"

#include <cmath>
#include <cstdint>
#include <atomic>
#include <optional>
#include <string>

namespace bigtittes::engine::hook::impl::scaffold {
namespace {

using namespace logic::scaffold;

constexpr double kTickMs = 50.0;
constexpr std::size_t kRotationSize = 16;

struct LegitState {
    Timer edge_timer;
    Timer stand_timer;
    double sneak_delay = 0.0;
};

LegitState legit;
std::atomic<int> block_count{-1};
int count_blocks(const Scaffold& scaffold, std::uintptr_t actor) {
    const auto actor_ref = sdk::Actor::from_address(actor);
    if (scaffold.kind() == Scaffold::Kind::legit) {
        sdk::actor::HeldItem item;
        return valid_block(scaffold, actor, sdk::actor::selected_slot(actor_ref)) && sdk::actor::held_item(actor_ref, item)
            ? item.count
            : 0;
    }
    return count_hotbar_blocks(scaffold, actor);
}

void draw_block_count() {
    auto* scaffold = client::feature::Manager::instance().find<Scaffold>();
    const int count = block_count.load();
    if (scaffold == nullptr || !scaffold->is_enabled() || !scaffold->block_count() || count < 0 ||
        ImGui::GetCurrentContext() == nullptr || rendering::is_menu_visible() || !rendering::is_game_cursor_locked() ||
        !first_person::game_first_person()) {
        return;
    }
    const ImU32 color = count >= 32 ? IM_COL32(2, 190, 58, 255)
                                    : (count >= 16 ? IM_COL32(255, 249, 18, 255) : IM_COL32(255, 20, 20, 255));
    const std::string text = std::to_string(count);
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const float width = rendering::ui::canvas::text_width(rendering::ui::canvas::Font::regular, 1.0F, text);
    const float x = display.x * 0.5F - std::ceil(width * 0.5F) + rendering::ui::canvas::u(1.0F);
    const float y = display.y * 0.5F + rendering::ui::canvas::u(10.0F);
    rendering::ui::canvas::text(ImGui::GetForegroundDrawList(), rendering::ui::canvas::Font::regular, 1.0F, {x, y},
                                color, text);
}

// tower: standing still with jump held, each jump clears the block under the feet and one is placed there on the
// top face of the block below, looking straight down
constexpr float kTowerPitch = 82.0F;
constexpr float kTowerTolerance = 10.0F;
constexpr float kTowerSpeed = 8.0F;
bool towering = false;

bool tower_wanted(const Scaffold& scaffold) {
    return scaffold.tower() && physical(Key::jump) && !physical(Key::forward) && !physical(Key::back) &&
           !physical(Key::left) && !physical(Key::right);
}

void stop_tower() {
    if (towering) {
        release_rotation();
        towering = false;
    }
}

bool tower_tick(const Scaffold& scaffold, const sdk::actor::View& player) {
    if (!tower_wanted(scaffold)) {
        stop_tower();
        return false;
    }
    if (!valid_block(scaffold, player.actor.address(), sdk::actor::selected_slot(player.actor))) {
        const int slot = scaffold.auto_switch() ? find_block_slot(scaffold, player.actor.address()) : -1;
        if (slot == -1) {
            stop_tower();
            return false;
        }
        select_slot(player.actor.address(), slot);
    }
    if (!towering) {
        blatant_reset();  // drops blatant's silent head so the real look down is what's seen
    }
    towering = true;
    rotate_to(player.yaw, kTowerPitch, kTowerSpeed, 1.0F, false);
    if (player.on_ground || player.pitch < kTowerPitch - kTowerTolerance) {
        return true;
    }
    const int x = static_cast<int>(std::floor(player.x));
    const int z = static_cast<int>(std::floor(player.z));
    const int target = static_cast<int>(std::floor(player.y)) - 1;
    if (is_air(player.actor.address(), x, target, z) && !is_air(player.actor.address(), x, target - 1, z)) {
        (void)build_block(player.actor.address(), x, target - 1, z, 1);
    }
    return true;
}

std::optional<Scaffold::Kind> running;
Timer tick_timer;
float mouse_motion = 0.0F;

bool can_activate(const Scaffold& scaffold, std::uintptr_t actor) {
    if (scaffold.kind() != Scaffold::Kind::legit) {
        return true;
    }
    return !scaffold.whitelist() || sdk::actor::held_matches(sdk::Actor::from_address(actor), scaffold.whitelisted());
}

bool usable(const Scaffold& scaffold, const sdk::actor::View& player) {
    if (rendering::is_menu_visible() || !rendering::is_game_cursor_locked()) {
        return false;
    }
    if (scaffold.pitch_check() && player.pitch < scaffold.pitch()) {
        return false;
    }
    return can_activate(scaffold, player.actor.address());
}

void run_legit(const Scaffold& scaffold, const sdk::actor::View& player) {
    if (scaffold.require_sneak() && !physical(Key::sneak)) {
        restore_physical_input();
        return;
    }
    float forward = 0.0F;
    if (physical(Key::forward)) {
        forward += 1.0F;
    }
    if (physical(Key::back)) {
        forward -= 1.0F;
    }
    bool should_sneak = forward <= 0.0F && player.on_ground && clear_below(player, 0.2F);
    bool skip_timer_reset = false;
    if (!should_sneak && !legit.edge_timer.passed(legit.sneak_delay) && legit.sneak_delay > 30.0) {
        should_sneak = true;
        skip_timer_reset = true;
    }
    if (!player.on_ground) {
        restore_physical_input();
        return;
    }
    if (scaffold.prevent_double_shift() && physical(Key::sneak)) {
        restore_physical_input();
    } else if (should_sneak) {
        if (!player.sneaking) {
            legit.sneak_delay = scaffold.sneak_delay();
        }
        press(Key::sneak, true);
        legit.stand_timer.reset();
        if (!skip_timer_reset) {
            legit.edge_timer.reset();
        }
    } else if (scaffold.require_sneak()) {
        if (!legit.stand_timer.passed(1000.0) && forward < 0.0F) {
            press(Key::sneak, false);
        } else {
            restore_physical_input();
        }
    } else if (!physical(Key::sneak)) {
        press(Key::sneak, false);
    } else {
        restore_physical_input();
    }
}

void stop() {
    towering = false;
    blatant_reset();
    if (running == Scaffold::Kind::god_bridge) {
        god_bridge_disable();
    }
    release_rotation();
    cancel_task();
    restore_physical_input();
    release_click();
    rotation_claim() = false;
    running.reset();
}

void start(const Scaffold& scaffold) {
    running = scaffold.kind();
    blatant_reset();
    legit = {};
    legit.sneak_delay = scaffold.sneak_delay();
    if (scaffold.kind() == Scaffold::Kind::god_bridge) {
        god_bridge_enable();
    }
}

void on_turn(sdk::LocalPlayer local_player_ref, float* delta_in) {
    const auto actor = local_player_ref.address();
    auto* scaffold = client::feature::Manager::instance().find<Scaffold>();
    auto* delta = delta_in;
    sdk::actor::View player;
    if (scaffold == nullptr || !scaffold->is_enabled() || !sdk::actor::read_view(sdk::as_actor(local_player_ref), player)) {
        if (running) {
            stop();
        }
        return;
    }
    if (running != scaffold->kind()) {
        stop();
        start(*scaffold);
    }
    if (delta != nullptr) {
        mouse_motion += std::abs(delta[0]) + std::abs(delta[1]);
    }
    if (!usable(*scaffold, player)) {
        if (scaffold->kind() == Scaffold::Kind::god_bridge) {
            god_bridge_disable();
        }
        release_rotation();
        cancel_task();
        restore_physical_input();
        apply_input(sdk::actor::move_input_state(player.actor));
        return;
    }
    if (tick_timer.passed(kTickMs)) {
        tick_timer.reset();
        block_count = count_blocks(*scaffold, player.actor.address());
        tick_task(player);
        const bool tower = tower_tick(*scaffold, player);
        if (!tower) {
            switch (scaffold->kind()) {
            case Scaffold::Kind::legit:
                run_legit(*scaffold, player);
                break;
            case Scaffold::Kind::god_bridge:
                god_bridge_tick(*scaffold, player, mouse_motion);
                break;
            case Scaffold::Kind::blatant:
                blatant_tick(*scaffold, player);
                break;
            }
        }
        mouse_motion = 0.0F;
    }
    if (towering) {
        // the tower owns the rotation and the placing this frame
    } else if (scaffold->kind() == Scaffold::Kind::god_bridge) {
        god_bridge_frame(player);
    } else if (scaffold->kind() == Scaffold::Kind::blatant) {
        blatant_frame(player);
    } else if (scaffold->kind() == Scaffold::Kind::legit && platform::input::held(platform::input::Action::use) &&
               valid_block(*scaffold, player.actor.address(), sdk::actor::selected_slot(player.actor)) &&
               placement_ready(player, cardinal_direction(player.yaw))) {
        use_item();
    }
    apply_rotation(player, delta);
    apply_input(sdk::actor::move_input_state(player.actor));
}

Detour render_hook;

void extract(void* first, void* second, void* third, void* fourth) {
    std::uintptr_t actor = 0;
    float yaw = 0.0F;
    float pitch = 0.0F;
    const std::uintptr_t rotation = head_override(actor, yaw, pitch)
        ? sdk::entity::find_component(sdk::Actor::from_address(actor), sdk::entity::type_hash("ActorRotationComponent"), kRotationSize)
        : 0;
    float saved[4]{};
    if (rotation == 0 || !sdk::entity::read_floats(rotation, saved, 4)) {
        render_hook.call<void>(first, second, third, fourth);
        return;
    }
    const float head[4]{pitch, yaw, pitch, yaw};
    sdk::entity::write_bytes(rotation, head, sizeof(head));
    const std::uintptr_t head_rotation =
        sdk::entity::find_component(sdk::Actor::from_address(actor), sdk::entity::type_hash("ActorHeadRotationComponent"), 8);
    float saved_head[2]{};
    const bool has_head = head_rotation != 0 && sdk::entity::read_floats(head_rotation, saved_head, 2);
    if (has_head) {
        const float yaws[2]{yaw, yaw};
        sdk::entity::write_bytes(head_rotation, yaws, sizeof(yaws));
    }
    render_hook.call<void>(first, second, third, fourth);
    sdk::entity::write_bytes(rotation, saved, sizeof(saved));
    if (has_head) {
        sdk::entity::write_bytes(head_rotation, saved_head, sizeof(saved_head));
    }
}

void install() {
    local_player::listen_turn(&on_turn);
    if (render_hook) {
        render_hook.enable();
    } else {
        if (auto* site = memory::resolve<void>(offsets::ActorRender::Extract)) {
            render_hook.attach(site, reinterpret_cast<void*>(&extract));
        }
    }
}

void remove() {
    if (render_hook) {
        render_hook.disable();
    }
    block_count = -1;
    stop();
}

}

const Registration registration{install, draw_block_count, remove};

}
