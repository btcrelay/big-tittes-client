#pragma once

#include "modules/setting/Base.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace bigtittes::client::feature::setting {

class List final : public Base {
public:
    struct Entry {
        std::string name;
        bool enabled = true;
    };

    List(feature::Base& owner, std::string id, std::string name, std::vector<std::string> fallback);

    [[nodiscard]] const std::vector<Entry>& entries() const {
        return entries_;
    }
    [[nodiscard]] std::string enabled_names() const;
    [[nodiscard]] bool compact() const {
        return compact_;
    }
    void set_compact(bool compact) {
        compact_ = compact;
    }
    [[nodiscard]] std::string display_title() const;
    [[nodiscard]] bool blocked() const;
    void add(std::string_view name);
    void remove(std::size_t index);
    void toggle(std::size_t index);

private:
    void load() override;
    void save() const;

    std::vector<std::string> fallback_;
    std::vector<Entry> entries_;
    bool compact_ = false;
};

}
