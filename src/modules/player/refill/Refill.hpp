#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/List.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Range.hpp"

#include <string>

namespace bigtittes::client::feature::impl::player {

class Refill final : public Base {
public:
    enum class Type {
        both,
        pots,
        soup,
    };

    Refill();

    [[nodiscard]] bool vertical() const {
        return vertical_.value();
    }
    [[nodiscard]] bool scatter() const {
        return scatter_.value();
    }
    [[nodiscard]] bool hotbar_clear() const {
        return hotbar_clear_.value();
    }
    [[nodiscard]] std::string allowed_items() const {
        return allowed_items_.enabled_names();
    }
    [[nodiscard]] double delay() const {
        return delay_.random();
    }
    [[nodiscard]] bool instant() const {
        return delay_.high() <= 0.0;
    }
    [[nodiscard]] Type type() const {
        return static_cast<Type>(type_.index());
    }

private:
    setting::Boolean vertical_{*this, "vertical", "Vertical", false};
    setting::Boolean scatter_{*this, "scatter", "Scatter", false};
    setting::Boolean hotbar_clear_{*this, "hotbar_clear", "Hotbar clear", false};
    setting::List allowed_items_{*this, "allowed_items", "Non Junk Items", {}};
    setting::Range delay_{*this, "delay", "Delay", 75.0, 125.0, 50.0, 200.0, 5.0};
    setting::Mode type_{*this, "type", "Type", {"Both", "Pots", "Soup"}};
};

}
