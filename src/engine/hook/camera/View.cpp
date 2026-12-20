#include "engine/hook/Manager.hpp"
#include "engine/hook/Backend.hpp"

#include "engine/memory/Image.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/Offsets.hpp"
#include "rendering/world/View.hpp"

namespace bigtittes::engine::hook::impl::camera {
namespace {

Mid hook;
Mid other_hook;

// taken right after renderLevel returns: the eye point is refreshed inside it, so reading at the call itself still
// saw the previous frame's camera and the boxes trailed behind while walking
void on_render_level(Registers&) {
    rendering::world::capture();
}

void install() {
    constexpr std::uintptr_t kCallLength = layout::Code::CallLength;
    if constexpr (offsets::LevelRenderer::RenderLevelCall != 0) {
        hook.attach<on_render_level>(memory::resolve<void>(offsets::LevelRenderer::RenderLevelCall + kCallLength +
                                                           layout::Code::RenderLevelHookSkip));
    }
    if constexpr (offsets::LevelRenderer::RenderLevelOtherCall != 0) {
        other_hook.attach<on_render_level>(
            memory::resolve<void>(offsets::LevelRenderer::RenderLevelOtherCall + kCallLength));
    }
}

void remove() {
    hook.detach();
    other_hook.detach();
}

}

const Registration registration{install, nullptr, remove};

}
