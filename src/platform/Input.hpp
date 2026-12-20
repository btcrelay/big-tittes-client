#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace bigtittes::platform::input {

enum class Action : std::uint8_t {
    forward,
    back,
    left,
    right,
    jump,
    sneak,
    attack,
    use,
    tab,
};

void start();
void stop();

// what the player physically holds, ignoring input BigTittes synthesized
[[nodiscard]] bool held(Action action);
// a touch control the game itself reports as held (ios on-screen buttons); folded into held()
void set_touch_held(Action action, bool pressed);
// a real press of an on-screen attack/use control: counts as a click and holds it until set_touch_held clears it
void note_touch_press(Action action);
// physical or synthesized, what the game itself sees as down
[[nodiscard]] bool down(Action action);
// presses or releases an action as if the player did it
void send(Action action, bool pressed);
// presses send() left for the game thread to perform, cleared on read; 0 where the OS delivers input itself
[[nodiscard]] int take_queued_presses(Action action);
// backs out of the current game screen (escape on desktop)
void close_screen();
// taps the hotbar key for slot 0..8 so the game switches itself; false where keys can't be sent
bool press_hotbar(int slot);
// true once per physical tab press since the last call (latched, so a late reader still sees it); false without a
// keyboard
[[nodiscard]] bool take_tab_press();
// the game window saw tab go down (fed from the window procedure)
void note_tab_press();
// a key going down or up as the game window saw it, by scan code; held() falls back on these when the OS key state
// goes quiet (wine stops reporting it while a game screen has focus)
void note_key(unsigned scan_code, bool down);
// while captured the mouse wheel / touchpad scroll stays away from the game and piles up for take_wheel()
void capture_wheel(bool captured);
[[nodiscard]] bool wheel_captured();
// scroll in notches (120 units each), positive away from the user
void note_wheel(float notches);
[[nodiscard]] float take_wheel();
// the window lost focus: every noted key counts as released
void release_noted_keys();
// erases characters before the caret and types text as real key input, so text boxes update like the user typed it
bool type_text(int erase, std::string_view text);
[[nodiscard]] std::string label(Action action);
// attack/use presses in the last second, synthesized ones included
[[nodiscard]] int clicks_per_second(Action action);

}
