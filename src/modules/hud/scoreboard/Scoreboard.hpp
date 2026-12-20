#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/List.hpp"

#include <string>

namespace bigtittes::client::feature::impl::overlay {

class Scoreboard final : public Base {
public:
    Scoreboard();

    [[nodiscard]] bool show_score_numbers() const {
        return show_score_numbers_.value();
    }
    [[nodiscard]] const setting::List& replacements() const {
        return replacements_;
    }
    [[nodiscard]] std::string replace(std::string text) const;

private:
    setting::Boolean show_score_numbers_{*this, "show_score_numbers", "Show score numbers", false};
    setting::List replacements_{*this, "replacements", "Replace scoreboard text", {}};
};

}
