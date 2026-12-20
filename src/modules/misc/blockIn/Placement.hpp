#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace bigtittes::engine::logic::block_in {

// facings use the java ordering: 0 down, 1 up, 2 north (-z), 3 south (+z), 4 west (-x), 5 east (+x)
inline constexpr int kNoFacing = -1;
inline constexpr int kDown = 0;
inline constexpr int kUp = 1;
// the horizontal facings by horizontal index: south, west, north, east
inline constexpr int kHorizontals[4]{3, 4, 2, 5};

[[nodiscard]] constexpr int opposite(int facing) {
    return facing < 0 ? kNoFacing : facing ^ 1;
}
[[nodiscard]] int horizontal_index(int facing);
// the horizontal facing a yaw (or any angle in degrees) points to
[[nodiscard]] int facing_from_angle(double angle);

struct Pos {
    int x = 0;
    int y = 0;
    int z = 0;

    [[nodiscard]] Pos offset(int facing) const;
    [[nodiscard]] Pos up() const {
        return {x, y + 1, z};
    }
    bool operator==(const Pos&) const = default;
};

struct PosHash {
    std::size_t operator()(const Pos& pos) const;
};

using PosSet = std::unordered_set<Pos, PosHash>;

struct Vec {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

struct Box {
    double low[3]{};
    double high[3]{};
};

// a block to click: the face of `support` (offset) or the replaceable block itself (not offset)
struct Target {
    Pos support;
    int facing = kNoFacing;
    bool offset_from_support = true;
    int depth = 0;
    Vec hit_point;

    [[nodiscard]] Pos placed() const {
        return offset_from_support && facing != kNoFacing ? support.offset(facing) : support;
    }
};

struct Segment {
    int facing = kNoFacing;
    std::deque<Target> pending;
};

// one column of the enclosure: the block at the feet, the one above it when it has a support block, and the
// sides already covered by the neighbouring columns
struct Node {
    Pos base;
    std::optional<Pos> support;
    int support_facing = kNoFacing;
    int base_facing = kNoFacing;
    std::vector<int> blocked_base;
    std::vector<int> blocked_support;
    PosSet occupied;
    std::vector<Segment> paths;
    int retry = 0;

    Node(Pos base, int support_facing, bool with_support);
    explicit Node(Pos base) : Node(base, kNoFacing, false) {
    }

    [[nodiscard]] bool has_support() const {
        return support.has_value();
    }
    [[nodiscard]] bool base_blocked(int facing) const;
    [[nodiscard]] bool support_blocked(int facing) const;
    void block_base(int facing);
    void block_support(int facing);
};

struct Hit {
    bool block = false;
    Pos pos;
    int face = kNoFacing;
    Vec point;
};

// what the search can see this tick: the local player, the blocks around (read once each), the other entities
class World {
public:
    World(std::uintptr_t actor, Vec feet, Box box, double eye_height, std::vector<Box> entities);

    [[nodiscard]] std::uintptr_t actor() const {
        return actor_;
    }
    [[nodiscard]] const Vec& feet() const {
        return feet_;
    }
    [[nodiscard]] Vec eye() const {
        return {feet_.x, feet_.y + eye_height_, feet_.z};
    }
    [[nodiscard]] double eye_y() const {
        return feet_.y + eye_height_;
    }
    [[nodiscard]] const Box& box() const {
        return box_;
    }

    [[nodiscard]] const std::string& name(const Pos& pos);
    // air
    [[nodiscard]] bool air(const Pos& pos);
    // air or a block a placement replaces (grass, water, snow layers)
    [[nodiscard]] bool replaceable(const Pos& pos);
    // nothing to click on: air, liquids, fire
    [[nodiscard]] bool empty(const Pos& pos);
    // a block that stops movement
    [[nodiscard]] bool solid(const Pos& pos);
    [[nodiscard]] bool bed(const Pos& pos);
    // a block that opens something when clicked, never placed against
    [[nodiscard]] bool interactive(const Pos& pos);

    // no other entity overlaps the block
    [[nodiscard]] bool space_clear(const Pos& pos) const;
    // no entity inside `bounds` stands between the two points
    [[nodiscard]] bool entity_path_clear(const Box& bounds, const Vec& from, const Vec& to) const;
    // the player's box sits wholly inside the block's column
    [[nodiscard]] bool inside_column(const Pos& pos) const;
    [[nodiscard]] Hit raycast(const Vec& from, const Vec& to);

    // reads `pos` as `name` until forget(); clutch's simulation places its blocks like this and takes them back after
    void assume(const Pos& pos, std::string name);
    void forget(const Pos& pos);

private:
    std::uintptr_t actor_;
    Vec feet_;
    Box box_;
    double eye_height_;
    std::vector<Box> entities_;
    std::unordered_map<Pos, std::string, PosHash> names_;
};

template <typename T>
struct Strategy {
    int max_depth = 0;
    std::function<bool(const Pos&)> can_visit = [](const Pos&) {
        return true;
    };
    std::function<bool(const Pos&)> valid;
    std::function<int(const std::vector<T>&)> score = [](const std::vector<T>& path) {
        return static_cast<int>(path.size());
    };
};

[[nodiscard]] std::vector<Target> find_placement_path(World& world, const Pos& origin, const Vec& eye,
                                                      const Pos& current, int initial_facing, int incoming_facing,
                                                      const Strategy<Target>& strategy, int depth);
[[nodiscard]] std::vector<Node> find_node_path(const Pos& current, int incoming_facing, int initial_facing,
                                               const Strategy<Node>& strategy, int depth);
// the first corner of the target face, working inwards, that a ray from the eye actually lands on
[[nodiscard]] std::optional<Vec> first_hit_point(World& world, const Vec& eye, const Target& target);

}
