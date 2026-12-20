#include "client/Client.hpp"

#include "modules/Manager.hpp"
#include "client/profiles/Profiles.hpp"
#include "engine/hook/Manager.hpp"
#include "engine/memory/Image.hpp"
#include "rendering/Overlay.hpp"

#include <atomic>
#include <mutex>

namespace bigtittes::client {
namespace {

std::once_flag init_once;
std::once_flag hooks_once;
std::atomic_bool initialized = false;
std::atomic_bool hooks_initialized = false;

}

void init(bool install_game_hooks) {
    std::call_once(init_once, [] {
        feature::Manager::instance().init();
        profiles::init();
        rendering::init();
        initialized.store(true, std::memory_order_release);
    });
    if (install_game_hooks) {
        init_hooks();
    }
}

void init_hooks() {
    if (!initialized.load(std::memory_order_acquire) || engine::memory::base_address() == 0) {
        return;
    }
    std::call_once(hooks_once, [] {
        engine::hook::install();
        hooks_initialized.store(true, std::memory_order_release);
    });
}

void shutdown() {
    if (!initialized.exchange(false)) {
        return;
    }
    rendering::shutdown();
    if (hooks_initialized.exchange(false)) {
        engine::hook::uninstall();
        engine::hook::drain();
    }
    feature::Manager::instance().unload();
}

bool is_initialized() {
    return initialized.load(std::memory_order_acquire);
}

bool are_hooks_initialized() {
    return hooks_initialized.load(std::memory_order_acquire);
}

}
