#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Color.hpp"
#include "modules/setting/List.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Number.hpp"
#include "modules/setting/Text.hpp"

#include <string>

namespace bigtittes::client::feature::impl::visual {

class ArrayList final : public Base {
public:
    ArrayList();

    [[nodiscard]] bool sort_alphabetically() const {
        return sort_.index() == 1;
    }
    enum class ColorMode {
        module,
        gui,
        custom,
    };

    [[nodiscard]] ColorMode color_mode() const {
        return static_cast<ColorMode>(color_mode_.index());
    }
    [[nodiscard]] const setting::Color::Value& color() const {
        return color_.value();
    }
    [[nodiscard]] bool shadow() const {
        return shadow_.value();
    }
    [[nodiscard]] bool animations() const {
        return animations_.value();
    }
    [[nodiscard]] bool watermark() const {
        return watermark_.value();
    }
    [[nodiscard]] bool background() const {
        return background_.value();
    }
    [[nodiscard]] float scale() const {
        return rescale_.value() ? static_cast<float>(scale_.value()) : 1.0F;
    }
    [[nodiscard]] bool click_disable() const {
        return click_disable_.value();
    }
    [[nodiscard]] bool hidden(std::string_view name) const;
    // empty when custom text is off
    [[nodiscard]] std::string custom_text() const;
    [[nodiscard]] bool custom_text_colored() const {
        return custom_text_colored_.value();
    }
    [[nodiscard]] const setting::Color::Value& custom_text_color() const {
        return custom_text_color_.value();
    }
    // the suffix a module shows in the list for the chosen suffix mode
    [[nodiscard]] std::string suffix_of(const Base& feature) const;

private:
    setting::Mode sort_{*this, "sort", "Sort", {"Length", "Alphabetical"}};
    setting::Mode color_mode_{*this, "color_mode", "Color Mode", {"Module color", "Match GUI color", "Custom color"}, 1};
    setting::Color color_{*this, "color", "Text GUI color", {206.0F / 255.0F, 7.0F / 255.0F, 7.0F / 255.0F, 1.0F}};
    setting::Mode suffix_mode_{*this, "suffix_mode", "Suffix mode", {"Basic", "Extended", "None"}, 1};
    setting::Boolean click_disable_{*this, "click_disable", "Click disable", true};
    setting::Boolean shadow_{*this, "shadow", "Shadow", true};
    setting::Boolean animations_{*this, "animations", "Animations", true};
    setting::Boolean watermark_{*this, "watermark", "Watermark", true};
    setting::Boolean background_{*this, "background", "Render background", true};
    setting::Boolean hide_modules_{*this, "hide_modules", "Hide modules", false};
    setting::List hidden_modules_{*this, "hidden_modules", "Hidden Modules", {"ESP", "NameTags", "StorageESP"}};
    setting::Boolean rescale_{*this, "rescale", "Rescale", true};
    setting::Number scale_{*this, "scale", "Scale", 1.1, 0.1, 2.0, 0.1};
    setting::Boolean add_custom_text_{*this, "add_custom_text", "Add custom text", false};
    setting::Text custom_text_{*this, "custom_text", "Custom text", ""};
    setting::Boolean custom_text_colored_{*this, "custom_text_colored", "Set custom text color", false};
    setting::Color custom_text_color_{
        *this, "custom_text_color", "Color of custom text", {206.0F / 255.0F, 7.0F / 255.0F, 7.0F / 255.0F, 1.0F}};
};

}
