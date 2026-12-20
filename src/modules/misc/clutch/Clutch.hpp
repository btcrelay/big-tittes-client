#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/List.hpp"
#include "modules/setting/Number.hpp"
#include "modules/setting/Range.hpp"

#include <atomic>
#include <string>

namespace bigtittes::client::feature::impl::misc {

class Clutch final : public Base {
public:
    Clutch();

    [[nodiscard]] bool on_void() const {
        return on_void_.value();
    }
    [[nodiscard]] bool on_lethal_fall() const {
        return on_lethal_fall_.value();
    }
    [[nodiscard]] bool on_more_than_x_blocks() const {
        return on_more_than_x_blocks_.value();
    }
    [[nodiscard]] double blocks() const {
        return blocks_.value();
    }
    [[nodiscard]] bool auto_ladder() const {
        return auto_ladder_.value();
    }
    [[nodiscard]] double speed() const {
        return speed_.value();
    }
    [[nodiscard]] bool silent_aim() const {
        return silent_aim_.value();
    }
    // the angle reset only exists for a visible aim
    [[nodiscard]] bool reset_angle() const {
        return reset_angle_.value() && !silent_aim_.value();
    }
    [[nodiscard]] double reset_angle_delay() const {
        return reset_angle_delay_.random();
    }
    [[nodiscard]] double reset_angle_delay_max() const {
        return reset_angle_delay_.high();
    }
    [[nodiscard]] bool return_to_last_slot() const {
        return return_to_last_slot_.value();
    }
    [[nodiscard]] double return_delay() const {
        return return_delay_.random();
    }
    [[nodiscard]] double return_delay_max() const {
        return return_delay_.high();
    }
    [[nodiscard]] double clutch_move_delay() const {
        return clutch_move_delay_.random();
    }
    [[nodiscard]] double clutch_move_delay_max() const {
        return clutch_move_delay_.high();
    }
    [[nodiscard]] double fail_delay() const {
        return fail_delay_.value();
    }
    [[nodiscard]] bool allow_staircase_up() const {
        return allow_staircase_up_.value();
    }
    [[nodiscard]] bool limit_blocks() const {
        return limit_blocks_.value();
    }
    [[nodiscard]] int max_blocks() const {
        return static_cast<int>(max_blocks_.value());
    }
    [[nodiscard]] bool blacklist() const {
        return blacklist_.value();
    }
    [[nodiscard]] std::string blacklisted() const {
        return block_blacklist_.enabled_names();
    }
    [[nodiscard]] bool held_whitelist() const {
        return held_whitelist_.value();
    }
    [[nodiscard]] std::string whitelisted() const {
        return held_block_whitelist_.enabled_names();
    }

    // blocks left: the clicks still pending while clutching, the hotbar's blocks otherwise
    void set_block_count(int count, bool clutching) {
        block_count_.store(count, std::memory_order_relaxed);
        clutching_.store(clutching, std::memory_order_relaxed);
    }
    [[nodiscard]] std::string simple_suffix() const override;

private:
    setting::Boolean on_void_{*this, "on_void", "On void", true};
    setting::Boolean on_lethal_fall_{*this, "on_lethal_fall", "On lethal fall", true};
    setting::Boolean on_more_than_x_blocks_{*this, "on_more_than_x_blocks", "On more than x blocks", false};
    setting::Number blocks_{*this, "blocks", "Blocks", 6.0, 3.0, 10.0, 1.0};
    setting::Boolean auto_ladder_{*this, "auto_ladder", "Auto ladder", true};
    setting::Number speed_{*this, "speed", "Speed", 3.5, 1.0, 10.0, 0.1};
    setting::Boolean silent_aim_{*this, "silent_aim", "Silent aim", false};
    setting::Boolean reset_angle_{*this, "reset_angle", "Reset angle", true};
    setting::Range reset_angle_delay_{*this, "reset_angle_delay", "Reset angle delay", 3.0, 6.0, 0.0, 10.0, 1.0};
    setting::Boolean return_to_last_slot_{*this, "return_to_last_slot", "Return to last slot", true};
    setting::Range return_delay_{*this, "return_delay", "Return delay", 3.0, 6.0, 0.0, 10.0, 1.0};
    setting::Range clutch_move_delay_{*this, "clutch_move_delay", "Clutch move delay", 3.0, 6.0, 0.0, 10.0, 1.0};
    setting::Number fail_delay_{*this, "fail_delay", "Fail delay", 100.0, 0.0, 500.0, 50.0, "ms"};
    setting::Boolean allow_staircase_up_{*this, "allow_staircase_up", "Allow staircase up", true};
    setting::Boolean show_block_count_{*this, "show_block_count", "Show block count", false};
    setting::Boolean limit_blocks_{*this, "limit_blocks", "Limit blocks", false};
    setting::Number max_blocks_{*this, "max_blocks", "Max blocks", 5.0, 1.0, 10.0, 1.0};
    setting::Boolean blacklist_{*this, "blacklist", "Blacklist", true};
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
    setting::Boolean held_whitelist_{*this, "held_whitelist", "Held whitelist", false};
    setting::List held_block_whitelist_{*this, "held_block_whitelist", "Held block whitelist", {"blocks"}};

    std::atomic<int> block_count_{0};
    std::atomic<bool> clutching_{false};
};

}
