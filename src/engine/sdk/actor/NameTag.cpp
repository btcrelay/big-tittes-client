#include "engine/sdk/actor/NameTag.hpp"

#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/entity/component/ActorOwner.hpp"
#include "engine/abi/String.hpp"
#include "engine/sdk/Layout.hpp"

#include <algorithm>
#include <cstring>

namespace bigtittes::engine::sdk::actor {
namespace {

constexpr std::uint32_t kActorOwner = entity::type_hash("ActorOwnerComponent");
using entity::component::ActorOwner;
static_assert(sizeof(ActorOwner) == layout::NameTag::ActorOwnerSize);
constexpr std::uintptr_t kContextRegistry = layout::NameTag::ContextRegistry;
constexpr std::uintptr_t kContextIdentifier = layout::NameTag::ContextIdentifier;

constexpr std::uintptr_t kSynchedData = layout::NameTag::SynchedData;
constexpr std::uintptr_t kNameItem = 4 * sizeof(std::uintptr_t);
constexpr std::uintptr_t kItemString = layout::NameTag::ItemString;
constexpr std::size_t kMaxName = 256;

template <typename T>
bool read(std::uintptr_t address, T& value) {
    return entity::read_bytes(address, &value, sizeof(value));
}

}

Actor actor_of(Actor any_actor, std::uint32_t identifier) {
    ActorOwner component;
    std::uintptr_t registry = 0;
    std::uintptr_t own_registry = 0;
    std::uint32_t own_identifier = 0;
    const std::uintptr_t owner = entity::find_component(any_actor, identifier, kActorOwner, sizeof(ActorOwner));
    if (owner == 0 || !read(owner, component) || !component.actor ||
        !read(any_actor.address() + kContextRegistry, registry) ||
        !read(component.actor.address() + kContextRegistry, own_registry) ||
        !read(component.actor.address() + kContextIdentifier, own_identifier) ||
        own_registry != registry || own_identifier != identifier) {
        return {};
    }
    return component.actor;
}

std::string name_tag(Actor actor) {
    std::uintptr_t data = 0;
    std::uintptr_t items = 0;
    std::uintptr_t item = 0;
    if (!actor || !read(actor.address() + kSynchedData, data) || !read(data, items) || !read(items + kNameItem, item) ||
        item == 0) {
        return {};
    }
    return abi::read_string(item + kItemString, kMaxName);
}

}
