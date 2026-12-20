#pragma once

#include "engine/sdk/actor/Inventory.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace bigtittes::engine::hook::impl::container {

// game thread, every tick of an open container screen (chests, the inventory, ...)
using TickListener = void (*)(void* controller);
using TickFilter = bool (*)(void* controller);

void listen_tick(TickListener listener);
// The native screen keeps ticking while this filter holds BigTittes's inventory actions.
void set_tick_filter(TickFilter filter);

// platform glue; windows goes through the ContainerManagerModel, ios through the arm64 controller since the
// model getters are inlined there
[[nodiscard]] bool resolve();
[[nodiscard]] void* tick_site();
[[nodiscard]] bool has_collection(void* controller, std::string_view collection);
// ItemStack address for a slot of the collection
[[nodiscard]] std::uintptr_t slot(void* controller, std::string_view collection, int slot);
// the slot's item; false for an empty slot
[[nodiscard]] bool read_item(void* controller, std::string_view collection, int index, sdk::actor::HeldItem& out);
// shift-click: auto places the slot's item into the other side of the screen
void take(void* controller, std::string_view collection, int slot);
// picks one slot up and presses the other, like a number-key swap: the items trade places (or move into an empty
// slot); false where the target can't do it
bool swap(void* controller, std::string_view from_collection, int from_slot, std::string_view to_collection,
          int to_slot);
// one inventory click: a shift-click on `from`, or a swap of `from` with `to`
struct Move {
    std::string_view from;
    int from_slot = 0;
    std::string_view to;
    int to_slot = -1;
};

// throws the whole stack in a slot out of the screen, like the drop-all button; false where it isn't mapped
bool drop(void* controller, std::string_view collection, int slot);
// runs the move; a swap the target can't do falls back to shift-clicking both slots
void perform(void* controller, const Move& move);
// the screen holding the player's own inventory (armor slots are only there)
[[nodiscard]] bool is_inventory(void* controller);
struct HoveredSlot {
    std::string collection;
    int index = -1;
    bool operator==(const HoveredSlot&) const = default;
};
[[nodiscard]] bool can_read_hover();
[[nodiscard]] std::optional<HoveredSlot> hovered_slot(void* controller);
// empty when the title can't be read; callers treat that as a plain chest
[[nodiscard]] std::string title(void* controller);
// the block a block container screen belongs to; false for the inventory and entity containers (minecarts, mounts)
[[nodiscard]] bool block_position(void* controller, std::array<int, 3>& out);
void close(void* controller);

}
