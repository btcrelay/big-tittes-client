#pragma once

#include "modules/Base.hpp"

#include <string>

namespace bigtittes::rendering::ui::touch_buttons {

// a shown module gets an on-screen button on touch screens: tap toggles it, drag moves it
[[nodiscard]] bool is_shown(const client::feature::Base& feature);
void set_shown(const client::feature::Base& feature, bool shown);
// the button shows the module's icon by default; the name instead when this is set
[[nodiscard]] bool shows_name(const client::feature::Base& feature);
void set_shows_name(const client::feature::Base& feature, bool name);
// the module's icon in the atlas
[[nodiscard]] std::string icon_name(const client::feature::Base& feature);

void render();
// drops cached pins so they're re-read from the active profile
void forget();
// screen points; the overlay only takes touches that land on one of these (or the bubble, or an open menu)
[[nodiscard]] bool contains(float x, float y);

}
