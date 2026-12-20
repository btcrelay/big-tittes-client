#include "engine/sdk/actor/Attributes.hpp"
#include "engine/sdk/actor/AttributeInstance.hpp"

#include "engine/memory/Image.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/entity/Lookup.hpp"

namespace bigtittes::engine::sdk::actor {

std::optional<AttributeValue> attribute(Actor actor, Attribute which) {
    if constexpr (offsets::Attribute::Get == 0) {
        return std::nullopt;
    }
    auto* get = memory::resolve<void>(offsets::Attribute::Get);
    const std::uintptr_t offset = which == Attribute::health ? offsets::Attribute::Health
        : which == Attribute::absorption                     ? offsets::Attribute::Absorption
                                                             : offsets::Attribute::Hunger;
    auto* definition = memory::resolve<void>(offset);
    if (!actor || get == nullptr || definition == nullptr) {
        return std::nullopt;
    }
    const std::uintptr_t instance = attribute_instance(get, actor, definition);
    AttributeValue value;
    if (instance == 0 || !entity::read_floats(instance + layout::AttributeInstance::Current, &value.current, 1) ||
        !entity::read_floats(instance + layout::AttributeInstance::Max, &value.max, 1)) {
        return std::nullopt;
    }
    return value;
}

}
