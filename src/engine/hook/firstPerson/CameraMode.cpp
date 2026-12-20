#include "engine/hook/firstPerson/View.hpp"

#include "engine/hook/Backend.hpp"
#include "engine/hook/Manager.hpp"

#include "engine/memory/Image.hpp"
#include "engine/sdk/Offsets.hpp"

#include <atomic>

namespace bigtittes::engine::hook::impl::first_person {
namespace {

Detour hook;
std::atomic_bool first_person{true};
std::atomic_bool hidden{false};

bool renders_first_person(void* renderer) {
    const bool result = hook.call<bool>(renderer);
    first_person = result;
    return result && !hidden.load();
}

void install() {
    if (hook) {
        hook.enable();
    } else if (auto* site = memory::resolve<void>(offsets::GameRenderer::RendersFirstPersonObjects)) {
        hook.attach(site, reinterpret_cast<void*>(&renders_first_person));
    }
}

void remove() {
    if (hook) {
        hook.disable();
    }
}

}

bool game_first_person() {
    return first_person.load();
}

void set_hidden(bool value) {
    hidden = value;
}

const Registration registration{install, nullptr, remove};

}
