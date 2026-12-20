#pragma once

#include "modules/setting/Base.hpp"

#include <algorithm>

namespace bigtittes::client::feature::setting {

class List;

class Boolean final : public Base {
public:
    Boolean(feature::Base& owner, std::string id, std::string name, bool fallback);

    [[nodiscard]] bool value() const;
    void set_value(bool value);
    [[nodiscard]] List* compact_list() const {
        return compact_list_;
    }
    void set_compact_list(List& list);

private:
    void load() override;
    [[nodiscard]] bool enables(const std::vector<int>& modes) const override {
        return modes.empty() ? value_ : std::find(modes.begin(), modes.end(), value_ ? 1 : 0) != modes.end();
    }

    bool fallback_;
    bool value_;
    List* compact_list_ = nullptr;
};

}
