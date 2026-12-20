#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/List.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Number.hpp"
#include "modules/setting/Range.hpp"

#include <string>

namespace bigtittes::client::feature::impl::movement {

class Scaffold final : public Base {
public:
    enum class Kind {
        legit,
        god_bridge,
        blatant,
    };

    Scaffold();

    [[nodiscard]] std::string simple_suffix() const override;

    [[nodiscard]] Kind kind() const {
        return static_cast<Kind>(mode_.index());
    }
    [[nodiscard]] bool block_count() const {
        return block_count_.value();
    }
    [[nodiscard]] bool pitch_check() const {
        return pitch_check_.value();
    }
    [[nodiscard]] double pitch() const {
        return pitch_.value();
    }
    [[nodiscard]] bool blacklist() const {
        return blacklist_.value();
    }
    [[nodiscard]] std::string blacklisted() const {
        return block_blacklist_.enabled_names();
    }
    [[nodiscard]] bool whitelist() const {
        return whitelist_.value();
    }
    [[nodiscard]] std::string whitelisted() const {
        return block_whitelist_.enabled_names();
    }
    [[nodiscard]] double sneak_delay() const {
        return sneak_delay_.random();
    }
    [[nodiscard]] bool require_sneak() const {
        return require_sneak_.value();
    }
    [[nodiscard]] bool prevent_double_shift() const { return prevent_double_shift_.value(); }
    [[nodiscard]] bool auto_switch() const {
        return auto_switch_.value();
    }
    [[nodiscard]] bool tower() const {
        return tower_.value();
    }
    [[nodiscard]] int activation_blocks() const {
        return static_cast<int>(activation_blocks_.value());
    }

private:
    setting::Mode mode_{*this, "mode", "Mode", {"Legit", "GodBridge", "Blatant"}};
    setting::Range sneak_delay_{*this, "sneak_delay", "Sneak delay", 100.0, 200.0, 0.0, 500.0, 1.0};
    setting::Boolean require_sneak_{*this, "require_sneak", "Require sneak", false};
    setting::Boolean prevent_double_shift_{*this, "prevent_double_shift", "Prevent double shift", true};
    setting::Number activation_blocks_{*this, "activation_blocks", "Activation blocks", 2.0, 1.0, 4.0, 1.0};
    setting::Boolean auto_switch_{*this, "auto_switch", "Auto switch", true};
    setting::Boolean tower_{*this, "tower", "Tower", false};
    setting::Boolean block_count_{*this, "block_count", "Block count", false};
    setting::Boolean pitch_check_{*this, "pitch_check", "Pitch check", false};
    setting::Number pitch_{*this, "pitch", "Pitch", 45.0, 0.0, 90.0, 1.0};
    setting::Boolean blacklist_{*this, "blacklist", "Blacklist", true};
    setting::List block_blacklist_{*this,
                                   "block_blacklist",
                                   "Block Blacklist",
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
    setting::Boolean whitelist_{*this, "whitelist", "Whitelist", false};
    setting::List block_whitelist_{*this, "block_whitelist", "Block Whitelist", {"blocks"}};
};

}
