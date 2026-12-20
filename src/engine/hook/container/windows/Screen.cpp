#include "engine/hook/container/Screen.hpp"

#include "engine/abi/Call.hpp"
#include "engine/abi/String.hpp"
#include "engine/memory/Image.hpp"
#include "engine/memory/Access.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "platform/Input.hpp"

#include <array>
#include <string_view>

namespace bigtittes::engine::hook::impl::container {
namespace {

constexpr std::uintptr_t kManagerController = 0x12C0;
constexpr std::uintptr_t kMapEnd = 0x30;
constexpr std::uintptr_t kMapBuckets = 0x40;
constexpr std::uintptr_t kMapMask = 0x58;
constexpr std::uintptr_t kNodePrevious = 0x8;
constexpr std::uintptr_t kNodeKey = 0x10;
constexpr std::uintptr_t kNodeModel = 0x30;
constexpr int kMaxWalk = 64;
constexpr std::uintptr_t kContainerKind = 0xD78;
constexpr std::uintptr_t kContainerBlockPos = 0xD60;
constexpr std::int32_t kBlockContainer = 1;

using BlockContainerName = abi::String*(BIGTITTES_GAME_CALL*)(std::uintptr_t, abi::String*, const void*);
using GetSlot = std::uintptr_t(BIGTITTES_GAME_CALL*)(std::uintptr_t, const abi::String*, int);
using ShiftClick = std::uint64_t(BIGTITTES_GAME_CALL*)(const void*, const void*, const abi::String*, const int*);
using AssignSlot = void(BIGTITTES_GAME_CALL*)(std::uintptr_t, const abi::String*, int);
using PressSlot = std::uint64_t(BIGTITTES_GAME_CALL*)(void*, const abi::String*, int);
using RestoreSelection = void(BIGTITTES_GAME_CALL*)(void*);
// the drop button amount for the whole stack: {1, 0, false} ({1, 2, false} drops a single item), 12 bytes msvc hands
// over by pointer
struct DropAmount {
    std::int32_t count = 1;
    std::int32_t kind = 0;
    bool flag = false;
};
using DropSlot = void(BIGTITTES_GAME_CALL*)(void*, const abi::String*, int, const DropAmount*);

struct ShiftClickClosure {
    const void* table = nullptr;
    void* controller = nullptr;
};

GetSlot get_slot = nullptr;
ShiftClick shift_click = nullptr;
BlockContainerName block_container_name = nullptr;

struct Collection {
    explicit Collection(std::string_view name) : value(abi::make_string(name)) {
    }
    ~Collection() {
        abi::release(value);
    }
    Collection(const Collection&) = delete;
    Collection& operator=(const Collection&) = delete;
    abi::String value;
};

template <typename T>
bool read(std::uintptr_t address, T& value) {
    return sdk::entity::read_bytes(address, &value, sizeof(value));
}

std::uintptr_t manager_of(void* controller) {
    std::uintptr_t manager = 0;
    return read(reinterpret_cast<std::uintptr_t>(controller) + kManagerController, manager) ? manager : 0;
}

bool key_equals(std::uintptr_t node, std::string_view name) {
    std::uint64_t size = 0;
    std::uint64_t capacity = 0;
    if (!read(node + kNodeKey + 0x10, size) || !read(node + kNodeKey + 0x18, capacity) || size != name.size()) {
        return false;
    }
    std::uintptr_t text = node + kNodeKey;
    if (capacity >= 16 && !read(node + kNodeKey, text)) {
        return false;
    }
    std::array<char, 64> buffer{};
    return size < buffer.size() && sdk::entity::read_bytes(text, buffer.data(), size) &&
        std::string_view(buffer.data(), size) == name;
}

bool model_has(std::uintptr_t manager, std::string_view name) {
    std::uint64_t hash = 0xCBF29CE484222325ULL;
    for (const char c : name) {
        hash = (hash ^ static_cast<std::uint8_t>(c)) * 0x100000001B3ULL;
    }
    std::uintptr_t end = 0;
    std::uintptr_t buckets = 0;
    std::uint64_t mask = 0;
    if (!read(manager + kMapEnd, end) || !read(manager + kMapBuckets, buckets) || !read(manager + kMapMask, mask) ||
        buckets == 0) {
        return false;
    }
    const std::uintptr_t bucket = buckets + (hash & mask) * 16;
    std::uintptr_t first = 0;
    std::uintptr_t node = 0;
    if (!read(bucket, first) || !read(bucket + 8, node) || node == end) {
        return false;
    }
    for (int walked = 0; walked < kMaxWalk && node != 0; ++walked) {
        if (key_equals(node, name)) {
            std::uintptr_t model = 0;
            return read(node + kNodeModel, model) && model != 0;
        }
        if (node == first || !read(node + kNodePrevious, node)) {
            break;
        }
    }
    return false;
}

}

bool resolve() {
    get_slot = reinterpret_cast<GetSlot>(memory::resolve<void>(offsets::ContainerManagerModel::GetSlot));
    shift_click =
        reinterpret_cast<ShiftClick>(memory::resolve<void>(offsets::ContainerScreenController::HandleShiftClick));
    block_container_name = reinterpret_cast<BlockContainerName>(
        memory::resolve<void>(offsets::ContainerManagerModel::GetBlockContainerName));
    return get_slot != nullptr && shift_click != nullptr;
}

void* tick_site() {
    return memory::resolve<void>(offsets::ContainerScreenController::Tick);
}

bool has_collection(void* controller, std::string_view collection) {
    const std::uintptr_t manager = manager_of(controller);
    return manager != 0 && model_has(manager, collection);
}

bool can_read_hover() {
    return layout::ContainerController::HoveredSlot != 0;
}

std::optional<HoveredSlot> hovered_slot(void* controller) {
    if (controller == nullptr || !can_read_hover()) {
        return std::nullopt;
    }
    const auto address = reinterpret_cast<std::uintptr_t>(controller) + layout::ContainerController::HoveredSlot;
    HoveredSlot slot;
    if (!read(address + 0x20, slot.index) || slot.index < 0) {
        return std::nullopt;
    }
    slot.collection = abi::read_string(address, 64);
    return slot.collection.empty() ? std::nullopt : std::optional{std::move(slot)};
}

std::uintptr_t slot(void* controller, std::string_view collection, int slot) {
    const std::uintptr_t manager = manager_of(controller);
    const Collection name(collection);
    return manager != 0 ? get_slot(manager, &name.value, slot) : 0;
}

void take(void* controller, std::string_view collection, int slot) {
    const ShiftClickClosure closure{nullptr, controller};
    const Collection name(collection);
    shift_click(&closure, nullptr, &name.value, &slot);
}

bool swap(void* controller, std::string_view from_collection, int from_slot, std::string_view to_collection,
          int to_slot) {
    auto* assign = reinterpret_cast<AssignSlot>(memory::resolve<void>(offsets::ContainerScreenController::AssignSlot));
    auto* restore =
        reinterpret_cast<RestoreSelection>(memory::resolve<void>(offsets::ContainerScreenController::RestoreSelection));
    std::uintptr_t table = 0;
    std::uintptr_t press = 0;
    if (assign == nullptr || restore == nullptr || controller == nullptr ||
        !read(reinterpret_cast<std::uintptr_t>(controller), table) || table == 0 ||
        !read(table + layout::ContainerController::PressSlot, press) || !memory::in_image(press)) {
        return false;
    }
    const Collection from(from_collection);
    const Collection to(to_collection);
    assign(reinterpret_cast<std::uintptr_t>(controller) + layout::ContainerController::SelectedSlot, &from.value,
           from_slot);
    reinterpret_cast<PressSlot>(press)(controller, &to.value, to_slot);
    restore(controller);
    return true;
}

bool block_position(void* controller, std::array<int, 3>& out) {
    const auto self = reinterpret_cast<std::uintptr_t>(controller);
    std::int32_t kind = 0;
    return controller != nullptr && read(self + kContainerKind, kind) && kind == kBlockContainer &&
        sdk::entity::read_bytes(self + kContainerBlockPos, out.data(), sizeof(out));
}

bool drop(void* controller, std::string_view collection, int slot) {
    auto* function = reinterpret_cast<DropSlot>(memory::resolve<void>(offsets::ContainerScreen::DropSlot));
    if (function == nullptr || controller == nullptr) {
        return false;
    }
    const Collection name(collection);
    const DropAmount amount;
    function(controller, &name.value, slot, &amount);
    return true;
}

std::string title(void* controller) {
    std::int32_t kind = 0;
    const auto self = reinterpret_cast<std::uintptr_t>(controller);
    const std::uintptr_t manager = manager_of(controller);
    if (block_container_name == nullptr || manager == 0 || !read(self + kContainerKind, kind) ||
        kind != kBlockContainer) {
        return {};
    }
    abi::String name;
    block_container_name(manager, &name, reinterpret_cast<const void*>(self + kContainerBlockPos));
    std::string text = abi::to_string(name);
    abi::release(name);
    return text;
}

void close(void*) {
    platform::input::close_screen();
}

}
