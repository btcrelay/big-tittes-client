#include "engine/hook/container/Silent.hpp"

#include "engine/hook/Manager.hpp"

#include "engine/hook/screenView/Render.hpp"
#include "engine/sdk/ui/Control.hpp"
#include "rendering/Overlay.hpp"

#include <algorithm>
#include <atomic>
#include <mutex>
#include <string>
#include <vector>

namespace bigtittes::engine::hook::impl::container {
namespace {

std::mutex owners_mutex;
std::vector<const void*> owners;
std::atomic_bool hiding{false};

// the inventory has to set up every frame for its screen to tick, so it renders with its draws dropped; the hud and
// its hotbar slot views draw as usual
bool hide_view(std::uintptr_t view) {
    if (!hiding.load()) {
        return false;
    }
    const std::string name = sdk::ui::screen_name(view);
    return name != "hud_screen" && name != "gui_hotbar_grid_item";
}

void install() {
    screen_view::hide_render(&hide_view);
}

void remove() {
    std::lock_guard lock(owners_mutex);
    owners.clear();
    if (hiding.exchange(false)) {
        rendering::set_game_input_held(false);
    }
}

}

void hide_inventory(const void* owner, bool hide) {
    std::lock_guard lock(owners_mutex);
    const auto found = std::find(owners.begin(), owners.end(), owner);
    if (hide && found == owners.end()) {
        owners.push_back(owner);
    } else if (!hide && found != owners.end()) {
        owners.erase(found);
    }
    const bool now = !owners.empty();
    if (hiding.exchange(now) != now) {
        rendering::set_game_input_held(now);
    }
}

const Registration registration{install, nullptr, remove};

}
