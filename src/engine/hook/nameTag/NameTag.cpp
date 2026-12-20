#include "engine/hook/nameTag/Render.hpp"
#include "engine/hook/nameTag/Target.hpp"

#include "engine/hook/Backend.hpp"
#include "engine/hook/Manager.hpp"

#include <array>
#include <atomic>
#include <cstdint>

namespace bigtittes::engine::hook::impl::name_tag {
namespace {

constexpr std::size_t kMaxCallbacks = 8;

Detour hook;
std::array<std::atomic<TagListener>, kMaxCallbacks> listeners{};
std::array<std::atomic<TagFilter>, kMaxCallbacks> filters{};

// BaseActorRenderer's per-tag text draw (renderer, context, tag, ...): the outer loop walks the frame's tags and calls
// it with exactly these five (the fifth on the stack on windows, in x4 on arm64)
void render_text(std::uintptr_t renderer, std::uintptr_t context, std::uintptr_t tag, std::uintptr_t fourth,
                 std::uintptr_t fifth) {
    if (tag != 0) {
        for (auto& slot : filters) {
            if (const TagFilter filter = slot.load(std::memory_order_acquire); filter != nullptr && !filter(tag)) {
                return;
            }
        }
        for (auto& slot : listeners) {
            if (const TagListener listener = slot.load(std::memory_order_acquire)) {
                listener(tag);
            }
        }
    }
    hook.call<void>(renderer, context, tag, fourth, fifth);
}

template <typename T>
void add(std::array<std::atomic<T>, kMaxCallbacks>& slots, T callback) {
    for (auto& slot : slots) {
        T empty = nullptr;
        if (slot.load() == callback || slot.compare_exchange_strong(empty, callback)) {
            return;
        }
    }
}

void install() {
    if (void* target = render_text_target(); !hook && target != nullptr) {
        hook.attach(target, reinterpret_cast<void*>(&render_text));
    }
}

void remove() {
    hook.detach();
}

}

void listen_tag(TagListener listener) {
    add(listeners, listener);
}

void filter_tag(TagFilter filter) {
    add(filters, filter);
}

const Registration registration{install, nullptr, remove};

}
