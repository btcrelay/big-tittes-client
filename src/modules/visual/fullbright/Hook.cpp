#include "engine/hook/Manager.hpp"
#include "engine/hook/Backend.hpp"

#include "modules/Manager.hpp"
#include "modules/misc/xRay/XRay.hpp"
#include "modules/visual/fullbright/Fullbright.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/Options.hpp"

#include <cstdint>

namespace bigtittes::engine::hook::impl::fullbright {
namespace {

Detour hook;

float get_gamma(void* options) {
    const float original = hook.call<float>(options);
    sdk::options::note(reinterpret_cast<std::uintptr_t>(options));
    auto* xray = client::feature::Manager::instance().find<client::feature::impl::misc::XRay>();
    if (xray != nullptr && xray->is_enabled()) {
        return 10.0F;
    }
    auto* fullbright = client::feature::Manager::instance().find<client::feature::impl::visual::Fullbright>();
    return fullbright == nullptr ? original : fullbright->gamma(original);
}

void install() {
    if (hook) {
        return;
    }
    if (auto* site = memory::resolve<void>(offsets::Options::GetGamma)) {
        hook.attach(site, reinterpret_cast<void*>(&get_gamma));
    }
}

void remove() {
    hook.detach();
}

}

const Registration registration{install, nullptr, remove};

}
