#include "engine/hook/nameTag/Target.hpp"

#include "engine/memory/Image.hpp"
#include "engine/sdk/Offsets.hpp"

#include <cstdint>
#include <cstring>

namespace bigtittes::engine::hook::impl::name_tag {

void* render_text_target() {
    constexpr std::uint8_t kCall = 0xE8;
    auto* call = memory::resolve<std::uint8_t>(offsets::BaseActorRenderer::RenderTextCall);
    if (call == nullptr || call[0] != kCall) {
        return nullptr;
    }
    std::int32_t relative = 0;
    std::memcpy(&relative, call + 1, sizeof(relative));
    return call + 5 + relative;
}

}
