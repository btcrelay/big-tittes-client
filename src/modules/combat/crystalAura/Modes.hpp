#pragma once

#include "modules/combat/crystalAura/Shared.hpp"

#include <cstdint>
#include <optional>
#include <string>

namespace bigtittes::engine::hook::impl::crystal_aura {

// what a GameMode::attack carried, the UseEntity packet the reference watches
struct Attacked {
    std::uint32_t identifier = 0;
    bool crystal = false;
    bool living = false;
    int hurt_time = 0;
    std::int64_t unique_id = 0;
};

// the reference's CrystalAuraPlacementSubModule
class Auto {
public:
    void tick(const CrystalAura& aura, Context& context);
    void post_tick(const CrystalAura& aura, Context& context);
    void attacked(const CrystalAura& aura, std::uintptr_t player, const Attacked& attack);
    void release(std::uintptr_t player);
    void world_change(std::uintptr_t player);
    [[nodiscard]] std::optional<rotation::Turn>& turn() {
        return turn_;
    }
    [[nodiscard]] CrystalAura::Shown shown(Context& context) const;
    [[nodiscard]] std::string suffix() const;

private:
    enum class Action { placing_obsidian, placing_crystal, attacking_crystal };

    struct Candidate {
        Face face;
        Vec position;
        double damage = 0.0;
        bool requires_obsidian = false;
        Action action = Action::placing_crystal;
        std::optional<std::uint32_t> crystal;
    };

    struct Search {
        bool low_efficiency = false;
        bool no_placement = false;
        bool out_of_range = false;
        bool blocked = false;
    };

    void invalidate();
    void reset(std::uintptr_t player);
    void remember(std::optional<std::uint32_t> target);
    [[nodiscard]] const Entity* active_target(const Context& context) const;
    [[nodiscard]] bool alive(const Context& context, std::optional<std::uint32_t> identifier) const;
    [[nodiscard]] bool valid_target(const CrystalAura& aura, Context& context, const Entity& entity) const;
    void update_target(const CrystalAura& aura, Context& context);
    [[nodiscard]] float damage_efficiency(const CrystalAura& aura, Context& context, const Entity& target,
                                          const Vec& explosion);
    [[nodiscard]] bool would_intersect(const CrystalAura& aura, Context& context, const Entity& target, const Face& face);
    [[nodiscard]] bool safe(const CrystalAura& aura, Context& context, const Vec& explosion) const;
    [[nodiscard]] bool has_placement_path(Context& context, const Face& face) const;
    [[nodiscard]] bool has_computed_hit(Context& context, const Face& face) const;
    [[nodiscard]] std::optional<Candidate> find_action(const CrystalAura& aura, Context& context, double range);
    [[nodiscard]] std::optional<Candidate> find_at_level(const CrystalAura& aura, Context& context, double range, int y);
    void validate_current(Context& context);
    void validate_action(const CrystalAura& aura, Context& context);
    void aim_at_action(const CrystalAura& aura, Context& context);
    void click_use(Context& context, const RayHit& hit);

    std::optional<std::uint32_t> target_;
    std::optional<std::uint32_t> last_target_;
    Clock::time_point last_target_at_{};
    std::optional<Candidate> current_;
    bool placement_sent_ = false;
    Clock::time_point obsidian_sent_at_{};
    bool attacked_ = false;
    bool attacked_last_tick_ = false;
    int crystal_slot_ = -1;
    int previous_slot_ = -1;
    // blatant: the slot the next use takes its item from, -1 uses the hand
    int use_slot_ = -1;
    Clock::time_point delay_from_ = Clock::now();
    std::optional<std::string> status_;
    bool low_efficiency_ = false;
    std::optional<rotation::Turn> turn_;
    std::optional<std::int64_t> pending_remove_;
    // the predicted target bodies of this tick, the planner gives the same answer every time it's asked
    std::optional<logic::clutch::Body> predicted_[2];
};

// the reference's CrystalAuraTargetSubModule: hold right click on obsidian with a crystal
class Manual {
public:
    void tick(const CrystalAura& aura, Context& context);
    void post_tick(const CrystalAura& aura, Context& context);
    void attacked(const CrystalAura& aura, std::uintptr_t player, const Attacked& attack);
    void clear(std::uintptr_t player);
    [[nodiscard]] std::optional<rotation::Turn>& turn() {
        return turn_;
    }
    [[nodiscard]] CrystalAura::Shown shown(const CrystalAura& aura, Context& context) const;

private:
    enum class State { idle, breaking_crystal, placing_crystal, placing_obsidian };

    void reset_state();
    void reset_obsidian();
    void release_rotation(std::uintptr_t player);
    void set_state(std::uintptr_t player, State state);
    [[nodiscard]] std::optional<std::uint32_t> crystal_above(const Context& context, const Pos& base) const;
    [[nodiscard]] bool can_place_above(Context& context, const Pos& base) const;
    [[nodiscard]] bool has_space(Context& context, const Pos& target) const;
    [[nodiscard]] bool alive_crystal(const Context& context) const;
    bool acquire(Context& context, const logic::block_in::Hit& hit);
    void placing_crystal(const CrystalAura& aura, Context& context);
    void breaking_crystal(const CrystalAura& aura, Context& context);
    void placing_obsidian(Context& context);
    void select(std::uintptr_t player, int slot);

    State state_ = State::idle;
    std::optional<Pos> target_;
    std::optional<std::uint32_t> tracked_;
    int crystal_slot_ = -1;
    int saved_slot_ = -1;
    int obsidian_slot_ = -1;
    std::optional<Pos> obsidian_support_;
    int obsidian_facing_ = -1;
    bool obsidian_placed_ = false;
    Clock::time_point action_from_ = Clock::now();
    std::optional<std::int64_t> pending_remove_;
    std::optional<rotation::Turn> turn_;
};

}
