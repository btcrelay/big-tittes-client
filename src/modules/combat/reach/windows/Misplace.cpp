#include "engine/sdk/Layout.hpp"
#include "engine/hook/Manager.hpp"
#include "engine/hook/Backend.hpp"
#include "modules/combat/reach/Shift.hpp"
#include "engine/hook/nameTag/Render.hpp"

#include "engine/memory/Image.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/actor/Players.hpp"

#include <cstdint>

namespace bigtittes::engine::hook::impl::misplace {
namespace {

constexpr std::uintptr_t kActorRenderReturn =
    offsets::ActorRender::SetRenderPositionCall + layout::Misplace::ReturnAfterCall;
constexpr std::ptrdiff_t kCallerViewerOffset = layout::Misplace::CallerViewer;
constexpr std::uintptr_t kContextOffset = 0x08;

Detour hook;
std::uintptr_t render_return = 0;

void shift_from_setter(std::uintptr_t context, float* position, std::uintptr_t caller) {
    if (context == 0 || position == nullptr || caller != render_return) {
        return;
    }
    // the camera position sits in the caller's frame, 0x408 below the render position it passes in
    const float* viewer =
        reinterpret_cast<const float*>(reinterpret_cast<const std::uint8_t*>(position) - kCallerViewerOffset);
    shift_toward_viewer(context - kContextOffset, position, viewer);
}

void set_render_position(std::uintptr_t context, float* position) {
    shift_from_setter(context, position, reinterpret_cast<std::uintptr_t>(__builtin_return_address(0)));
    hook.call<void>(context, position);
}

void install() {
    if (hook) {
        return;
    }
    auto* setter = memory::resolve<void>(offsets::RenderPosition::Set);
    auto* base = reinterpret_cast<std::uint8_t*>(memory::base_address());
    if (setter == nullptr || base == nullptr) {
        return;
    }
    render_return = reinterpret_cast<std::uintptr_t>(base) + kActorRenderReturn;
    hook.attach(setter, reinterpret_cast<void*>(&set_render_position));
    name_tag::listen_tag(&shift_name_tag);
}

void tick() {
    sdk::actor::begin_seen_frame();
}

void remove() {
    hook.detach();
}
}

const Registration registration{install, tick, remove};

}
