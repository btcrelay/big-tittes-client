#include "engine/hook/Manager.hpp"
#include "modules/misc/godmode/Hurt.hpp"

#include "modules/Manager.hpp"
#include "modules/misc/godmode/Godmode.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/sdk/world/Session.hpp"
#include "rendering/Overlay.hpp"
#include "rendering/ui/Notification.hpp"

#include <cstdint>

namespace bigtittes::engine::hook::impl::godmode {
namespace {

using client::feature::impl::misc::Godmode;
sdk::world::RemoteSessionCheck remote_session;

// the damage it cancels is dealt by the integrated server, which only a singleplayer world has
void on_turn(sdk::LocalPlayer player, float*) {
    auto* godmode = client::feature::Manager::instance().find<Godmode>();
    const bool playing = godmode != nullptr && godmode->is_enabled() && !rendering::is_menu_visible() &&
        rendering::is_game_cursor_locked();
    if (remote_session.confirmed(playing ? player : sdk::LocalPlayer{})) {
        godmode->set_enabled(false);
        rendering::ui::notification::push(rendering::ui::notification::Kind::warning, "Godmode",
                                          "Godmode only works in a singleplayer world", 3.0F);
    }
}

void install() {
    local_player::listen_turn(&on_turn);
}

}

bool swallows_hurt() {
    const auto* godmode = client::feature::Manager::instance().find<Godmode>();
    return godmode != nullptr && godmode->is_enabled();
}

const Registration registration{install};

}
