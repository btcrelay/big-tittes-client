#include "engine/sdk/Offsets.hpp"

#if defined(BIGTITTES_GAMEINPUT_WHEEL_HOOK)

#include "engine/hook/Backend.hpp"
#include "engine/hook/Manager.hpp"
#include "engine/memory/Image.hpp"
#include "platform/Input.hpp"
#include "rendering/Overlay.hpp"

#include <safetyhook.hpp>

namespace bigtittes::engine::hook::impl::mouse_input {
namespace {

Mid wheel_hook;
std::uintptr_t remember_reading = 0;

void on_wheel(Registers& registers) {
    // The window handler already delivers the scroll to ImGui, or to a module holding the wheel (Zoom,
    // RobloxCamera). Keep the new GameInput baseline so the hotbar never sees that scroll later.
    if (rendering::is_menu_visible() || platform::input::wheel_captured()) {
        static_cast<safetyhook::Context*>(registers.native())->rip = remember_reading;
    }
}

void install() {
    remember_reading =
        reinterpret_cast<std::uintptr_t>(memory::resolve<void>(offsets::MouseDevice::RememberGameInputReading));
    if (remember_reading != 0 && !wheel_hook)
        wheel_hook.attach<on_wheel>(memory::resolve<void>(offsets::MouseDevice::GameInputWheel));
}

void remove() {
    wheel_hook.detach();
}

}

const Registration registration{install, nullptr, remove};

}

#endif
