#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/List.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Number.hpp"

#include <string_view>

namespace bigtittes::client::feature::impl::misc {

class Nuker final : public Base {
public:
    Nuker();

    [[nodiscard]] float range() const {
        return static_cast<float>(range_.value());
    }
    [[nodiscard]] bool flatten() const {
        return flatten_.value();
    }
    [[nodiscard]] bool silent() const {
        return silent_.value();
    }
    // block name without "minecraft:"
    [[nodiscard]] bool wanted(std::string_view block) const;

protected:
    void on_disable() override;

private:
    setting::Mode filter_{*this, "filter", "Filter", {"All", "Whitelist"}};
    setting::List blocks_{*this, "blocks", "Blocks", {"diamond_ore", "deepslate_diamond_ore", "ancient_debris"}};
    setting::Number range_{*this, "range", "Range", 4.5, 1.0, 4.5, 0.5};
    setting::Boolean flatten_{*this, "flatten", "Flatten", false};
    setting::Boolean silent_{*this, "silent", "Silent", true};
};

}
