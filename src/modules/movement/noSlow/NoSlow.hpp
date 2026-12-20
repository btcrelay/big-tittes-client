#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"

namespace bigtittes::client::feature::impl::movement {

class NoSlow final : public Base {
public:
    NoSlow();

    [[nodiscard]] bool items() const {
        return items_.value();
    }
    [[nodiscard]] bool blocks() const {
        return blocks_.value();
    }

private:
    setting::Boolean items_{*this, "items", "Items", true};
    setting::Boolean blocks_{*this, "blocks", "Blocks", true};
};

}
