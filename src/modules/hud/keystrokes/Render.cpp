#include "rendering/ui/hud/Elements.hpp"

#include "modules/Manager.hpp"
#include "modules/hud/keystrokes/Keystrokes.hpp"
#include "engine/sdk/actor/Status.hpp"
#include "engine/sdk/actor/MoveInput.hpp"
#include "rendering/ui/Canvas.hpp"
#include "rendering/ui/Theme.hpp"
#include "rendering/ui/hud/Frame.hpp"
#include "platform/Input.hpp"

#include <array>
#include <string>

namespace bigtittes::rendering::ui::hud {
namespace {

using client::feature::impl::overlay::Keystrokes;

using Key = platform::input::Action;

struct KeyView {
    float pressed = 0.0F;
};

constexpr std::array<Key, 7> kKeys{Key::forward, Key::left, Key::back, Key::right, Key::jump, Key::attack, Key::use};
std::array<KeyView, 8> keys{};

KeyView& view(Key key) {
    return keys[static_cast<std::size_t>(key)];
}

std::string key_name(Key key) {
    return platform::input::label(key);
}

// what the game itself sees, so the touch joystick (direction only, no key bits) lights the keys too
bool game_held(Key key, const engine::sdk::actor::Status& status) {
    constexpr float kDeadZone = 0.3F;
    switch (key) {
    case Key::forward:
        return (status.move_bits & engine::sdk::actor::move_forward) != 0 || status.move[1] > kDeadZone;
    case Key::back:
        return (status.move_bits & engine::sdk::actor::move_back) != 0 || status.move[1] < -kDeadZone;
    case Key::left:
        return (status.move_bits & engine::sdk::actor::move_left) != 0 || status.move[0] > kDeadZone;
    case Key::right:
        return (status.move_bits & engine::sdk::actor::move_right) != 0 || status.move[0] < -kDeadZone;
    case Key::jump:
        return (status.move_bits & engine::sdk::actor::move_jump) != 0;
    default:
        return false;
    }
}

void animate() {
    const auto status = engine::sdk::actor::local_status();
    for (const Key key : kKeys) {
        const bool pressed = platform::input::held(key) || (status.valid && game_held(key, status));
        view(key).pressed = canvas::approach(view(key).pressed, pressed ? 1.0F : 0.0F, 0.1F);
    }
}

ImU32 background_color(Key key) {
    return theme::lerp(IM_COL32(20, 20, 20, 180), IM_COL32(255, 255, 255, 255), view(key).pressed);
}

ImU32 text_color(Key key) {
    return theme::lerp(IM_COL32(255, 255, 255, 255), IM_COL32(20, 20, 20, 255), view(key).pressed);
}

void draw_key(const Frame& frame, Key key, float x, float y, float width, float height, const char* icon,
              std::string_view label) {
    const ImVec2 min = frame.at(x, y - 0.5F);
    const ImVec2 max = frame.at(x + width, y + height);
    frame.draw->AddRectFilled(min, max, background_color(key), canvas::u(3.0F));
    if (view(key).pressed > 0.0F) {
        frame.draw->AddRect(min, max, theme::rgb(54, 53, 54, static_cast<int>(255.0F * view(key).pressed)),
                            canvas::u(3.0F), 0, canvas::u(1.0F));
    }
    if (key == Key::jump) {
        rect(frame, x + width * 0.5F - 15.0F, y + height * 0.5F - 0.75F, 30.0F, 1.5F, text_color(key));
        return;
    }
    if (icon != nullptr) {
        const ImVec2 size = canvas::image_size(icon, 6.0F, 6.0F);
        canvas::image(frame.draw, icon,
                      {min.x + (max.x - min.x - size.x) * 0.5F, min.y + (max.y - min.y - size.y) * 0.5F}, 6.0F, 6.0F,
                      text_color(key));
        return;
    }
    hud::text(frame, 0.9F, x + (width - text_width(0.9F, label)) * 0.5F, y + (height - text_height(0.9F)) * 0.5F,
              text_color(key), label);
}

void draw_cps(const Frame& frame, float x, float y, float width) {
    const std::string left = std::to_string(platform::input::clicks_per_second(platform::input::Action::attack));
    const std::string right = std::to_string(platform::input::clicks_per_second(platform::input::Action::use));
    const ImU32 color = IM_COL32(209, 209, 209, 255);
    if (!frame.background) {
        frame.draw->AddRectFilled(frame.at(x, y + 2.0F), frame.at(x + width, y + 14.0F), IM_COL32(20, 20, 20, 180),
                                  canvas::u(3.0F));
    }
    rect(frame, x + width * 0.5F, y + 4.0F, 1.0F, 9.0F, color);
    hud::text(frame, 1.0F, x + 5.0F, y + 3.0F, color, left);
    hud::text(frame, 1.0F, x + width - text_width(1.0F, right) - 5.0F, y + 3.0F, color, right);
}

void draw_cps_only(const Frame& frame, const Keystrokes& self) {
    const std::string left = std::to_string(platform::input::clicks_per_second(platform::input::Action::attack));
    const ImU32 color = IM_COL32(209, 209, 209, 255);
    const float label_x = 11.0F;
    if (self.background()) {
        rect(frame, 0.0F, 0.0F, 10.0F + text_width(1.0F, "CPS") + 1.5F + 8.0F, 12.0F, IM_COL32(0, 0, 0, 100));
        hud::text(frame, 1.0F, label_x - text_width(1.0F, left), 2.0F, color, left);
        hud::text(frame, 1.0F, label_x + 1.5F, 2.0F, color, "CPS");
    } else {
        shadow_text(frame, 1.0F, label_x - text_width(1.0F, left), 2.0F, color, IM_COL32(0, 0, 0, 150), left);
        shadow_text(frame, 1.0F, label_x + 1.5F, 2.0F, color, IM_COL32(0, 0, 0, 150), "CPS");
    }
}

}

void render_keystrokes() {
    auto* self = client::feature::Manager::instance().find<Keystrokes>();
    if (self == nullptr || !self->is_enabled()) {
        return;
    }
    animate();
    if (self->show_cps_only()) {
        const Frame frame = begin(*self, 75.0F, 20.0F, {4.0F, 255.0F}, false);
        draw_cps_only(frame, *self);
        return;
    }
    const bool icons = self->mouse_icons();
    const bool arrows = self->arrows();
    const float width = icons ? 102.0F : 54.0F;
    const float height = (icons ? 40.0F : 72.0F) + (self->show_spacebar() ? 14.0F : 0.0F);
    const Frame frame = begin(*self, width, height, {4.0F, 255.0F}, self->background());

    const float keys_y = icons ? 4.0F : 2.0F;
    float mouse_x = icons ? 61.0F : 0.0F;
    float mouse_y = icons ? keys_y - 6.0F : keys_y + 40.0F;
    draw_key(frame, Key::forward, 19.0F, keys_y - 2.0F, 17.0F, 17.0F, arrows ? "up" : nullptr, key_name(Key::forward));
    draw_key(frame, Key::left, 0.0F, keys_y + 19.0F, 17.0F, 17.0F, arrows ? "left" : nullptr, key_name(Key::left));
    draw_key(frame, Key::back, 19.0F, keys_y + 19.0F, 17.0F, 17.0F, arrows ? "down" : nullptr, key_name(Key::back));
    draw_key(frame, Key::right, 38.0F, keys_y + 19.0F, 17.0F, 17.0F, arrows ? "right" : nullptr, key_name(Key::right));
    if (self->show_spacebar()) {
        draw_key(frame, Key::jump, 0.0F, keys_y + 39.5F, 55.25F, 11.0F, nullptr, "");
        mouse_y += 14.0F;
    }
    if (icons) {
        image(frame, "lmb", mouse_x - 2.0F + 0.5F, mouse_y + 0.5F, 24.0F, 24.0F, IM_COL32(0, 0, 0, 150));
        image(frame, "lmb", mouse_x - 2.0F, mouse_y, 24.0F, 24.0F, background_color(Key::attack));
        image(frame, "rmb", mouse_x + 18.0F + 0.5F, mouse_y + 0.5F, 24.0F, 24.0F, IM_COL32(0, 0, 0, 150));
        image(frame, "rmb", mouse_x + 18.0F, mouse_y, 24.0F, 24.0F, background_color(Key::use));
        image(frame, "mmb", mouse_x + 19.5F, mouse_y + 7.0F, 2.0F, 6.9F, IM_COL32(225, 225, 225, 255));
        draw_cps(frame, mouse_x, mouse_y + 22.0F, 40.0F);
    } else {
        draw_key(frame, Key::attack, mouse_x, mouse_y, 26.35F, 16.0F, nullptr, "LMB");
        draw_key(frame, Key::use, mouse_x + 28.35F, mouse_y, 26.35F, 16.0F, nullptr, "RMB");
        draw_cps(frame, mouse_x, mouse_y + 17.0F, 55.0F);
    }
}

}
