#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/List.hpp"
#include "modules/setting/Number.hpp"

#include <mutex>
#include <string>
#include <vector>

namespace bigtittes::client::feature::impl::misc {

class MurderFinder final : public Base {
public:
    MurderFinder();

    void render() override;

    [[nodiscard]] bool callout() const {
        return callout_.value();
    }
    [[nodiscard]] double delay() const {
        return delay_.value();
    }
    [[nodiscard]] const setting::List& messages() const {
        return messages_;
    }
    [[nodiscard]] std::string murderer_items() const {
        return murderer_items_.enabled_names();
    }

    // the hook hands over the suspects that are in the world right now
    void publish(std::vector<std::string> names);

protected:
    void on_disable() override;

private:
    setting::Boolean callout_{*this, "callout", "Callout", false};
    setting::Number delay_{*this, "delay", "Delay", 3100.0, 0.0, 5000.0, 1.0, "ms"};
    setting::List messages_{*this, "murder_messages", "Messages", {"%s is the murderer!", "i saw that %s!"}};
    setting::List murderer_items_{*this,
                                  "murderer_items",
                                  "Murderer Items",
                                  {"swords", "shovels", "axes", "pickaxes", "feather", "golden_carrot", "name_tag",
                                   "carrot_on_a_stick", "blaze_rod", "redstone_torch", "torch", "bone"}};

    mutable std::mutex mutex_;
    std::vector<std::string> names_;
};

}
