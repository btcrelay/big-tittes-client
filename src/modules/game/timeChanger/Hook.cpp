#include "engine/hook/Manager.hpp"
#include "engine/hook/Backend.hpp"

#include "modules/Manager.hpp"
#include "modules/game/timeChanger/TimeChanger.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/world/TimeOfDay.hpp"

namespace bigtittes::engine::hook::impl::game {
namespace {

using client::feature::impl::game::TimeChanger;

Detour hook;

// sky, sun and light all ask the dimension for the time of day; the chosen tick goes through the game's own curve
float on_time_of_day(void* dimension, int time, float alpha) {
    const auto* changer = client::feature::Manager::instance().find<TimeChanger>();
    const bool changed = changer != nullptr && changer->is_enabled();
    const float result = changed ? hook.call<float>(dimension, changer->ticks(), 0.0F)
                                 : hook.call<float>(dimension, time, alpha);
    // chams metal aims its sun highlight with this
    sdk::world::set_time_of_day(result);
    return result;
}

void install() {
    if (!hook) {
        hook.attach(memory::resolve<void>(offsets::Dimension::GetTimeOfDay), reinterpret_cast<void*>(&on_time_of_day));
    }
}

void remove() {
    hook.detach();
}

}

const Registration time_changer{install, nullptr, remove};

}
