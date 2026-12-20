#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Range.hpp"
#include "modules/setting/List.hpp"

namespace bigtittes::client::feature::impl::combat {

class AutoClicker final : public Base {
public:
    AutoClicker();

    [[nodiscard]] std::string detailed_suffix() const override;

    [[nodiscard]] bool hold_to_click() const {
        return hold_to_click_.value();
    }
    [[nodiscard]] bool trigger_mode() const {
        return trigger_mode_.value();
    }
    [[nodiscard]] bool break_blocks() const {
        return break_blocks_.value();
    }
    [[nodiscard]] double break_blocks_delay() const {
        return break_blocks_delay_.random();
    }
    [[nodiscard]] int minimum_cps() const {
        return static_cast<int>(cps_.low());
    }
    [[nodiscard]] int maximum_cps() const {
        return static_cast<int>(cps_.high());
    }
    [[nodiscard]] int randomization() const {
        return randomization_.index();
    }
    [[nodiscard]] bool jitter() const {
        return jitter_.value();
    }
    [[nodiscard]] bool limit_items() const {
        return limit_items_.value();
    }
    [[nodiscard]] std::string item_whitelist() const {
        return item_whitelist_.enabled_names();
    }
    [[nodiscard]] bool break_blocks_whitelist() const {
        return break_blocks_whitelist_.value();
    }
    [[nodiscard]] std::string break_blocks_items() const {
        return break_blocks_items_.enabled_names();
    }

private:
    setting::Boolean hold_to_click_{*this, "hold_to_click", "Hold to click", true};
    setting::Boolean trigger_mode_{*this, "trigger_mode", "Trigger mode", false};
    setting::Boolean break_blocks_{*this, "break_blocks", "Break blocks", false};
    setting::Range break_blocks_delay_{*this, "break_blocks_delay", "Break blocks delay", 0.0, 10.0, 0.0, 2000.0, 1.0};
    setting::Boolean break_blocks_whitelist_{*this, "break_blocks_whitelist", "Break blocks whitelist", false};
    setting::List break_blocks_items_{*this, "break_blocks_items", "Items", {"pickaxes", "shovels"}};
    setting::Range cps_{*this, "cps", "CPS", 6.0, 13.0, 1.0, 20.0, 1.0};
    setting::Mode randomization_{*this, "randomization", "Randomization", {"Normal", "Extra", "Extra+"}, 1};
    setting::Boolean jitter_{*this, "jitter", "Jitter", false};
    setting::Boolean limit_items_{*this, "limit_items", "Limit items", false};
    setting::List item_whitelist_{*this, "item_whitelist", "Item whitelist", {"swords"}};
};

}
