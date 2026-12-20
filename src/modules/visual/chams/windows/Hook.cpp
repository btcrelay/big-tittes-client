#include "modules/Manager.hpp"
#include "modules/visual/chams/Chams.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/hook/Backend.hpp"
#include "engine/hook/Manager.hpp"
#include "modules/visual/chams/Reload.hpp"
#include "modules/visual/chams/Style.hpp"
#include "engine/memory/Access.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Offsets.hpp"
#include "platform/Log.hpp"

#include <safetyhook.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>

namespace bigtittes::engine::hook::impl::chams {
namespace {

using client::feature::impl::visual::Chams;
using Clock = std::chrono::steady_clock;

constexpr std::uintptr_t kOverlayOnStack = layout::Chams::OverlayOnStack;
constexpr auto kActorBytes = layout::Chams::ActorBytes;
constexpr auto kColorBytes = layout::Chams::ColorBytes;
constexpr auto kSetupBytes = layout::Chams::SetupBytes;
constexpr std::array<std::uint8_t, 12> kSharedSetupBytes{0x55, 0x41, 0x57, 0x41, 0x56, 0x41,
                                                         0x55, 0x41, 0x54, 0x56, 0x57, 0x53};
constexpr auto kStoreBytes = layout::Chams::StoreBytes;

Chams* module = nullptr;
Mid actor_hook;
Mid color_hook;
Mid store_hook;
Mid setup_hook;
Mid item_setup_hook;
thread_local bool selected = false;
thread_local std::array<float, 4> tint{};

void log(const char* line) {
    platform::log::write("chams", line);
}

void capture_actor(Registers& registers) {
    selected = false;
    if (module == nullptr) {
        return;
    }
    auto& context = *static_cast<safetyhook::Context*>(registers.native());
    // r13 on 26.52, rdi on 26.60-26.63, rsi since 26.70
    const std::uintptr_t actor = layout::Chams::ActorInRsi   ? context.rsi
                                 : layout::Chams::ActorInRdi ? context.rdi
                                                             : context.r13;
    const auto draw = style::draw(actor);
    if (!draw.apply)
        return;
    tint = style::shader_color(draw.style, (context.rax & 0xFF) != 0, draw.mask_flags);
    selected = true;
    // AL's hurt overlay takes priority over BL's custom color stream. Carry the
    // hurt flash in our marker instead so both effects use the same material.
    context.rax &= ~std::uintptr_t{0xFF};
    if constexpr (layout::Chams::ActorInRdi || layout::Chams::ActorInRsi) {
        context.r13 = (context.r13 & ~std::uintptr_t{0xFF}) | 1;
        context.r12 = (context.r12 & ~std::uintptr_t{0xFF}) | 1;
    } else {
        context.rbx = (context.rbx & ~std::uintptr_t{0xFF}) | 1;
    }
}

void set_color(Registers& registers) {
    if (!selected) {
        return;
    }
    const auto& context = *static_cast<safetyhook::Context*>(registers.native());
    (void)memory::write(context.rbp + kOverlayOnStack, tint.data(), sizeof(tint));
}

void store_color(Registers& registers) {
    if (!selected) {
        return;
    }
    const auto& context = *static_cast<safetyhook::Context*>(registers.native());
    // The no-allocation path hardcodes the red channel instead of copying the source above.
    (void)memory::write(context.rdx, tint.data(), sizeof(tint));
}

void set_setup(Registers& registers) {
    if (module == nullptr)
        return;
    const auto draw = style::draw(registers.arg(2));
    if (!draw.apply)
        return;
    std::array<float, 4> original{};
    if (!memory::read(registers.arg(3), original.data(), sizeof(original)))
        return;
    // Hook only the actor wrapper call, not shared setup: held items use the
    // same Actor* but shaders which cannot decode our negative alpha marker.
    // The fourth argument is a borrowed const Color; never overwrite its shared
    // native storage. Setup copies it into per-actor constants synchronously.
    thread_local std::array<float, 4> color{};
    color = style::shader_color(draw.style, original[3] > 0.0F, draw.mask_flags);
    registers.set_arg(3, reinterpret_cast<std::uintptr_t>(color.data()));
}

void set_item_setup(Registers& registers) {
    if (module == nullptr)
        return;
    const auto draw = style::draw(registers.arg(2), true);
    if (!draw.apply)
        return;
    const auto& context = *static_cast<safetyhook::Context*>(registers.native());
    std::uintptr_t caller = 0;
    if (!memory::read(context.rsp, &caller, sizeof(caller)))
        return;
    const auto base = memory::base_address();
    if (caller < base ||
        std::find(std::begin(offsets::ActorRender::ItemShaderReturns),
                  std::end(offsets::ActorRender::ItemShaderReturns),
                  caller - base) == std::end(offsets::ActorRender::ItemShaderReturns))
        return;
    // Native item colors survive unless Items explicitly requests gloss.
    thread_local std::array<float, 4> color{};
    color = style::shader_color(draw.style, false, draw.mask_flags);
    if (!draw.gloss)
        color[3] -= 32768.0F;
    registers.set_arg(3, reinterpret_cast<std::uintptr_t>(color.data()));
}

bool matches(std::uintptr_t offset, const std::array<std::uint8_t, 12>& expected) {
    const auto* site = memory::resolve<std::uint8_t>(offset);
    std::array<std::uint8_t, 12> bytes{};
    return site != nullptr && memory::read(reinterpret_cast<std::uintptr_t>(site), bytes.data(), bytes.size()) &&
        bytes == expected;
}

void remove() {
    reload::remove();
    if (module != nullptr) {
        module->set_backend_ready(false);
    }
    actor_hook.disable();
    color_hook.disable();
    store_hook.disable();
    setup_hook.disable();
    item_setup_hook.disable();
}

void install() {
    style::install();
    module = style::module();
    if (module == nullptr) {
        return;
    }
    reload::install();
    if (!matches(offsets::ActorRender::OverlayActor, kActorBytes) ||
        !matches(offsets::ActorRender::OverlayColor, kColorBytes) ||
        !matches(offsets::ActorRender::OverlayStore, kStoreBytes) ||
        !matches(offsets::ActorRender::SetupActorShaderCall, kSetupBytes) ||
        !matches(offsets::ActorRender::SetupShaderParameters, kSharedSetupBytes)) {
        log("Chams: actor extraction fingerprint mismatch; hooks skipped");
        return;
    }
    if (!color_hook.attach<&set_color>(memory::resolve<void>(offsets::ActorRender::OverlayColor)) ||
        !store_hook.attach<&store_color>(memory::resolve<void>(offsets::ActorRender::OverlayStore)) ||
        !actor_hook.attach<&capture_actor>(memory::resolve<void>(offsets::ActorRender::OverlayActor)) ||
        !setup_hook.attach<&set_setup>(memory::resolve<void>(offsets::ActorRender::SetupActorShaderCall)) ||
        !item_setup_hook.attach<&set_item_setup>(memory::resolve<void>(offsets::ActorRender::SetupShaderParameters))) {
        remove();
        log("Chams: failed to install extraction hooks");
        return;
    }
    module->set_backend_ready(reload::ready());
    log("Chams: Windows extraction hooks installed");
}

void tick() {
    if (module != nullptr) {
        module->set_backend_ready(reload::ready());
    }
}

}

const Registration registration{install, tick, remove};

}
