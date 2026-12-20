#include "engine/hook/Backend.hpp"

#include "engine/memory/Image.hpp"
#include "platform/Log.hpp"

#include <safetyhook.hpp>

#include <string>

namespace bigtittes::engine::hook {
namespace {

std::uintptr_t& slot(void* native, int index) {
    auto& context = *static_cast<safetyhook::Context*>(native);
    switch (index) {
    case 0:
        return context.rcx;
    case 1:
        return context.rdx;
    case 2:
        return context.r8;
    default:
        return context.r9;
    }
}

}

std::uintptr_t Registers::arg(int index) const {
    return slot(native_, index);
}

void Registers::set_arg(int index, std::uintptr_t value) {
    slot(native_, index) = value;
}

struct Mid::State {
    safetyhook::MidHook hook;
    bool detached = false;
};

Mid::Mid() = default;
Mid::~Mid() = default;
Mid::Mid(Mid&&) noexcept = default;
Mid& Mid::operator=(Mid&&) noexcept = default;

bool Mid::attach_raw(void* site, void (*thunk)(void*)) {
    if (site == nullptr) {
        return false;
    }
    if (state_ && state_->hook && !state_->detached) {
        return true;
    }
    // safetyhook passes Context& and the thunk takes void*, same register either way
    auto hook = safetyhook::create_mid(site, reinterpret_cast<safetyhook::MidHookFn>(thunk));
    if (!hook) {
        return false;
    }
    state_ = std::make_unique<State>(State{std::move(hook)});
    return true;
}

void Mid::enable() {
    if (state_ && state_->hook) {
        (void)state_->hook.enable();
    }
}

void Mid::disable() {
    if (state_ && state_->hook) {
        (void)state_->hook.disable();
    }
}

// same as Detour::detach: a game thread can still be inside the mid trampoline (the integrated server ticks on its own
// thread), so the hook is only switched off here and its memory goes away with the module
void Mid::detach() {
    if (state_ && state_->hook && !state_->detached) {
        state_->detached = true;
        (void)state_->hook.disable();
    }
}

Mid::operator bool() const {
    return state_ && state_->hook && !state_->detached;
}

struct Detour::State {
    safetyhook::InlineHook hook;
    bool detached = false;
};

Detour::Detour() = default;
Detour::~Detour() = default;
Detour::Detour(Detour&&) noexcept = default;
Detour& Detour::operator=(Detour&&) noexcept = default;

bool Detour::attach(void* site, void* replacement) {
    if (site == nullptr) {
        return false;
    }
    if (state_ && state_->hook && !state_->detached) {
        return true;
    }
    auto hook = safetyhook::InlineHook::create(site, replacement);
    if (!hook) {
        const auto offset = reinterpret_cast<std::uintptr_t>(site) - memory::base_address();
        platform::log::write("hooks",
                             "inline hook failed at RVA " + std::to_string(offset) + " (SafetyHook error " +
                                 std::to_string(hook.error().type) + ")");
        return false;
    }
    state_ = std::make_unique<State>(State{std::move(*hook)});
    return true;
}

void Detour::enable() {
    if (state_ && state_->hook) {
        (void)state_->hook.enable();
    }
}

void Detour::disable() {
    if (state_ && state_->hook) {
        (void)state_->hook.disable();
    }
}

// worker threads (chunk tessellation) can still be inside a replacement when we unhook, so the game bytes come
// back but the trampoline stays alive for their call to the original
void Detour::detach() {
    if (state_ && state_->hook && !state_->detached) {
        state_->detached = true;
        (void)state_->hook.disable();
    }
}

Detour::operator bool() const {
    return state_ && state_->hook && !state_->detached;
}

void* Detour::original() const {
    return state_ ? state_->hook.original<void*>() : nullptr;
}

}
