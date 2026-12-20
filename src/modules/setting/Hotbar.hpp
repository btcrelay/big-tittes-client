#pragma once

#include "modules/setting/Base.hpp"

#include <array>
#include <cstddef>
#include <mutex>
#include <string>
#include <vector>

namespace bigtittes::client::feature::setting {

// saved hotbar layouts, one picked item per slot; the selected layout is the one in use
class Hotbar final : public Base {
public:
    struct Rule {
        std::string name;
        // the item's aux value (a potion's kind), -1 for any
        int aux = -1;

        [[nodiscard]] bool empty() const {
            return name.empty();
        }
        bool operator==(const Rule&) const = default;
    };
    using Layout = std::array<Rule, 9>;

    Hotbar(feature::Base& owner, std::string id, std::string name);

    // menu side: the layouts are only changed from the menu, so reading them there needs no copy
    [[nodiscard]] const std::vector<Layout>& layouts() const {
        return layouts_;
    }
    [[nodiscard]] std::size_t selected() const {
        return selected_;
    }
    // the selected layout, every slot empty when there are none; safe from the game thread
    [[nodiscard]] Layout active() const;

    void add_layout();
    void remove_layout(std::size_t index);
    void select(std::size_t index);
    void set_rule(std::size_t layout, std::size_t slot, Rule rule);

private:
    void load() override;
    void save() const;

    mutable std::mutex mutex_;
    std::vector<Layout> layouts_;
    std::size_t selected_ = 0;
};

}
