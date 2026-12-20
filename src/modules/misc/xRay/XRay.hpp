#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Number.hpp"

#include <array>
#include <atomic>
#include <string_view>

namespace bigtittes::client::feature::impl::misc {

class XRay final : public Base {
public:
    XRay();

    [[nodiscard]] bool is_target(std::string_view name) const;
    [[nodiscard]] bool cave_mode() const;
    [[nodiscard]] int opacity() const;
    [[nodiscard]] bool take_reload();
    void on_enable() override;
    void on_disable() override;

private:
    struct Entry {
        std::string_view match;
        setting::Boolean* toggle;
    };

    setting::Number opacity_{*this, "opacity", "Opacity", 60.0, 0.0, 255.0, 1.0};
    setting::Boolean cave_mode_{*this, "cave_mode", "Cave Mode", false};
    setting::Boolean coal_ore_{*this, "coal_ore", "Coal Ore", true};
    setting::Boolean gold_ore_{*this, "gold_ore", "Gold Ore", true};
    setting::Boolean iron_ore_{*this, "iron_ore", "Iron Ore", true};
    setting::Boolean diamond_ore_{*this, "diamond_ore", "Diamond Ore", true};
    setting::Boolean emerald_ore_{*this, "emerald_ore", "Emerald Ore", true};
    setting::Boolean lapis_ore_{*this, "lapis_ore", "Lapis Lazuli Ore", true};
    setting::Boolean gold_block_{*this, "gold_block", "Gold Block", true};
    setting::Boolean iron_block_{*this, "iron_block", "Iron Block", true};
    setting::Boolean diamond_block_{*this, "diamond_block", "Diamond Block", true};
    setting::Boolean emerald_block_{*this, "emerald_block", "Emerald Block", true};

    std::array<Entry, 10> entries_;
    std::atomic_bool reload_ = false;
};

}
