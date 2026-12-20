#include "engine/hook/Manager.hpp"
#include "engine/hook/Backend.hpp"
#include "modules/misc/xRay/Coordinator.hpp"

#include "modules/Manager.hpp"
#include "modules/misc/packSwitcher/PackSwitcher.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/entity/Lookup.hpp"

#include <safetyhook.hpp>

#include <array>
#include <cstdint>
#include <utility>
#include <vector>

namespace bigtittes::engine::hook::impl::pack_switcher {
namespace {

using client::feature::impl::misc::PackSwitcher;

// ResourcePacksScreenController (26.60): which screen it runs, its active packs collection, and in each entry's item
// the pack, whose PackIdVersion (uuid + version, 80 bytes) is what a global stack is made of
constexpr std::uintptr_t kControllerScreen = 3488;
constexpr std::uint8_t kGlobalScreen = 1;
constexpr std::uintptr_t kActivePacks = 3448;
constexpr std::uintptr_t kCollectionBegin = 40;
constexpr std::size_t kCollectionEntry = 16;
constexpr std::uintptr_t kItemPack = 144;
constexpr std::uintptr_t kPackIdVersion = 336;
constexpr std::size_t kPackIdVersionSize = 80;
constexpr std::size_t kGateCount = 5;

using PackIdVersion = std::array<std::uint8_t, kPackIdVersionSize>;

// a byte copy only feeds the game's copy constructor (its strings still point at the live packs), it's never destroyed
struct PackList {
    const PackIdVersion* begin;
    const PackIdVersion* end;
    const PackIdVersion* capacity;
};

std::array<Mid, kGateCount> gates;
Detour move_hook;
Detour apply_hook;
Mid restack_vote;
Detour reload_hook;
// only the stack the switcher applies may restack and reload in a world, everything else keeps the game's own rules
thread_local bool applying = false;

bool enabled() {
    auto* switcher = client::feature::Manager::instance().find<PackSwitcher>();
    return switcher != nullptr && switcher->is_enabled();
}

// the pack screen's "nothing is loaded" answer, so a pack in a world can be picked, removed and reordered
template <std::size_t Site>
void allow(Registers& registers) {
    if (enabled()) {
        auto& context = *static_cast<safetyhook::Context*>(registers.native());
        context.rax = (context.rax & ~std::uintptr_t{0xFF}) | 1;
    }
}

// the in-world global screen never commits on its own, so every activate / deactivate queues the apply right away
std::uintptr_t on_move(std::uintptr_t handler, std::uintptr_t event) {
    const auto result = move_hook.call<std::uintptr_t>(handler, event);
    using QueueApply = void (*)(std::uintptr_t, const PackList*, bool, bool);
    auto* queue_apply = memory::resolve<void>(offsets::ResourcePacks::QueueApply);
    std::uintptr_t controller = 0;
    std::uint8_t screen = 0;
    std::uintptr_t collection = 0;
    std::uintptr_t range[2]{};
    if (!enabled() || queue_apply == nullptr || !sdk::actor::local_player() ||
        !sdk::entity::read_bytes(handler + 8, &controller, sizeof(controller)) || controller == 0 ||
        !sdk::entity::read_bytes(controller + kControllerScreen, &screen, 1) || screen != kGlobalScreen ||
        !sdk::entity::read_bytes(controller + kActivePacks, &collection, sizeof(collection)) || collection == 0 ||
        !sdk::entity::read_bytes(collection + kCollectionBegin, range, sizeof(range))) {
        return result;
    }
    if (range[1] < range[0] || (range[1] - range[0]) % kCollectionEntry != 0 ||
        (range[1] - range[0]) / kCollectionEntry > 4096) {
        return result;
    }
    std::vector<PackIdVersion> packs;
    for (std::uintptr_t entry = range[0]; entry < range[1]; entry += kCollectionEntry) {
        std::uintptr_t item = 0;
        std::uintptr_t pack = 0;
        PackIdVersion id{};
        if (sdk::entity::read_bytes(entry, &item, sizeof(item)) && item != 0 &&
            sdk::entity::read_bytes(item + kItemPack, &pack, sizeof(pack)) && pack != 0 &&
            sdk::entity::read_bytes(pack + kPackIdVersion, id.data(), id.size())) {
            packs.push_back(id);
        }
    }
    const auto* end = packs.empty() ? packs.data() : packs.data() + packs.size();
    const PackList list{packs.data(), end, end};
    reinterpret_cast<QueueApply>(queue_apply)(controller, &list, false, true);
    return result;
}

std::uintptr_t on_apply(std::uintptr_t command, std::uintptr_t client) {
    applying = enabled() && sdk::actor::local_player();
    const auto result = apply_hook.call<std::uintptr_t>(command, client);
    applying = false;
    return result;
}

// MinecraftGame votes against the restack in a world; for the switcher's own stack the vote passes
void restack(Registers& registers) {
    if (applying) {
        auto& context = *static_cast<safetyhook::Context*>(registers.native());
        context.r14 = (context.r14 & ~std::uintptr_t{0xFF}) | 1;
    }
}

// the reload frees the skins every player had uploaded; marking them stale brings them right back. it also rebuilds the
// block atlas, and chunks meshed before it keep the old uvs and draw missing textures until they rebuild, so they all do
std::uintptr_t on_reload(std::uintptr_t listener, std::uintptr_t manager) {
    const auto result = reload_hook.call<std::uintptr_t>(listener, manager);
    const std::uintptr_t client = sdk::actor::local_client().address();
    if (applying && client != 0 && sdk::actor::local_player()) {
        if (auto* reupload = memory::resolve<void>(offsets::ResourcePacks::ReuploadSkins)) {
            using Reupload = void (*)(std::uintptr_t);
            reinterpret_cast<Reupload>(reupload)(client);
        }
        // The native reload already replaced the atlas. Rebuild meshes on the next tick.
        xray::request_rebuild();
    }
    return result;
}

template <std::size_t... Index>
void attach_gates(const std::array<std::uintptr_t, kGateCount>& sites, std::index_sequence<Index...>) {
    ((gates[Index] || gates[Index].attach<allow<Index>>(memory::resolve<void>(sites[Index]))), ...);
}

void install() {
    if (offsets::ResourcePacks::PressGate == 0) {
        return;
    }
    attach_gates({offsets::ResourcePacks::PressGate, offsets::ResourcePacks::FocusGate, offsets::ResourcePacks::RemoveGate,
                  offsets::ResourcePacks::SortUpGate, offsets::ResourcePacks::SortDownGate},
                 std::make_index_sequence<kGateCount>{});
    if (!move_hook) {
        move_hook.attach(memory::resolve<void>(offsets::ResourcePacks::MoveHandler), reinterpret_cast<void*>(&on_move));
    }
    if (!apply_hook) {
        apply_hook.attach(memory::resolve<void>(offsets::ResourcePacks::ApplyCommand), reinterpret_cast<void*>(&on_apply));
    }
    if (!restack_vote) {
        restack_vote.attach<restack>(memory::resolve<void>(offsets::ResourcePacks::RestackVote));
    }
    if (!reload_hook) {
        reload_hook.attach(memory::resolve<void>(offsets::ResourcePacks::GameReload), reinterpret_cast<void*>(&on_reload));
    }
}

void remove() {
    for (Mid& gate : gates) {
        gate.detach();
    }
    move_hook.detach();
    apply_hook.detach();
    restack_vote.detach();
    reload_hook.detach();
}

}

const Registration registration{install, nullptr, remove};

}
