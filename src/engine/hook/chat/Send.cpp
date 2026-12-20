#include "engine/hook/chat/Send.hpp"

#include "engine/hook/Manager.hpp"

#include "engine/abi/Call.hpp"
#include "engine/abi/String.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/hook/screenView/Render.hpp"
#include "engine/memory/Access.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/actor/Local.hpp"

#include <atomic>
#include <chrono>
#include <deque>
#include <mutex>
#include <string>

namespace bigtittes::engine::hook::impl::chat_send {
namespace {

using Clock = std::chrono::steady_clock;

// where the screen view keeps its controller, and the controller its screen model, isn't mapped: both are searched
// this deep for an object that points back at our client the way a ClientInstanceScreenModel does
constexpr std::uintptr_t kViewSearch = 0x400;
constexpr std::uintptr_t kControllerSearch = 0x800;
constexpr auto kSearchInterval = std::chrono::milliseconds(500);
// lines sent back to back get eaten by chat spam limits, so queued lines go out at least this far apart
constexpr auto kSendGap = std::chrono::milliseconds(1000);

std::atomic<std::uintptr_t> model{0};
std::atomic<bool> wanted{false};
std::mutex queue_mutex;
std::deque<std::string> queue;
Clock::time_point searched_at{};
Clock::time_point sent_at{};

template <typename T>
bool read(std::uintptr_t address, T& out) {
    return address != 0 && (address & 7) == 0 && memory::read(address, &out, sizeof(out));
}

// a ClientInstanceScreenModel: its NonOwnerPointer holds our client's control block and the client itself
bool is_model(std::uintptr_t candidate, std::uintptr_t client, std::uintptr_t control) {
    std::uintptr_t held_control = 0;
    std::uintptr_t held_client = 0;
    return read(candidate + layout::ScreenModel::ClientControl, held_control) && held_control == control &&
        read(candidate + layout::ScreenModel::Client, held_client) && held_client == client;
}

// render thread: from the drawn view to its controller to its screen model, only while a line waits and none is known
bool on_render(std::uintptr_t view) {
    if (!wanted.load() || model.load() != 0 || layout::ScreenModel::Client == 0) {
        return true;
    }
    const auto now = Clock::now();
    if (now - searched_at < kSearchInterval) {
        return true;
    }
    searched_at = now;
    const std::uintptr_t client = sdk::actor::local_client().address();
    std::uintptr_t control = 0;
    if (client == 0 || !read(client + 0x8, control) || control == 0) {
        return true;
    }
    for (std::uintptr_t first = 0; first < kViewSearch; first += 8) {
        std::uintptr_t controller = 0;
        if (!read(view + first, controller) || controller == 0) {
            continue;
        }
        for (std::uintptr_t second = 0; second < kControllerSearch; second += 8) {
            std::uintptr_t candidate = 0;
            if (read(controller + second, candidate) && candidate != 0 && is_model(candidate, client, control)) {
                model = candidate;
                return true;
            }
        }
    }
    return true;
}

// game thread: one queued line out per update, through the chat box's own plain text path
void on_turn(sdk::LocalPlayer, float*) {
    std::string line;
    {
        std::lock_guard lock(queue_mutex);
        if (queue.empty()) {
            wanted = false;
            return;
        }
        wanted = true;
        const std::uintptr_t client = sdk::actor::local_client().address();
        std::uintptr_t control = 0;
        const std::uintptr_t found = model.load();
        if (found == 0) {
            return;
        }
        // a world change rebuilds the screens; a model that no longer points at our client is searched for again
        if (client == 0 || !read(client + 0x8, control) || !is_model(found, client, control)) {
            model = 0;
            return;
        }
        if (Clock::now() - sent_at < kSendGap) {
            return;
        }
        line = std::move(queue.front());
        queue.pop_front();
        sent_at = Clock::now();
    }
    auto* send = memory::resolve<void>(offsets::ChatScreen::SendChatMessage);
    if (send == nullptr) {
        return;
    }
    using SendChatMessage = bool(BIGTITTES_GAME_CALL*)(std::uintptr_t, const abi::String*);
    // its bool isn't "sent": it comes back false for lines that went out fine, so a line is sent once and never retried
    abi::String text = abi::make_string(line);
    (void)reinterpret_cast<SendChatMessage>(send)(model.load(), &text);
    abi::release(text);
}

void install() {
    screen_view::filter_render(&on_render);
    local_player::listen_turn(&on_turn);
}

void remove() {
    std::lock_guard lock(queue_mutex);
    queue.clear();
    model = 0;
    wanted = false;
}

}

bool send_message(std::string_view text) {
    if (layout::ScreenModel::Client == 0 || text.empty()) {
        return false;
    }
    std::lock_guard lock(queue_mutex);
    queue.emplace_back(text);
    wanted = true;
    return true;
}

const Registration registration{install, nullptr, remove};

}
