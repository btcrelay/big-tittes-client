#include "modules/visual/instantInventory/State.hpp"

#include "engine/sdk/Offsets.hpp"

#if defined(BIGTITTES_NATIVE_INSTANT_INVENTORY)

#include "engine/hook/Backend.hpp"
#include "engine/hook/Manager.hpp"
#include "engine/hook/container/Screen.hpp"
#include "engine/hook/incoming/Hold.hpp"
#include "engine/hook/packetReceive/PacketReceive.hpp"
#include "engine/memory/Access.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/actor/Status.hpp"
#include "modules/Manager.hpp"
#include "modules/visual/instantInventory/InstantInventory.hpp"
#include "platform/Log.hpp"
#include "rendering/Overlay.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <safetyhook.hpp>

#include <chrono>
#include <cstdint>
#include <mutex>
#include <utility>

namespace bigtittes::engine::hook::impl::instant_inventory_hook {
namespace {

using client::feature::impl::visual::InstantInventory;
using Clock = std::chrono::steady_clock;

// ContainerOpen carries an ID and a type, including in the client's deferred task.
constexpr std::uintptr_t kPacketContainer = 0x30;
constexpr std::uintptr_t kDeferredContainer = 0x38;
constexpr std::uintptr_t kDeferredPlayer = 0x58;
constexpr std::uintptr_t kDeferredCanOpen = 0x78;
constexpr std::uint8_t kPersonalInventory = 0xFF;
constexpr int kContainerClose = 0x2F;
constexpr auto kResponseTimeout = std::chrono::seconds(2);
constexpr auto kCloseSettleTime = std::chrono::milliseconds(125);
constexpr auto kMissingExitGrace = std::chrono::milliseconds(500);

struct Container {
    std::uint8_t id;
    std::uint8_t type;
};

struct Pending {
    std::uintptr_t player = 0;
    std::uintptr_t scene = 0;
    std::uint64_t generation = 0;
    Clock::time_point deadline{};
    int reply_id = -1;
    bool confirmed = false;
    bool close_requested = false;
    bool dismissed = false;
};

struct Request {
    std::uintptr_t player;
    std::uint64_t generation;
    bool sent = false;
    bool opened_by_game = false;
};

struct Reply {
    std::uintptr_t player;
    std::uint64_t generation;
    bool reused_scene = false;
};

std::mutex pending_mutex;
Pending pending;
std::uint64_t request_generation = 0;
thread_local Request* current_request = nullptr;
thread_local bool opening_early = false;
thread_local Reply* current_reply = nullptr;

InstantInventory* module = nullptr;
Detour request_hook;
Mid request_sent_hook;
Mid enter_hook;
Mid exit_hook;
Mid scene_check_hook;
Detour create_hook;
Detour open_hook;
Detour reply_hook;

void reset() {
    std::lock_guard lock(pending_mutex);
    pending = {};
}

bool waiting_for_scene(std::uintptr_t player) {
    std::lock_guard lock(pending_mutex);
    return pending.scene != 0 && pending.player == player && !pending.confirmed;
}

bool read_personal_container(std::uintptr_t address, Container& container) {
    return memory::read(address, &container, sizeof(container)) && container.type == kPersonalInventory;
}

std::uintptr_t* create_inventory(void* factory, std::uintptr_t* scene, int initial_tab) {
    auto* result = create_hook.call<std::uintptr_t*>(factory, scene, initial_tab);
    if (opening_early && current_request != nullptr && scene != nullptr) {
        std::lock_guard lock(pending_mutex);
        if (pending.generation == current_request->generation) {
            pending.scene = *scene;
        }
    }
    return result;
}

void open_inventory(std::uintptr_t player) {
    if (current_reply != nullptr && current_reply->player == player) {
        std::lock_guard lock(pending_mutex);
        if (pending.generation == current_reply->generation && pending.scene != 0) {
            current_reply->reused_scene = true;
            return;
        }
    }
    if (current_request != nullptr && current_request->player == player) {
        current_request->opened_by_game = true;
    }
    open_hook.call<void>(player);
}

void on_request_sent(Registers& registers) {
    if (current_request != nullptr && current_request->player ==
        static_cast<const safetyhook::Context*>(registers.native())->rdi) {
        current_request->sent = true;
    }
}

void request_inventory(std::uintptr_t client, bool inventory_key) {
    const auto caller = reinterpret_cast<std::uintptr_t>(__builtin_return_address(0));
    const auto player = sdk::actor::local_player().address();
    if (!module->active() || player == 0 || !memory::in_image(caller) || sdk::actor::local_client().address() != client) {
        request_hook.call<void>(client, inventory_key);
        return;
    }
    if (current_request != nullptr) {
        return;
    }
    const bool gameplay = !rendering::is_menu_visible() && rendering::is_game_cursor_locked() &&
        sdk::actor::in_world();
    Request request{player, 0};
    {
        std::lock_guard lock(pending_mutex);
        const auto now = Clock::now();
        if (pending.player == player) {
            const bool waiting_for_exit = pending.scene != 0 &&
                (!gameplay || now < pending.deadline + kMissingExitGrace);
            if (now < pending.deadline || waiting_for_exit) {
                return;
            }
        }
        if (gameplay) {
            request.generation = ++request_generation;
            pending = {player, 0, request.generation, now + kResponseTimeout};
        }
    }
    if (!gameplay) {
        request_hook.call<void>(client, inventory_key);
        return;
    }

    current_request = &request;
    request_hook.call<void>(client, inventory_key);
    if (request.sent && !request.opened_by_game && sdk::actor::local_player().address() == player) {
        // The native send and its cooldown update must finish before the UI can start closing.
        opening_early = true;
        open_hook.call<void>(player);
        opening_early = false;
    }
    current_request = nullptr;

    std::lock_guard lock(pending_mutex);
    if (pending.generation == request.generation && pending.scene == 0 && !pending.dismissed) {
        pending = {};
    }
}

void on_reply_scene_check(Registers& registers) {
    auto& context = *static_cast<safetyhook::Context*>(registers.native());
    const auto player = context.r15;
    Container container{};
    if (player == 0 || player != sdk::actor::local_player().address() ||
        !read_personal_container(context.rsi + kPacketContainer, container)) {
        return;
    }
    std::lock_guard lock(pending_mutex);
    if (pending.player != player || pending.confirmed || (pending.scene == 0 && !pending.dismissed) ||
        (pending.reply_id >= 0 && pending.reply_id != container.id)) {
        return;
    }
    if (pending.dismissed || pending.close_requested) {
        // Let the game's own refusal path close a response to an inventory the user already left.
        context.rax &= ~std::uintptr_t{0xFF};
    } else {
        // The normal no-menu check sees the inventory we just put on screen.
        context.rax = (context.rax & ~std::uintptr_t{0xFF}) | 1;
    }
    pending.reply_id = container.id;
}

std::uint8_t apply_reply(std::uintptr_t task, void* region) {
    std::uintptr_t player = 0;
    Container container{};
    if (!read_personal_container(task + kDeferredContainer, container) ||
        !memory::read(task + kDeferredPlayer, &player, sizeof(player)) ||
        player != sdk::actor::local_player().address()) {
        return reply_hook.call<std::uint8_t>(task, region);
    }

    Reply reply{player, 0};
    bool was_closed = false;
    {
        std::lock_guard lock(pending_mutex);
        if (pending.player == player && pending.reply_id == container.id && !pending.confirmed) {
            reply.generation = pending.generation;
            was_closed = pending.dismissed || pending.close_requested;
        }
    }
    if (reply.generation == 0) {
        return reply_hook.call<std::uint8_t>(task, region);
    }
    if (was_closed) {
        // The UI can close between the packet's first handler and its deferred application.
        constexpr std::uint8_t can_open = 0;
        memory::write(task + kDeferredCanOpen, &can_open, sizeof(can_open));
    }
    auto* previous = std::exchange(current_reply, &reply);
    const auto result = reply_hook.call<std::uint8_t>(task, region);
    current_reply = previous;
    {
        std::lock_guard lock(pending_mutex);
        if (pending.generation == reply.generation) {
            if (pending.scene == 0 || reply.reused_scene) {
                pending.confirmed = true;
                pending.deadline = Clock::now() + kCloseSettleTime;
            } else {
                pending.deadline = Clock::now();
            }
        }
    }
    return result;
}

void enter_scene(Registers& registers) {
    if (module->active()) {
        registers.set_arg(2, 0);
    }
}

void exit_scene(Registers& registers) {
    std::lock_guard lock(pending_mutex);
    const bool own_scene = pending.scene != 0 && pending.scene == registers.arg(0);
    if (module->active() || own_scene) {
        registers.set_arg(2, 0);
    }
    if (own_scene) {
        pending.scene = 0;
        pending.dismissed = true;
        if (pending.confirmed || pending.close_requested) {
            pending.confirmed = true;
            pending.deadline = Clock::now() + kCloseSettleTime;
        }
    }
}

bool on_packet(int id, std::uintptr_t packet) {
    Container container{};
    if (id == kContainerClose && read_personal_container(packet + kPacketContainer, container)) {
        std::lock_guard lock(pending_mutex);
        if (pending.scene != 0 && !pending.confirmed &&
            (pending.reply_id < 0 || pending.reply_id == container.id)) {
            pending.deadline = Clock::now();
        }
    } else if (id == packet_receive::change_dimension || id == packet_receive::death_info) {
        reset();
    }
    return false;
}

bool allow_container_actions(void* controller) {
    const auto player = sdk::actor::local_player().address();
    if (!waiting_for_scene(player) || !container::is_inventory(controller)) {
        return true;
    }
    const bool can_close = !rendering::is_game_cursor_locked() && !rendering::is_menu_visible();
    bool close_now = false;
    {
        std::lock_guard lock(pending_mutex);
        if (pending.scene == 0 || pending.player != player || pending.confirmed) {
            return true;
        }
        if (!pending.close_requested && Clock::now() >= pending.deadline && can_close) {
            DWORD foreground_process = 0;
            GetWindowThreadProcessId(GetForegroundWindow(), &foreground_process);
            close_now = foreground_process == GetCurrentProcessId();
            pending.close_requested = close_now;
        }
    }
    if (close_now) {
        container::close(controller);
    }
    return false;
}

void remove() {
    container::set_tick_filter(nullptr);
    request_hook.detach();
    request_sent_hook.detach();
    scene_check_hook.detach();
    reply_hook.detach();
    create_hook.detach();
    open_hook.detach();
    enter_hook.detach();
    exit_hook.detach();
    reset();
}

void install() {
    module = client::feature::Manager::instance().find<InstantInventory>();
    if (module == nullptr || !module->available() || module->broken()) {
        return;
    }
    if (!create_hook.attach(memory::resolve(offsets::InventoryScreen::CreatePersonal),
                            reinterpret_cast<void*>(&create_inventory)) ||
        !open_hook.attach(memory::resolve(offsets::InventoryScreen::OpenPersonal),
                          reinterpret_cast<void*>(&open_inventory)) ||
        !reply_hook.attach(memory::resolve(offsets::InventoryScreen::ApplyReply),
                           reinterpret_cast<void*>(&apply_reply)) ||
        !scene_check_hook.attach<on_reply_scene_check>(memory::resolve(offsets::InventoryScreen::ReplySceneCheck)) ||
        !enter_hook.attach<enter_scene>(memory::resolve(offsets::UIScene::Enter)) ||
        !exit_hook.attach<exit_scene>(memory::resolve(offsets::UIScene::Exit)) ||
        !request_sent_hook.attach<on_request_sent>(memory::resolve(offsets::ClientInstance::InventoryRequestSent)) ||
        !request_hook.attach(memory::resolve(offsets::ClientInstance::OpenInventory),
                             reinterpret_cast<void*>(&request_inventory))) {
        remove();
        module->mark_broken();
        platform::log::write("instant_inventory", "could not install native inventory hooks");
        return;
    }
    incoming::add_policy(on_packet);
    container::set_tick_filter(allow_container_actions);
}

const Registration registration{install, nullptr, remove};

}
}

#endif

namespace bigtittes::instant_inventory {

bool waiting_for_server() {
#if defined(BIGTITTES_NATIVE_INSTANT_INVENTORY)
    return engine::hook::impl::instant_inventory_hook::waiting_for_scene(engine::sdk::actor::local_player().address());
#else
    return false;
#endif
}

}
