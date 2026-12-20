#include "engine/sdk/actor/Flags.hpp"

#include "engine/sdk/entity/Lookup.hpp"

namespace bigtittes::engine::sdk::actor {
namespace {

constexpr std::uint32_t kActorDataFlag = entity::type_hash("ActorDataFlagComponent");
constexpr std::size_t kActorDataFlagSize = 24;

}

std::uintptr_t flags_of(Actor actor) {
    return entity::find_component(actor, kActorDataFlag, kActorDataFlagSize);
}

bool has_flag_in(std::uintptr_t flags, std::uint32_t flag) {
    std::uint8_t bits = 0;
    return flags != 0 && entity::read_byte(flags + (flag >> 3), bits) && (bits & (1U << (flag & 7))) != 0;
}

bool has_flag(Actor actor, std::uint32_t flag) {
    return has_flag_in(flags_of(actor), flag);
}

bool has_flag(Actor actor, std::uint32_t identifier, std::uint32_t flag) {
    return has_flag_in(entity::find_component(actor, identifier, kActorDataFlag, kActorDataFlagSize), flag);
}

}
