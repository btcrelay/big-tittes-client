#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/List.hpp"
#include "modules/setting/Number.hpp"

#include <imgui.h>

#include <mutex>
#include <string>
#include <vector>

namespace bigtittes::client::feature::impl::visual {

class ItemESP final : public Base {
public:
    // one tag as the game thread last built it: a single item, or a group of them
    struct Shown {
        float position[3]{};
        float previous[3]{};
        // from the player to the first item in the tag
        float distance = 0.0F;
        std::vector<std::string> lines;
    };

    ItemESP();

    void render() override;

    [[nodiscard]] bool distance() const {
        return show_distance_.value();
    }
    [[nodiscard]] bool group_items() const {
        return group_items_.value();
    }
    [[nodiscard]] bool whitelist_only() const {
        return whitelist_only_.value();
    }
    [[nodiscard]] std::string allowed_items() const {
        return allowed_items_.enabled_names();
    }

    void publish(std::vector<Shown> shown);

private:
    void draw_tag(ImDrawList* draw, const Shown& tag) const;

    setting::Boolean show_distance_{*this, "distance", "Distance", false};
    setting::Boolean group_items_{*this, "group_items", "Group Items", false};
    setting::Boolean auto_scale_{*this, "auto_scale", "Auto Scale", true};
    setting::Number scale_{*this, "scale", "Scale", 1.0, 0.1, 1.5, 0.1};
    setting::Boolean whitelist_only_{*this, "whitelist_only", "Whitelist Only", false};
    setting::List allowed_items_{*this, "allowed_items", "Allowed Items", {}};

    mutable std::mutex mutex_;
    std::vector<Shown> shown_;
};

}
