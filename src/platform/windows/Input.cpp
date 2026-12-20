#include "platform/Input.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <array>
#include <vector>
#include <atomic>
#include <chrono>
#include <deque>
#include <mutex>
#include <thread>

namespace bigtittes::platform::input {
namespace {

// scan codes so AZERTY/QWERTZ layouts map to the same physical keys the game uses, by Action; the mouse buttons
// have none
constexpr std::array<unsigned, 9> kScanCodes{0x11, 0x1F, 0x1E, 0x20, 0x39, 0x2A, 0, 0, 0x0F};

std::array<std::atomic_bool, 9> noted{};
std::atomic_bool running = false;
std::atomic_bool attack_down = false;
std::atomic_bool use_down = false;
std::atomic<DWORD> hook_thread_id = 0;
std::atomic_bool tab_pressed = false;
std::thread mouse_thread;
std::mutex clicks_mutex;
std::array<std::deque<long long>, 2> clicks;

long long now_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

bool is_mouse(Action action) {
    return action == Action::attack || action == Action::use;
}

int virtual_key(Action action) {
    if (action == Action::attack) {
        return VK_LBUTTON;
    }
    if (action == Action::use) {
        return VK_RBUTTON;
    }
    return static_cast<int>(MapVirtualKeyA(kScanCodes[static_cast<std::size_t>(action)], MAPVK_VSC_TO_VK));
}

LRESULT CALLBACK mouse_proc(int code, WPARAM message, LPARAM data) {
    if (code == HC_ACTION) {
        const auto* info = reinterpret_cast<const MSLLHOOKSTRUCT*>(data);
        if (message == WM_LBUTTONDOWN || message == WM_RBUTTONDOWN) {
            std::lock_guard lock(clicks_mutex);
            clicks[message == WM_RBUTTONDOWN ? 1 : 0].push_back(now_ms() + 1000);
        }
        if ((info->flags & LLMHF_INJECTED) == 0) {
            if (message == WM_LBUTTONDOWN || message == WM_LBUTTONUP) {
                attack_down = message == WM_LBUTTONDOWN;
            } else if (message == WM_RBUTTONDOWN || message == WM_RBUTTONUP) {
                use_down = message == WM_RBUTTONDOWN;
            }
        }
    }
    return CallNextHookEx(nullptr, code, message, data);
}

void run_mouse_hook() {
    hook_thread_id = GetCurrentThreadId();
    HHOOK hook = SetWindowsHookExW(WH_MOUSE_LL, mouse_proc, GetModuleHandleW(nullptr), 0);
    MSG message{};
    while (running && GetMessageW(&message, nullptr, 0, 0) > 0) {
    }
    if (hook != nullptr) {
        UnhookWindowsHookEx(hook);
    }
}

}

void start() {
    if (running.exchange(true)) {
        return;
    }
    mouse_thread = std::thread(run_mouse_hook);
}

void stop() {
    if (!running.exchange(false)) {
        return;
    }
    if (const DWORD id = hook_thread_id.load()) {
        PostThreadMessageW(id, WM_QUIT, 0, 0);
    }
    if (mouse_thread.joinable()) {
        mouse_thread.join();
    }
}

bool held(Action action) {
    if (action == Action::attack) {
        return attack_down.load();
    }
    if (action == Action::use) {
        return use_down.load();
    }
    const int key = virtual_key(action);
    return (key != 0 && (GetAsyncKeyState(key) & 0x8000) != 0) || noted[static_cast<std::size_t>(action)].load();
}

bool down(Action action) {
    const int key = virtual_key(action);
    return key != 0 && (GetAsyncKeyState(key) & 0x8000) != 0;
}

void send(Action action, bool pressed) {
    INPUT input{};
    if (is_mouse(action)) {
        input.type = INPUT_MOUSE;
        const bool right = action == Action::use;
        input.mi.dwFlags = right ? (pressed ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP)
                                 : (pressed ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP);
    } else {
        input.type = INPUT_KEYBOARD;
        input.ki.wScan = static_cast<WORD>(kScanCodes[static_cast<std::size_t>(action)]);
        input.ki.dwFlags = KEYEVENTF_SCANCODE | (pressed ? 0 : KEYEVENTF_KEYUP);
    }
    SendInput(1, &input, sizeof(input));
}

void set_touch_held(Action, bool) {
}

void note_touch_press(Action) {
}

int take_queued_presses(Action) {
    return 0;
}

bool type_text(int erase, std::string_view text) {
    std::vector<INPUT> inputs;
    const auto key = [&inputs](WORD virtual_key, WORD unicode) {
        INPUT input{};
        input.type = INPUT_KEYBOARD;
        input.ki.wVk = virtual_key;
        input.ki.wScan = unicode;
        input.ki.dwFlags = unicode != 0 ? KEYEVENTF_UNICODE : 0;
        inputs.push_back(input);
        input.ki.dwFlags |= KEYEVENTF_KEYUP;
        inputs.push_back(input);
    };
    for (int index = 0; index < erase; ++index) {
        key(VK_BACK, 0);
    }
    // command text is ascii, one utf-16 unit per byte
    for (const char c : text) {
        key(0, static_cast<WORD>(static_cast<unsigned char>(c)));
    }
    return inputs.empty() || SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT)) == inputs.size();
}

namespace {

std::atomic_bool wheel_capture = false;
std::atomic<float> wheel_notches = 0.0F;

}

void capture_wheel(bool captured) {
    wheel_capture = captured;
    if (!captured) {
        wheel_notches = 0.0F;
    }
}

bool wheel_captured() {
    return wheel_capture.load();
}

void note_wheel(float notches) {
    float current = wheel_notches.load();
    while (!wheel_notches.compare_exchange_weak(current, current + notches)) {
    }
}

float take_wheel() {
    return wheel_notches.exchange(0.0F);
}

void note_tab_press() {
    tab_pressed = true;
}

void note_key(unsigned scan_code, bool down) {
    for (std::size_t index = 0; index < kScanCodes.size(); ++index) {
        if (kScanCodes[index] != 0 && kScanCodes[index] == scan_code) {
            noted[index] = down;
        }
    }
}

void release_noted_keys() {
    for (auto& key : noted) {
        key = false;
    }
}

// polled every game frame: the chat box eats tab before the window procedure or a key hook sees it reliably
bool take_tab_press() {
    static bool was_down = false;
    const bool down = (GetAsyncKeyState(VK_TAB) & 0x8000) != 0;
    const bool pressed = down && !was_down;
    was_down = down;
    return tab_pressed.exchange(false) || pressed;
}

bool press_hotbar(int slot) {
    if (slot < 0 || slot > 8) {
        return false;
    }
    // scan codes 0x02..0x0A are the 1..9 row
    std::array<INPUT, 2> inputs{};
    inputs[0].type = INPUT_KEYBOARD;
    inputs[0].ki.wScan = static_cast<WORD>(0x02 + slot);
    inputs[0].ki.dwFlags = KEYEVENTF_SCANCODE;
    inputs[1] = inputs[0];
    inputs[1].ki.dwFlags = KEYEVENTF_SCANCODE | KEYEVENTF_KEYUP;
    return SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT)) == inputs.size();
}

void close_screen() {
    std::array<INPUT, 2> inputs{};
    inputs[0].type = INPUT_KEYBOARD;
    inputs[0].ki.wVk = VK_ESCAPE;
    inputs[1] = inputs[0];
    inputs[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
}

std::string label(Action action) {
    if (action == Action::attack) {
        return "LMB";
    }
    if (action == Action::use) {
        return "RMB";
    }
    char name[32]{};
    const LONG param = static_cast<LONG>(kScanCodes[static_cast<std::size_t>(action)] << 16);
    return GetKeyNameTextA(param, name, sizeof(name)) > 0 ? std::string(name) : std::string("?");
}

int clicks_per_second(Action action) {
    std::lock_guard lock(clicks_mutex);
    auto& queue = clicks[action == Action::use ? 1 : 0];
    const long long now = now_ms();
    while (!queue.empty() && queue.front() < now) {
        queue.pop_front();
    }
    return static_cast<int>(queue.size());
}

}
