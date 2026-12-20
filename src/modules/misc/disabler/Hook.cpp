#include "engine/hook/Manager.hpp"
#include "engine/hook/Backend.hpp"

#include "modules/Manager.hpp"
#include "modules/misc/disabler/Disabler.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/world/Session.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "rendering/Overlay.hpp"
#include "rendering/ui/Notification.hpp"

#include <cstdint>
#include <mutex>
#include <unordered_map>

namespace bigtittes::engine::hook::impl::disabler {
namespace {

using client::feature::impl::misc::Disabler;
Mid correction_hook;
Detour prediction_hook;
Detour fall_damage_hook;

bool skip_server_checks() {
    const auto* disabler = client::feature::Manager::instance().find<Disabler>();
    return disabler != nullptr && disabler->is_enabled();
}

// these systems only exist in the integrated server, so skipping their tick turns off its checks and nothing else
// (movement correction is not skipped: it is also what moves the server to the client position).
// a tick is (system, context, ...) and returns nothing; the extra slots just forward whatever is in the registers
template <Detour& Hook>
void server_check(void* system, void* context, void* extra, void* more) {
    if (!skip_server_checks()) {
        Hook.call<void>(system, context, extra, more);
    }
}

constexpr float kAcceptAnything = 3.0e38F;
// the threshold is the component's own value, so it's put back once the mode is off
std::unordered_map<std::uintptr_t, float> accept_thresholds;
std::mutex accept_mutex;

void on_correction(Registers& registers) {
    sdk::world::note_local_server_tick();
    const std::uintptr_t threshold = registers.arg(3) + layout::ServerChecks::AcceptThreshold;
    if (registers.arg(3) == 0) {
        return;
    }
    std::lock_guard lock(accept_mutex);
    const auto saved = accept_thresholds.find(threshold);
    if (skip_server_checks()) {
        float current = 0.0F;
        if (saved == accept_thresholds.end() && sdk::entity::read_bytes(threshold, &current, sizeof(current))) {
            accept_thresholds.emplace(threshold, current);
        }
        sdk::entity::write_bytes(threshold, &kAcceptAnything, sizeof(kAcceptAnything));
        // the body clears this byte itself after the accept, so it needs setting again every tick
        const std::uint8_t accept = 1;
        sdk::entity::write_bytes(registers.arg(3) + layout::ServerChecks::AcceptEnabled, &accept, sizeof(accept));
    } else if (saved != accept_thresholds.end()) {
        sdk::entity::write_bytes(threshold, &saved->second, sizeof(saved->second));
        accept_thresholds.erase(saved);
    }
}

sdk::world::RemoteSessionCheck remote_session;

void on_turn(sdk::LocalPlayer player, float*) {
    auto* disabler = client::feature::Manager::instance().find<Disabler>();
    const bool playing = disabler != nullptr && disabler->is_enabled() &&
        !rendering::is_menu_visible() && rendering::is_game_cursor_locked();
    if (remote_session.confirmed(playing ? player : sdk::LocalPlayer{})) {
        disabler->set_enabled(false);
        rendering::ui::notification::push(rendering::ui::notification::Kind::warning, "Disabler",
                                          "Singleplayer mode only works in a singleplayer world", 3.0F);
    }
}

void install() {
    local_player::listen_turn(&on_turn);
    if (!correction_hook) {
        correction_hook.attach<on_correction>(memory::resolve<void>(offsets::ServerChecks::MovementCorrectionBody));
    }
    if (!prediction_hook) {
        prediction_hook.attach(memory::resolve<void>(offsets::ServerChecks::ClientPredictionTick),
                               reinterpret_cast<void*>(&server_check<prediction_hook>));
    }
    if (!fall_damage_hook) {
        if (auto* site = memory::resolve<void>(offsets::ServerChecks::FallDamageTick)) {
            fall_damage_hook.attach(site, reinterpret_cast<void*>(&server_check<fall_damage_hook>));
        }
    }
}

void remove() {
    correction_hook.detach();
    prediction_hook.detach();
    fall_damage_hook.detach();
}

}

const Registration registration{install, nullptr, remove};

}
