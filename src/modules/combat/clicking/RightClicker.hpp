#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Number.hpp"
#include "modules/setting/Range.hpp"
#include "modules/setting/List.hpp"

namespace bigtittes::client::feature::impl::combat {

class RightClicker final : public Base {
public:
    RightClicker();

    [[nodiscard]] std::string detailed_suffix() const override;

    [[nodiscard]] int minimum_cps() const {
        return static_cast<int>(cps_.low());
    }
    [[nodiscard]] int maximum_cps() const {
        return static_cast<int>(cps_.high());
    }
    [[nodiscard]] double start_delay() const {
        return start_delay_.value();
    }
    [[nodiscard]] int randomization() const {
        return randomization_.index();
    }
    [[nodiscard]] bool jitter() const {
        return jitter_.value();
    }
    [[nodiscard]] bool use_item_whitelist() const {
        return use_item_whitelist_.value();
    }
    [[nodiscard]] std::string item_whitelist() const {
        return item_whitelist_.enabled_names();
    }

private:
    setting::Range cps_{*this, "cps", "CPS", 7.0, 13.0, 1.0, 20.0, 1.0};
    setting::Number start_delay_{*this, "start_delay", "Start Delay", 0.0, 0.0, 1000.0, 1.0, "ms"};
    setting::Mode randomization_{*this, "randomization", "Randomization", {"Normal", "Extra", "Extra+"}, 2};
    setting::Boolean jitter_{*this, "jitter", "Jitter", false};
    setting::Boolean use_item_whitelist_{*this, "use_item_whitelist", "Use item whitelist", false};
    setting::List item_whitelist_{*this, "item_whitelist", "Item whitelist", {"blocks"}};
};

}
