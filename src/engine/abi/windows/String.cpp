#include "engine/abi/String.hpp"

#include "engine/abi/Allocator.hpp"
#include "engine/sdk/entity/Lookup.hpp"

#include <algorithm>
#include <cstring>

namespace bigtittes::engine::abi {
namespace {

// msvc: {char buffer[16] | char* heap, u64 size, u64 capacity}, inline while capacity < 16
constexpr std::uintptr_t kSize = 16;
constexpr std::uintptr_t kCapacity = 24;
constexpr std::uint64_t kInline = 15;

template <typename T>
bool read(std::uintptr_t address, T& value) {
    return sdk::entity::read_bytes(address, &value, sizeof(value));
}

}

std::string read_string(std::uintptr_t address, std::size_t limit) {
    char buffer[16]{};
    std::uint64_t size = 0;
    std::uint64_t capacity = 0;
    if (address == 0 || !sdk::entity::read_bytes(address, buffer, sizeof(buffer)) || !read(address + kSize, size) ||
        !read(address + kCapacity, capacity) || size > limit || capacity < size) {
        return {};
    }
    if (capacity <= kInline) {
        return std::string(buffer, size);
    }
    std::uintptr_t heap = 0;
    std::memcpy(&heap, buffer, sizeof(heap));
    std::string out(size, '\0');
    return size == 0 || sdk::entity::read_bytes(heap, out.data(), size) ? out : std::string();
}

bool write_string(std::uintptr_t address, std::string_view text) {
    std::uint64_t capacity = 0;
    if (address == 0 || !read(address + kCapacity, capacity)) {
        return false;
    }
    const std::uint64_t size = text.size();
    const char terminator = '\0';
    if (size <= capacity) {
        std::uintptr_t data = address;
        if (capacity > kInline && !read(address, data)) {
            return false;
        }
        sdk::entity::write_bytes(data, text.data(), text.size());
        sdk::entity::write_bytes(data + size, &terminator, 1);
        return sdk::entity::write_bytes(address + kSize, &size, sizeof(size));
    }
    const std::uint64_t grown = size | kInline;
    auto* data = static_cast<char*>(game_alloc(grown + 1));
    if (data == nullptr) {
        return false;
    }
    std::memcpy(data, text.data(), size);
    data[size] = '\0';
    std::uintptr_t old = 0;
    if (capacity > kInline) {
        read(address, old);
    }
    const auto pointer = reinterpret_cast<std::uintptr_t>(data);
    sdk::entity::write_bytes(address, &pointer, sizeof(pointer));
    sdk::entity::write_bytes(address + kSize, &size, sizeof(size));
    sdk::entity::write_bytes(address + kCapacity, &grown, sizeof(grown));
    if (old != 0) {
        game_free(reinterpret_cast<void*>(old));
    }
    return true;
}

String make_string(std::string_view text) {
    String value;
    const std::uint64_t size = text.size();
    std::uint64_t capacity = kInline;
    if (size <= kInline) {
        std::memcpy(value.storage, text.data(), size);
    } else {
        auto* heap = static_cast<char*>(game_alloc(size + 1));
        capacity = heap == nullptr ? 0 : size;
        if (heap != nullptr) {
            std::memcpy(heap, text.data(), size);
            heap[size] = '\0';
        }
        std::memcpy(value.storage, &heap, sizeof(heap));
    }
    const std::uint64_t stored = capacity == 0 ? 0 : size;
    std::memcpy(value.storage + kSize, &stored, sizeof(stored));
    std::memcpy(value.storage + kCapacity, &capacity, sizeof(capacity));
    return value;
}

std::string to_string(const String& value) {
    std::uint64_t size = 0;
    std::uint64_t capacity = 0;
    std::memcpy(&size, value.storage + kSize, sizeof(size));
    std::memcpy(&capacity, value.storage + kCapacity, sizeof(capacity));
    if (capacity <= kInline) {
        return std::string(reinterpret_cast<const char*>(value.storage), std::min<std::uint64_t>(size, kInline));
    }
    const char* heap = nullptr;
    std::memcpy(&heap, value.storage, sizeof(heap));
    return heap == nullptr ? std::string() : std::string(heap, size);
}

void release(String& value) {
    std::uint64_t capacity = 0;
    std::memcpy(&capacity, value.storage + kCapacity, sizeof(capacity));
    if (capacity > kInline) {
        void* heap = nullptr;
        std::memcpy(&heap, value.storage, sizeof(heap));
        game_free(heap);
    }
    value = {};
}

}
