#include "rendering/ui/hud/Elements.hpp"

#include "modules/Manager.hpp"
#include "modules/hud/clock/Clock.hpp"
#include "platform/Time.hpp"
#include "rendering/ui/Theme.hpp"
#include "rendering/ui/hud/Frame.hpp"

#include <cmath>
#include <ctime>
#include <string>

namespace bigtittes::rendering::ui::hud {
namespace {

using client::feature::impl::overlay::Clock;

constexpr float kPi = 3.14159265F;
constexpr const char* kWeekdays[]{"sun", "mon", "tue", "wed", "thu", "fri", "sat"};

struct Now {
    int hour = 0;
    int minute = 0;
    int day = 0;
    int month = 0;
    int weekday = 0;
};

Now now() {
    const std::tm local = platform::time::local(std::time(nullptr));
    return {local.tm_hour, local.tm_min, local.tm_mday, local.tm_mon + 1, local.tm_wday};
}

std::string two_digits(int value) {
    return (value < 10 ? "0" : "") + std::to_string(value);
}

std::string hour_text(const Clock& self, const Now& time) {
    int hour = time.hour;
    if (!self.use_24_hour()) {
        if (hour > 12) {
            hour -= 12;
        } else if (hour == 0) {
            hour = 12;
        }
    }
    return two_digits(hour);
}

std::string date_text(const Now& time, bool spaced) {
    const std::string separator = spaced ? " / " : "/";
    return two_digits(time.day) + separator + two_digits(time.month);
}

void render_analog(const Clock& self, const Frame& frame, const Now& time) {
    const float width = 70.0F;
    const float height = 65.0F;
    const float center_x = width * 0.5F;
    const float center_y = height * 0.5F;
    for (int tick = 0; tick < 24; ++tick) {
        if ((tick >= 8 && tick <= 10) || (tick >= 14 && tick <= 16) || (tick >= 20 && tick <= 22)) {
            continue;
        }
        const float angle = static_cast<float>(tick * 15) * kPi / 180.0F - kPi * 0.5F;
        rect(frame, std::cos(angle) * 25.0F + center_x - 1.0F, std::sin(angle) * 25.0F + center_y, 0.5F, 1.0F,
             IM_COL32_WHITE);
    }
    const std::string hour = hour_text(self, time);
    const std::string minute = two_digits(time.minute);
    const float degrees = static_cast<float>(std::stoi(hour) * 30) + static_cast<float>(time.minute) / 2.0F;
    const float angle = degrees * kPi / 180.0F - kPi * 0.5F;
    const int hand_start = frame.draw->VtxBuffer.Size;
    line(frame, center_x, center_y, std::cos(angle) * 26.0F + center_x, std::sin(angle) * 26.0F + center_y,
         theme::accent().start, 1.8F);
    theme::shade_accent(frame.draw, hand_start, frame.min.x, frame.min.x + frame.width);

    hud::text(frame, 2.8F, 28.0F - text_width(2.8F, hour), 5.0F, IM_COL32_WHITE, hour);
    hud::text(frame, 2.8F, width - text_width(2.8F, minute) - 5.0F, height - text_height(2.8F) - 8.0F, IM_COL32_WHITE,
              minute);
    const std::string weekday = kWeekdays[time.weekday];
    const std::string date = date_text(time, false);
    hud::text(frame, 0.85F, 10.0F, height - text_height(0.85F) - 16.0F, IM_COL32_WHITE, weekday);
    hud::text(frame, 0.85F, 10.0F, height - text_height(0.85F) - 8.0F, IM_COL32_WHITE, date);
    if (!self.use_24_hour()) {
        const std::string meridiem = time.hour >= 12 ? "pm" : "am";
        hud::text(frame, 0.85F, width - text_width(0.85F, meridiem) - 5.0F, 5.0F, IM_COL32_WHITE, meridiem);
    }
}

void render_digital(const Clock& self, const Frame& frame, const Now& time, float width) {
    const std::string hour = hour_text(self, time);
    const std::string minute = two_digits(time.minute);
    hud::text(frame, 3.0F, 30.0F - text_width(3.0F, hour), 2.0F, IM_COL32_WHITE, hour);
    rect(frame, 34.0F, 9.0F, 2.0F, 2.0F, IM_COL32_WHITE);
    rect(frame, 34.0F, 17.0F, 2.0F, 2.0F, IM_COL32_WHITE);
    hud::text(frame, 3.0F, 39.0F, 2.0F, IM_COL32_WHITE, minute);
    if (!self.use_24_hour()) {
        hud::text(frame, 1.0F, 39.0F + text_width(3.0F, minute), 18.0F, IM_COL32_WHITE, time.hour >= 12 ? "pm" : "am");
    }
    if (self.show_date()) {
        const std::string date = date_text(time, true);
        const std::string weekday = kWeekdays[time.weekday];
        const float x = width - text_width(1.0F, date) - 6.0F;
        hud::text(frame, 1.0F, x, 7.0F, IM_COL32_WHITE, date);
        hud::text(frame, 1.0F, x + text_width(1.0F, date) - text_width(1.0F, weekday), 15.0F, IM_COL32_WHITE, weekday);
    }
}

}

void render_clock() {
    auto* self = client::feature::Manager::instance().find<Clock>();
    if (self == nullptr || !self->is_enabled()) {
        return;
    }
    float width = 70.0F;
    float height = 65.0F;
    if (self->digital()) {
        width += self->show_date() ? 24.0F : 0.0F;
        width += self->use_24_hour() ? 0.0F : 12.0F;
        height = 32.0F;
    }
    const Frame frame = begin(*self, width, height, {4.0F, 65.0F}, self->background());
    const Now time = now();
    if (self->digital()) {
        render_digital(*self, frame, time, width);
    } else {
        render_analog(*self, frame, time);
    }
}

}
