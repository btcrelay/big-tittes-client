#pragma once

#include <cstdint>

namespace bigtittes::engine::sdk {

// A borrowed game object observed at the native boundary. It can be empty, and
// copying it does not extend the object's lifetime or make it safe on another thread.
template <typename Object>
class NativeRef {
public:
    constexpr NativeRef() noexcept = default;

    [[nodiscard]] static constexpr NativeRef from_address(std::uintptr_t address) noexcept {
        return NativeRef{address};
    }

    [[nodiscard]] constexpr std::uintptr_t address() const noexcept {
        return address_;
    }

    [[nodiscard]] constexpr explicit operator bool() const noexcept {
        return address_ != 0;
    }

    constexpr bool operator==(const NativeRef&) const noexcept = default;

private:
    explicit constexpr NativeRef(std::uintptr_t address) noexcept : address_(address) {}

    std::uintptr_t address_ = 0;
};

using Actor = NativeRef<struct ActorObject>;
using LocalPlayer = NativeRef<struct LocalPlayerObject>;
using ClientInstance = NativeRef<struct ClientInstanceObject>;
using Level = NativeRef<struct LevelObject>;

[[nodiscard]] constexpr Actor as_actor(LocalPlayer player) noexcept {
    return Actor::from_address(player.address());
}

}
