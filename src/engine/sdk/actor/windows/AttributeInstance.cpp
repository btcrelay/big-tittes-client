#include "engine/sdk/actor/AttributeInstance.hpp"

#include "engine/abi/Call.hpp"

namespace bigtittes::engine::sdk::actor {

std::uintptr_t attribute_instance(void* get, Actor actor, void* definition) {
    std::uintptr_t handle[2]{};
    using Get = void*(BIGTITTES_GAME_CALL*)(std::uintptr_t, std::uintptr_t*, void*);
    reinterpret_cast<Get>(get)(actor.address(), handle, definition);
    return handle[0];
}

}
