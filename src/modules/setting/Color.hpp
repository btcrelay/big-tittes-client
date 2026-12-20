#pragma once

#include "modules/setting/Base.hpp"

#include <array>

namespace bigtittes::client::feature::setting {

class Color final : public Base {
public:
    using Value = std::array<float, 4>;

    Color(feature::Base& owner, std::string id, std::string name, Value fallback);

    [[nodiscard]] const Value& value() const;
    void set_value(Value value);

private:
    void load() override;

    Value fallback_;
    Value value_;
};

}
