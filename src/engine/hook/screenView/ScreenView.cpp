#include "engine/hook/Manager.hpp"
#include "engine/hook/Backend.hpp"
#include "engine/hook/screenView/Render.hpp"

#include "engine/memory/Image.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/entity/Lookup.hpp"

#include <array>
#include <atomic>

namespace bigtittes::engine::hook::impl::screen_view {
namespace {

constexpr std::size_t kMaxFilters = 32;

Detour hook;
thread_local bool drawing = false;

struct RenderScope {
    bool previous = drawing;
    RenderScope() {
        drawing = true;
    }
    ~RenderScope() {
        drawing = previous;
    }
};
std::array<std::atomic<RenderFilter>, kMaxFilters> filters{};
std::array<std::atomic<HideFilter>, kMaxFilters> hide_filters{};

void ignore_draw() {
}

// the render context gets a copy of its vtable with the draw slots emptied for the one call
struct MutedContext {
    std::uintptr_t context = 0;
    std::uintptr_t original = 0;
    alignas(16) std::array<std::uintptr_t, layout::UIRenderContext::VtableSize> table{};

    explicit MutedContext(std::uintptr_t target) {
        if (target == 0 || !sdk::entity::read_bytes(target, &original, sizeof(original)) || original == 0 ||
            !sdk::entity::read_bytes(original, table.data(), sizeof(table))) {
            return;
        }
        for (const int slot : layout::UIRenderContext::DrawSlots) {
            table[static_cast<std::size_t>(slot)] = reinterpret_cast<std::uintptr_t>(&ignore_draw);
        }
        const std::uintptr_t muted = reinterpret_cast<std::uintptr_t>(table.data());
        if (sdk::entity::write_bytes(target, &muted, sizeof(muted))) {
            context = target;
        }
    }
    ~MutedContext() {
        if (context != 0) {
            sdk::entity::write_bytes(context, &original, sizeof(original));
        }
    }
    MutedContext(const MutedContext&) = delete;
    MutedContext& operator=(const MutedContext&) = delete;
};

void setup_and_render(void* view, void* context) {
    bool keep = true;
    for (auto& filter : filters) {
        if (RenderFilter callback = filter.load(std::memory_order_acquire)) {
            keep = callback(reinterpret_cast<std::uintptr_t>(view)) && keep;
        }
    }
    if (!keep) {
        return;
    }
    const RenderScope scope;
    bool hide = false;
    for (auto& filter : hide_filters) {
        if (HideFilter callback = filter.load(std::memory_order_acquire)) {
            hide = callback(reinterpret_cast<std::uintptr_t>(view)) || hide;
        }
    }
    if (hide) {
        const MutedContext muted(reinterpret_cast<std::uintptr_t>(context));
        hook.call<void>(view, context);
        return;
    }
    hook.call<void>(view, context);
}

void install() {
    if (hook) {
        hook.enable();
    } else if (auto* site = memory::resolve<void>(offsets::ScreenView::SetupAndRender)) {
        hook.attach(site, reinterpret_cast<void*>(&setup_and_render));
    }
}

void remove() {
    if (hook) {
        hook.disable();
    }
}

}

bool rendering() {
    return drawing;
}

void filter_render(RenderFilter filter) {
    for (auto& slot : filters) {
        RenderFilter empty = nullptr;
        if (slot.load() == filter || slot.compare_exchange_strong(empty, filter)) {
            return;
        }
    }
}

void hide_render(HideFilter filter) {
    for (auto& slot : hide_filters) {
        HideFilter empty = nullptr;
        if (slot.load() == filter || slot.compare_exchange_strong(empty, filter)) {
            return;
        }
    }
}

const Registration registration{install, nullptr, remove};

}
