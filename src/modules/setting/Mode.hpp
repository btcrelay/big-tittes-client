#pragma once

#include "modules/setting/Base.hpp"

#include <span>
#include <vector>

namespace bigtittes::client::feature::setting {

class Mode final : public Base {
public:
    Mode(feature::Base& owner, std::string id, std::string name, std::vector<std::string_view> options,
         int fallback = 0);

    [[nodiscard]] int index() const;
    [[nodiscard]] std::string_view value() const;
    [[nodiscard]] std::span<const std::string_view> options() const;
    void set_index(int index);

private:
    void load() override;
    [[nodiscard]] bool enables(const std::vector<int>& modes) const override;
    [[nodiscard]] int normalize(int index) const;

    std::vector<std::string_view> options_;
    int fallback_;
    int index_;
};

}
