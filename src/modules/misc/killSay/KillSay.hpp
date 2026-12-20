#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Number.hpp"
#include "modules/setting/Text.hpp"

#include <string>

namespace bigtittes::client::feature::impl::misc {

class KillSay final : public Base {
public:
    KillSay();

    [[nodiscard]] const std::string& message() const {
        return message_.value();
    }
    [[nodiscard]] double delay() const {
        return delay_.value();
    }
    [[nodiscard]] bool players_only() const {
        return players_only_.value();
    }

private:
    setting::Text message_{*this, "message", "Message", "gg {target}"};
    setting::Number delay_{*this, "delay", "Delay", 0.0, 0.0, 5000.0, 50.0, "ms"};
    setting::Boolean players_only_{*this, "players_only", "Players only", true};
};

}
