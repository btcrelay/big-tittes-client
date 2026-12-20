#pragma once

#include "modules/setting/Base.hpp"

namespace bigtittes::client::feature::setting {

class Range final : public Base {
public:
    Range(feature::Base& owner, std::string id, std::string name, double fallback_low, double fallback_high,
          double minimum, double maximum, double step = 0.1);

    [[nodiscard]] double low() const;
    [[nodiscard]] double high() const;
    [[nodiscard]] double minimum() const;
    [[nodiscard]] double maximum() const;
    [[nodiscard]] double step() const;
    [[nodiscard]] double random() const;
    // "low-high" for a module suffix
    [[nodiscard]] std::string display() const;
    void set_values(double low, double high);

private:
    void load() override;
    [[nodiscard]] double normalize(double value) const;

    double fallback_low_;
    double fallback_high_;
    double low_;
    double high_;
    double minimum_;
    double maximum_;
    double step_;
};

}
