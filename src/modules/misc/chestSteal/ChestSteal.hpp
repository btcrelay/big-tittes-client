#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/List.hpp"
#include "modules/setting/Range.hpp"

#include <string>

namespace bigtittes::client::feature::impl::misc {

class ChestSteal final : public Base {
public:
    ChestSteal();

    [[nodiscard]] bool check_menu() const {
        return check_menu_.value();
    }
    [[nodiscard]] bool best_only() const {
        return best_only_.value();
    }
    [[nodiscard]] bool keep_open() const {
        return keep_open_.value();
    }
    [[nodiscard]] bool shuffle() const {
        return shuffle_.value();
    }
    [[nodiscard]] double click_delay() const {
        return click_delay_.random();
    }
    [[nodiscard]] std::string blacklisted() const {
        return blacklisted_.enabled_names();
    }

private:
    setting::Boolean check_menu_{*this, "check_menu", "Check in menu", false};
    setting::Boolean best_only_{*this, "best_only", "Best only", false};
    setting::Boolean keep_open_{*this, "keep_open", "Keep open", false};
    setting::Boolean shuffle_{*this, "shuffle", "Shuffle", false};
    setting::Range click_delay_{*this, "click_delay", "Click delay", 150.0, 200.0, 50.0, 300.0, 5.0};
    setting::List blacklisted_{*this, "blacklisted", "Blacklisted", {}};
};

}
