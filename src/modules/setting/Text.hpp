#pragma once

#include "modules/setting/Base.hpp"

#include <string>

namespace bigtittes::client::feature::setting {

class Text final : public Base {
public:
    Text(feature::Base& owner, std::string id, std::string name, std::string fallback);

    [[nodiscard]] const std::string& value() const {
        return value_;
    }
    void set_value(std::string value);

private:
    void load() override;

    std::string fallback_;
    std::string value_;
};

}
