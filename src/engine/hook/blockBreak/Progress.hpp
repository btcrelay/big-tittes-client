#pragma once

#include <array>
#include <cstdint>
#include <optional>

// breaking a block the crosshair isn't on: the destroy/attack handler and the start/continue destroy calls are pointed
// at a claimed block, attack can be held without the player, and the head turns to it (on screen or only in packets).
// one module drives it at a time; a lower owner wins when two claim at once
namespace bigtittes::engine::hook::impl::block_break {

enum class Owner : std::uint8_t {
    regen,
    bed_breaker,
    nuker,
};

struct Block {
    int x = 0;
    int y = 0;
    int z = 0;

    auto operator<=>(const Block&) const = default;
};

struct Target {
    Block block;
    int face = 1;
    float point[3]{};
};

// nullopt lets go
void claim(Owner owner, const std::optional<Target>& target);
// turns towards the block while set: silent only changes what the server is told
void rotate(Owner owner, const std::optional<Block>& block, bool silent);
// attack held as if the player did; released once no owner holds it
void hold_attack(Owner owner, bool held);
// claim, rotation and held attack of one owner, all at once
void release(Owner owner);

[[nodiscard]] bool read_eye(std::uintptr_t player, float* eye, float* feet_y);
// where on the block a click lands seen from the player: its top when standing above, else the side facing us at
// about the block's middle height. point is filled even out of reach; nullopt past the reach
[[nodiscard]] std::optional<Target> aim_at(std::uintptr_t player, const Block& block, std::array<float, 3>* point);
// 0..1 of the block being broken right now
[[nodiscard]] float destroy_progress(std::uintptr_t player);
// the next continue-destroy tick breaks the block once this reaches 1
void set_destroy_progress(std::uintptr_t player, float progress);

}
