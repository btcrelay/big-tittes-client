#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Mode.hpp"

namespace bigtittes::client::feature::impl::movement {

class NoFall final : public Base {
public:
    NoFall();

    [[nodiscard]] std::string simple_suffix() const override;
    [[nodiscard]] bool anti_cheat() const;

private:
    setting::Mode mode_{*this, "mode", "Mode", {"Normal", "AntiCheat"}};
};

}
