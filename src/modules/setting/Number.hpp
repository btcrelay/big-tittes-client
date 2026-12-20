#pragma once

#include "modules/setting/Base.hpp"

namespace bigtittes::client::feature::setting {

[[nodiscard]] std::string display_number(double value, double step);

class Number final : public Base {
public:
    Number(feature::Base& owner, std::string id, std::string name, double fallback, double minimum, double maximum,
           double step = 0.1, std::string suffix = {});

    [[nodiscard]] double value() const;
    [[nodiscard]] double minimum() const;
    [[nodiscard]] double maximum() const;
    [[nodiscard]] double step() const;
    [[nodiscard]] std::string_view suffix() const {
        return suffix_;
    }
    // the value for a module suffix: step precision, trailing zeros dropped, no unit
    [[nodiscard]] std::string display() const;
    void set_value(double value);

private:
    void load() override;
    [[nodiscard]] double normalize(double value) const;

    double fallback_;
    double value_;
    double minimum_;
    double maximum_;
    double step_;
    std::string suffix_;
};

}
