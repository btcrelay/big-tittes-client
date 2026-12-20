#include "modules/misc/xRay/XRay.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::misc {

XRay::XRay()
    : Base("misc.xray", "Xray", Category::misc),
      entries_{{{"coal_ore", &coal_ore_},
                {"gold_ore", &gold_ore_},
                {"iron_ore", &iron_ore_},
                {"diamond_ore", &diamond_ore_},
                {"emerald_ore", &emerald_ore_},
                {"lapis_ore", &lapis_ore_},
                {"gold_block", &gold_block_},
                {"iron_block", &iron_block_},
                {"diamond_block", &diamond_block_},
                {"emerald_block", &emerald_block_}}} {
    describe("Renders whitelisted blocks through walls.");
    cave_mode_.describe("Only shows ores that are exposed to air.");
    opacity_.describe("How visible the blocks that are not whitelisted stay\n0 hides them completely");
    coal_ore_.describe("Shows coal ore through walls");
    gold_ore_.describe("Shows gold ore through walls");
    iron_ore_.describe("Shows iron ore through walls");
    diamond_ore_.describe("Shows diamond ore through walls");
    emerald_ore_.describe("Shows emerald ore through walls");
    lapis_ore_.describe("Shows lapis lazuli ore through walls");
    gold_block_.describe("Shows gold blocks through walls");
    iron_block_.describe("Shows iron blocks through walls");
    diamond_block_.describe("Shows diamond blocks through walls");
    emerald_block_.describe("Shows emerald blocks through walls");
}

bool XRay::is_target(std::string_view name) const {
    for (const auto& entry : entries_) {
        if (entry.toggle->value() && name.find(entry.match) != std::string_view::npos) {
            return true;
        }
    }
    return false;
}

bool XRay::cave_mode() const {
    return cave_mode_.value();
}

int XRay::opacity() const {
    return static_cast<int>(opacity_.value());
}

bool XRay::take_reload() {
    return reload_.exchange(false);
}

void XRay::on_enable() {
    reload_ = true;
}

void XRay::on_disable() {
    reload_ = true;
}

const Registration<XRay> registration;

}
