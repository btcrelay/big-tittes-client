#include "engine/hook/Manager.hpp"
#include "engine/hook/Backend.hpp"

#include "modules/Manager.hpp"
#include "modules/movement/omniSprint/OmniSprint.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/entity/Lookup.hpp"

#include <cmath>
#include <cstdint>

namespace bigtittes::engine::hook::impl::omni_sprint {
namespace {

using client::feature::impl::movement::OmniSprint;
using Arg = std::uintptr_t;

Detour hook;

bool enabled() {
    auto* omni = client::feature::Manager::instance().find<OmniSprint>();
    return omni != nullptr && omni->is_enabled();
}

// IntentSprintTriggerSystem's per-player callback; its 12th argument is the move vector {x, forward} it judges the sprint
// by. for the length of the call the vector points straight ahead with its own length, so any direction starts and keeps
// a sprint the way forward does, and the real vector is back before movement reads it
Arg on_intent(Arg a1, Arg a2, Arg a3, Arg a4, Arg a5, Arg a6, Arg a7, Arg a8, Arg a9, Arg a10, Arg a11, Arg move, Arg a13,
              Arg a14) {
    float vector[2]{};
    const bool turn = enabled() && move != 0 && sdk::entity::read_floats(move, vector, 2);
    const float length = turn ? std::sqrt(vector[0] * vector[0] + vector[1] * vector[1]) : 0.0F;
    if (turn && length > 0.0F) {
        const float ahead[2]{0.0F, std::fmin(length, 1.0F)};
        sdk::entity::write_bytes(move, ahead, sizeof(ahead));
    }
    const Arg result = hook.call<Arg>(a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, move, a13, a14);
    if (turn && length > 0.0F) {
        sdk::entity::write_bytes(move, vector, sizeof(vector));
    }
    return result;
}

void install() {
    if (!hook) {
        hook.attach(memory::resolve<void>(offsets::SprintTrigger::Intent), reinterpret_cast<void*>(&on_intent));
    }
}

void remove() {
    hook.detach();
}

}

const Registration registration{install, nullptr, remove};

}
