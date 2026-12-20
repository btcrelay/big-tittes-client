#include "engine/hook/Manager.hpp"
#include "engine/hook/Backend.hpp"
#include "modules/misc/godmode/Hurt.hpp"

#include "engine/memory/Image.hpp"
#include "engine/sdk/Offsets.hpp"

#include <cstdint>

namespace bigtittes::engine::hook::impl::godmode {
namespace {

// what the hurt call hands back: the function's own "nothing happened" answer is {0, true}
struct HurtResult {
    std::uint64_t value = 0;
    bool flag = false;
};

Detour hook;

// msvc returns the 16-byte result through a hidden out pointer in the second register
HurtResult* on_hurt(void* player, HurtResult* out, const void* source, float damage, const void* flags) {
    if (!swallows_hurt() || out == nullptr) {
        return hook.call<HurtResult*>(player, out, source, damage, flags);
    }
    out->value = 0;
    out->flag = true;
    return out;
}

void install() {
    if (!hook) {
        hook.attach(memory::resolve<void>(offsets::FallDamage::PlayerHurt), reinterpret_cast<void*>(&on_hurt));
    }
}

void remove() {
    hook.detach();
}

}

const Registration registration{install, nullptr, remove};

}
