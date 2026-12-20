#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/List.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Number.hpp"
#include "modules/setting/Range.hpp"

#include <string>

namespace bigtittes::client::feature::impl::misc {

class BlockIn final : public Base {
public:
    enum class Priority {
        lowest_cost,
        hardest,
    };

    BlockIn();

    [[nodiscard]] double aim_speed() const {
        return aim_speed_.value();
    }
    [[nodiscard]] double place_delay() const {
        return place_delay_.random();
    }
    [[nodiscard]] Priority priority() const {
        return static_cast<Priority>(block_priority_.index());
    }
    [[nodiscard]] bool silent_aim() const {
        return silent_aim_.value();
    }
    [[nodiscard]] bool sneak() const {
        return sneak_.value();
    }
    [[nodiscard]] bool keep_sneak() const {
        return keep_sneak_.visible() && keep_sneak_.value();
    }
    [[nodiscard]] bool bed_finder() const {
        return bed_finder_.value();
    }
    [[nodiscard]] bool return_to_last_slot() const {
        return return_to_last_slot_.value();
    }
    [[nodiscard]] bool use_blacklist() const {
        return use_blacklist_.value();
    }
    [[nodiscard]] std::string blacklisted() const {
        return block_blacklist_.enabled_names();
    }

private:
    setting::Number aim_speed_{*this, "aim_speed", "Aim speed", 12.0, 1.0, 25.0, 0.1};
    setting::Range place_delay_{*this, "place_delay", "Place delay", 0.0, 30.0, 0.0, 250.0, 1.0};
    setting::Mode block_priority_{*this, "block_priority", "Block priority", {"Lowest cost", "Hardest"}};
    setting::Boolean silent_aim_{*this, "silent_aim", "Silent aim", false};
    setting::Boolean sneak_{*this, "sneak", "Sneak", false};
    setting::Boolean keep_sneak_{*this, "keep_sneak", "Keep sneak", true};
    setting::Boolean bed_finder_{*this, "bed_finder", "Bed finder", true};
    setting::Boolean return_to_last_slot_{*this, "return_to_last_slot", "Return to last slot", true};
    setting::Boolean use_blacklist_{*this, "use_blacklist", "Use blacklist", true};
    setting::List block_blacklist_{*this,
                                   "block_blacklist",
                                   "Block blacklist",
                                   {"dispenser",
                                    "noteblock",
                                    "web",
                                    "tnt",
                                    "mob_spawner",
                                    "enchanting_table",
                                    "fence",
                                    "jukebox",
                                    "melon_block",
                                    "command_block",
                                    "anvil",
                                    "glass_pane",
                                    "iron_bars",
                                    "ice",
                                    "packed_ice",
                                    "redstone_block",
                                    "gold_ore",
                                    "iron_ore",
                                    "coal_ore",
                                    "lapis_ore",
                                    "redstone_ore",
                                    "acacia_stairs",
                                    "wooden_pressure_plate",
                                    "stone_pressure_plate",
                                    "beacon",
                                    "sapling",
                                    "golden_rail",
                                    "detector_rail",
                                    "tallgrass",
                                    "deadbush",
                                    "yellow_flower",
                                    "red_flower",
                                    "brown_mushroom",
                                    "red_mushroom",
                                    "ladder",
                                    "rail",
                                    "trapdoor",
                                    "waterlily",
                                    "tripwire_hook",
                                    "carpet",
                                    "snow_layer",
                                    "trapped_chest",
                                    "daylight_detector",
                                    "hopper",
                                    "chest",
                                    "torch",
                                    "lever",
                                    "redstone_torch",
                                    "wooden_button",
                                    "stone_button",
                                    "cactus"}};
};

}
