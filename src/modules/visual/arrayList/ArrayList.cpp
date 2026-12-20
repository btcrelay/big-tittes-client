#include "modules/visual/arrayList/ArrayList.hpp"

#include "modules/Manager.hpp"

#include <algorithm>
#include <cctype>

namespace bigtittes::client::feature::impl::visual {

ArrayList::ArrayList() : Base("visual.arraylist", "Text GUI", Category::overlay) {
    default_enabled(true);
    describe("Shows your enabled modules on screen");
    color_.depends_on(color_mode_, {2});
    hidden_modules_.depends_on(hide_modules_);
    scale_.depends_on(rescale_);
    custom_text_.depends_on(add_custom_text_);
    custom_text_colored_.depends_on(add_custom_text_);
    custom_text_color_.depends_on(custom_text_colored_);
    sort_.describe("How the module list is ordered");
    color_mode_.describe("Module color: each module's own color\nMatch GUI color: uses your accent color\nCustom "
                         "color: uses the color below");
    click_disable_.describe("Click modules in text gui to toggle them");
    hide_modules_.describe("Allows you to blacklist certain modules from being shown");
    hidden_modules_.describe("Name of module to hide");
    rescale_.describe("Rescales text GUI");
    add_custom_text_.describe("Shows your own line of text above the module list");
    custom_text_.describe("Text shown above the module list");
    custom_text_colored_.describe("Uses its own color for the custom text instead of the GUI color");
    custom_text_color_.describe("Color of the custom text");
    color_.describe("Color of the module list");
    suffix_mode_.describe("Basic: short module info like the scaffold mode\nExtended: setting values like velocity or "
                          "cps\nNone: names only");
    background_.describe("Draws a dark background behind each module");
    scale_.describe("Size of the text gui");
    shadow_.describe("Renders shadowed text");
    animations_.describe("Use animations on text gui");
    watermark_.describe("Renders the client watermark");
}

bool ArrayList::hidden(std::string_view name) const {
    if (!hide_modules_.value()) {
        return false;
    }
    for (const auto& entry : hidden_modules_.entries()) {
        if (entry.enabled && entry.name.size() == name.size() &&
            std::equal(name.begin(), name.end(), entry.name.begin(), [](char a, char b) {
                return std::tolower(a) == std::tolower(b);
            })) {
            return true;
        }
    }
    return false;
}

std::string ArrayList::custom_text() const {
    return add_custom_text_.value() ? custom_text_.value() : std::string{};
}

std::string ArrayList::suffix_of(const Base& feature) const {
    switch (suffix_mode_.index()) {
    case 0:
        return feature.simple_suffix();
    case 1: {
        std::string detailed = feature.detailed_suffix();
        return detailed.empty() ? feature.simple_suffix() : detailed;
    }
    default:
        return {};
    }
}

const Registration<ArrayList> registration;

}
