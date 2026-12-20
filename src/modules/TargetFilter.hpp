#pragma once

#include "modules/setting/Boolean.hpp"

#include <array>
#include <string>

namespace bigtittes::client::feature {

class TargetFilter {
public:
    explicit TargetFilter(Base& owner);

    [[nodiscard]] bool players() const {
        return players_.value();
    }
    [[nodiscard]] bool mobs() const {
        return mobs_.value();
    }
    [[nodiscard]] bool peaceful() const {
        return peaceful_.value();
    }
    [[nodiscard]] bool neutral() const {
        return neutral_.value();
    }
    [[nodiscard]] bool ignore_naked() const {
        return ignore_naked_.value();
    }
    [[nodiscard]] bool ignore_invisible() const {
        return ignore_invisible_.value();
    }
    [[nodiscard]] bool ignore_behind_walls() const {
        return ignore_behind_walls_.value();
    }

    [[nodiscard]] std::array<setting::Boolean*, 4> kinds() {
        return {&players_, &mobs_, &peaceful_, &neutral_};
    }
    [[nodiscard]] std::array<setting::Boolean*, 3> ignores() {
        return {&ignore_invisible_, &ignore_naked_, &ignore_behind_walls_};
    }
    [[nodiscard]] std::string summary() const;

private:
    setting::Boolean players_;
    setting::Boolean mobs_;
    setting::Boolean peaceful_;
    setting::Boolean neutral_;
    setting::Boolean ignore_naked_;
    setting::Boolean ignore_invisible_;
    setting::Boolean ignore_behind_walls_;
};

}
