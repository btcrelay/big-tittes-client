#pragma once

#include "engine/sdk/Layout.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/entity/component/StateVector.hpp"

#include <cstddef>
#include <cstdint>

// the components almost every module reads, so their hashes and sizes live in one place
namespace bigtittes::engine::sdk::entity::component {

// {position xyz, previous position xyz, delta xyz}
inline constexpr std::uint32_t kStateVector = type_hash("StateVectorComponent");
inline constexpr std::size_t kStateVectorSize = sizeof(StateVector);
inline constexpr std::uintptr_t kStateVectorDelta = offsetof(StateVector, velocity);
// {pitch, yaw, previous pitch, previous yaw}
inline constexpr std::uint32_t kActorRotation = type_hash("ActorRotationComponent");
inline constexpr std::size_t kActorRotationSize = 16;
// {min xyz, max xyz, width, height}
inline constexpr std::uint32_t kShape = type_hash("AABBShapeComponent");
inline constexpr std::size_t kShapeSize = 32;
inline constexpr std::uint32_t kOnGround = type_hash("OnGroundFlagComponent");
// the actor's own entity id, next to its registry
inline constexpr std::uintptr_t kContextIdentifier = layout::Lookup::ContextIdentifier;

}
