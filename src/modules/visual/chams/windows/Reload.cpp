#include "modules/visual/chams/Reload.hpp"
#include "engine/abi/Allocator.hpp"
#include "engine/hook/Backend.hpp"
#include "engine/memory/Access.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/Offsets.hpp"
#include "platform/Log.hpp"

#include <windows.h>

#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace bigtittes::engine::hook::impl::chams::reload {
namespace {

// MSVC layouts, per target in Layout.hpp. The native cache returns shared_ptr<ClientResourcePointer>;
// that client owns a separate shared_ptr<ResourceBlock<ResolvedMaterialResource>>.
constexpr std::size_t kBackendDefines = layout::ChamsReload::BackendDefines;
constexpr std::size_t kClientBlock = layout::ChamsReload::ClientBlock;
constexpr const char* kPatchedPrefix = "BigTittes";
constexpr auto kLookupBytes = layout::ChamsReload::LookupBytes;
constexpr auto kOverridesBytes = layout::ChamsReload::OverridesBytes;
constexpr auto kQueueBytes = layout::ChamsReload::QueueBytes;

struct Shared {
    std::uintptr_t object = 0;
    std::uintptr_t control = 0;
};
struct CachedResource {
    std::uintptr_t key = 0;
    std::uint64_t version = 0;
    Shared original;
    Shared replacement;
};
struct ResourceCache {
    std::uint64_t magic;
    SRWLOCK lock;
    std::uint32_t count;
    CachedResource entries[512];
};
ResourceCache* resource_cache = nullptr;
std::uint64_t asset_version = 0;

bool open_cache() {
    wchar_t name[96]{};
    std::swprintf(name, 96, L"Local\\BigTittesChamsResources-v1-%lu", GetCurrentProcessId());
    HANDLE mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(ResourceCache), name);
    if (mapping == nullptr)
        return false;
    const bool existing = GetLastError() == ERROR_ALREADY_EXISTS;
    auto* view = static_cast<ResourceCache*>(MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(ResourceCache)));
    if (view == nullptr) {
        CloseHandle(mapping);
        return false;
    }
    constexpr std::uint64_t magic = 0x4348414D53434131ULL;
    if (!existing) {
        InitializeSRWLock(&view->lock);
        view->magic = magic;
    } else {
        CloseHandle(mapping);
    }
    if (view->magic != magic || view->count > 512) {
        UnmapViewOfFile(view);
        return false;
    }
    // The first mapping handle deliberately belongs to the process. RenderDragon
    // jobs borrow these resources beyond a lookup and beyond DLL uninjection.
    resource_cache = view;
    return true;
}
struct Replacement {
    Shared original;
    Shared replacement;
    std::string name;
    bool ready = false;
};

Detour lookup_hook;
Detour overrides_hook;
std::shared_mutex mutex;
std::unordered_map<std::uintptr_t, Replacement> replacements;
// every material goes through the lookup; remember the ones we never replace
std::unordered_set<std::uintptr_t> ignored;
std::atomic<bool> loaded{false};
std::atomic<bool> stopping{false};
std::atomic<unsigned> active{0};
bool requested = false;

void log(const std::string& text) {
    platform::log::write("chams", text);
}

template <typename T>
T read(std::uintptr_t address) {
    T value{};
    return memory::read(address, &value, sizeof(value)) ? value : T{};
}

std::string game_string(std::uintptr_t address) {
    const auto length = read<std::uintptr_t>(address + 16);
    if (length == 0 || length > 128) {
        return {};
    }
    const auto data = read<std::uintptr_t>(address + 24) < 16 ? address : read<std::uintptr_t>(address);
    std::string value(length, '\0');
    return memory::read(data, value.data(), length) ? value : std::string{};
}

void retain(std::uintptr_t control) {
    InterlockedIncrement(reinterpret_cast<volatile LONG*>(control + 8));
}

void release(std::uintptr_t control) {
    if (control == 0 || InterlockedDecrement(reinterpret_cast<volatile LONG*>(control + 8)) != 0) {
        return;
    }
    const auto table = read<std::uintptr_t>(control);
    reinterpret_cast<void (*)(std::uintptr_t)>(read<std::uintptr_t>(table))(control);
    if (InterlockedDecrement(reinterpret_cast<volatile LONG*>(control + 12)) == 0) {
        reinterpret_cast<void (*)(std::uintptr_t)>(read<std::uintptr_t>(table + 8))(control);
    }
}

std::uintptr_t backend_of(const Shared& shared) {
    const auto block = read<std::uintptr_t>(shared.object + kClientBlock);
    return read<std::uintptr_t>(read<std::uintptr_t>(block + 24));
}

Shared create(std::uintptr_t service, const Shared& original, std::uintptr_t definition, std::uintptr_t backend) {
    alignas(16) std::array<std::uint8_t, 128> parameters{};
    const std::string name = game_string(definition + 0x40);
    if (name.empty() || !memory::read(backend + kBackendDefines, parameters.data() + 32, 64)) {
        return {};
    }
    // The patched copy installs beside the stock material, so the game's own Actor
    // pipelines stay stock and every replacement creates fresh pipelines after injection.
    const std::string patched = kPatchedPrefix + name;
    char* heap = nullptr;
    if (patched.size() >= 16) {
        heap = static_cast<char*>(abi::game_alloc(patched.size() + 1));
        if (heap == nullptr)
            return {};
        std::memcpy(heap, patched.c_str(), patched.size() + 1);
        std::memcpy(parameters.data(), &heap, sizeof(heap));
    } else {
        std::memcpy(parameters.data(), patched.c_str(), patched.size() + 1);
    }
    // MSVC std::string: buffer or pointer, size, capacity. QueueMaterial copies it.
    const std::uint64_t size = patched.size(), capacity = heap ? patched.size() : 15;
    std::memcpy(parameters.data() + 16, &size, 8);
    std::memcpy(parameters.data() + 24, &capacity, 8);
    // Same native control-block type and allocator as the cache's make_shared<ClientResourcePointer>.
    auto* wrapper = static_cast<std::uintptr_t*>(abi::game_alloc(40));
    if (wrapper == nullptr) {
        abi::game_free(heap);
        return {};
    }
    parameters[120] = 1;
    std::array<std::uintptr_t, 3> resource{};
    auto factory = memory::resolve<void>(offsets::ActorRender::QueueMaterial);
    reinterpret_cast<void* (*)(std::uintptr_t, void*, const void*)>(factory)(service, resource.data(),
                                                                             parameters.data());
    abi::game_free(heap);
    constexpr std::size_t result = layout::ChamsReload::QueueResult;
    if (resource[result] == 0 || resource[result + 1] == 0) {
        abi::game_free(wrapper);
        return {};
    }
    wrapper[0] = read<std::uintptr_t>(original.control);
    wrapper[1] = 0x100000001ULL;
    // Move the factory result's ownership into the client. The queued transaction
    // retains its original target, so no existing backend is replaced or freed.
    // 26.52 clients start with a vtable, 26.60 clients are just the resource shared_ptr.
    std::size_t slot = 2;
    if constexpr (kClientBlock != 0)
        wrapper[slot++] = read<std::uintptr_t>(original.object);
    wrapper[slot] = resource[result];
    wrapper[slot + 1] = resource[result + 1];
    return {reinterpret_cast<std::uintptr_t>(wrapper + 2), reinterpret_cast<std::uintptr_t>(wrapper)};
}

Shared cached_resource(std::uintptr_t service, const Shared& original, std::uintptr_t definition,
                       std::uintptr_t backend) {
    if (resource_cache == nullptr)
        return {};
    AcquireSRWLockExclusive(&resource_cache->lock);
    Shared result;
    for (std::uint32_t i = 0; i < resource_cache->count; ++i) {
        const auto& entry = resource_cache->entries[i];
        if (entry.key == original.object && entry.version == asset_version) {
            result = entry.replacement;
            break;
        }
    }
    if (result.object == 0 && resource_cache->count < 512) {
        result = create(service, original, definition, backend);
        if (result.object != 0) {
            retain(original.control);
            resource_cache->entries[resource_cache->count++] = {original.object, asset_version, original, result};
        }
    }
    ReleaseSRWLockExclusive(&resource_cache->lock);
    return result;
}

void substitute(std::uintptr_t service, Shared* output) {
    if (!requested || stopping.load(std::memory_order_acquire) || output == nullptr || output->object == 0 ||
        output->control == 0) {
        return;
    }
    const auto key = output->object;
    {
        std::shared_lock shared(mutex);
        if (ignored.contains(key))
            return;
    }
    std::unique_lock lock(mutex);
    auto found = replacements.find(key);
    if (found == replacements.end()) {
        const auto block = read<std::uintptr_t>(key + kClientBlock);
        const auto payload = read<std::uintptr_t>(block + 24);
        const auto definition = read<std::uintptr_t>(payload + 8);
        const auto backend = read<std::uintptr_t>(payload);
        const std::string name = game_string(definition + 0x40);
        // still loading: decide on a later lookup
        if (backend == 0 || name.empty())
            return;
        if ((name != "Actor" && name != "ActorGlint" && name != "ActorMultiTexture" && name != "ActorTint" &&
             name != "ActorPattern" && name != "ActorPatternGlint" && name != "ItemInHandColor" &&
             name != "ItemInHandColorGlint" && name != "ItemInHandTextured")) {
            ignored.insert(key);
            return;
        }
        const Shared replacement = cached_resource(service, *output, definition, backend);
        if (replacement.object == 0) {
            // a failed create already queued a native transaction; retrying per lookup leaks one per frame
            ignored.insert(key);
            log("Chams reload: could not create separate " + name + " resource");
            return;
        }
        found = replacements.emplace(key, Replacement{*output, replacement, name}).first;
        log("Chams reload: created separate " + name + " resource");
    }
    auto& replacement = found->second;
    if (backend_of(replacement.replacement) == 0) {
        return;
    }
    if (!replacement.ready) {
        replacement.ready = true;
        loaded = true;
        log("Chams reload: separate " + replacement.name + " resource ready");
    }
    retain(replacement.replacement.control);
    release(output->control);
    *output = replacement.replacement;
}

struct Call {
    Call() {
        active.fetch_add(1, std::memory_order_acq_rel);
    }
    ~Call() {
        active.fetch_sub(1, std::memory_order_release);
    }
};

// Both 26.52 lookups also read two stack arguments. Dropping these corrupts the
// material-name view on a cache miss; the title screen's cache hits hid the bug.
void* lookup(std::uintptr_t owner, Shared* output, std::uintptr_t key, std::uintptr_t service,
             std::uintptr_t material_name, std::uintptr_t defines) {
    Call call;
    void* result = lookup_hook.call<void*>(owner, output, key, service, material_name, defines);
    substitute(service, output);
    return result;
}

void* lookup_with_overrides(std::uintptr_t owner, Shared* output, std::uintptr_t key, std::uintptr_t service,
                            std::uintptr_t material_name, std::uintptr_t defines) {
    Call call;
    void* result = overrides_hook.call<void*>(owner, output, key, service, material_name, defines);
    substitute(service, output);
    return result;
}

bool matches(std::uintptr_t offset, const std::array<std::uint8_t, 16>& expected) {
    std::array<std::uint8_t, 16> actual{};
    return memory::read(reinterpret_cast<std::uintptr_t>(memory::resolve<void>(offset)), actual.data(),
                        actual.size()) &&
        actual == expected;
}

}

void install() {
    wchar_t executable[32768]{};
    const DWORD length = GetModuleFileNameW(nullptr, executable, 32768);
    if (length == 0 || length >= 32768) {
        return;
    }
    std::ifstream file(std::filesystem::path(executable).parent_path() / "data/renderer/materials/bigtittes-chams.abi");
    std::string abi;
    std::getline(file, abi);
    requested = abi == "bigtittes-chams-v3";
    if (!requested || !matches(offsets::ActorRender::MaterialLookup, kLookupBytes) ||
        !matches(offsets::ActorRender::MaterialLookupWithOverrides, kOverridesBytes) ||
        !matches(offsets::ActorRender::QueueMaterial, kQueueBytes)) {
        log("Chams reload: assets missing or fingerprint mismatch");
        return;
    }
    std::ifstream manifest(std::filesystem::path(executable).parent_path() /
                               "data/renderer/materials/bigtittes-chams.json",
                           std::ios::binary);
    if (!manifest || !open_cache()) {
        requested = false;
        log("Chams reload: material manifest or process resource cache unavailable");
        return;
    }
    asset_version = 0xcbf29ce484222325ULL;
    for (char byte; manifest.get(byte);) {
        asset_version = (asset_version ^ static_cast<unsigned char>(byte)) * 0x100000001b3ULL;
    }
    if (!lookup_hook.attach(memory::resolve<void>(offsets::ActorRender::MaterialLookup),
                            reinterpret_cast<void*>(&lookup)) ||
        !overrides_hook.attach(memory::resolve<void>(offsets::ActorRender::MaterialLookupWithOverrides),
                               reinterpret_cast<void*>(&lookup_with_overrides))) {
        lookup_hook.disable();
        overrides_hook.disable();
        log("Chams reload: material lookup hook failed");
    }
}

void remove() {
    stopping = true;
    lookup_hook.disable();
    overrides_hook.disable();
    while (active.load(std::memory_order_acquire) != 0) {
        Sleep(1);
    }
    std::lock_guard lock(mutex);
    // Native render-pool jobs do not retain the lookup's shared_ptr. Their
    // backends stay in the process cache, including older asset revisions.
    replacements.clear();
    ignored.clear();
    if (resource_cache != nullptr) {
        UnmapViewOfFile(resource_cache);
        resource_cache = nullptr;
    }
    loaded = false;
}

bool ready() {
    return loaded.load(std::memory_order_acquire);
}

}
