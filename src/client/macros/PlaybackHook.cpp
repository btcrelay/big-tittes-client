#include "engine/hook/Manager.hpp"

#include "client/macros/Macros.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/network/Chat.hpp"
#include "platform/Input.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <memory>
#include <random>
#include <string>

namespace bigtittes::engine::hook::impl::macros {
namespace {

using client::macros::Kind;
using client::macros::Macro;
using Clock = std::chrono::steady_clock;
using platform::input::Action;

constexpr auto kTick = std::chrono::milliseconds(50);
using sdk::actor::kHotbarSlots;

std::string lower(std::string_view text) {
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

// the typed name can be the item id ("minecraft:fishing_rod"), its short id or how it reads on screen ("fishing rod")
bool names_item(std::string_view wanted, const std::string& item) {
    const std::string target = lower(wanted);
    std::string id = lower(item);
    if (id == target) {
        return true;
    }
    if (const std::size_t colon = id.find(':'); colon != std::string::npos) {
        id.erase(0, colon + 1);
    }
    if (id == target) {
        return true;
    }
    std::replace(id.begin(), id.end(), '_', ' ');
    return id == target;
}

int find_hotbar_slot(sdk::Actor player, std::string_view name) {
    for (int slot = 0; slot < kHotbarSlots; ++slot) {
        sdk::actor::HeldItem item;
        if (sdk::actor::hotbar_item(player, slot, item) && !item.name.empty() && names_item(name, item.name)) {
            return slot;
        }
    }
    return -1;
}

double roll(double low, double high) {
    static std::mt19937 engine{std::random_device{}()};
    if (high <= low) {
        return low;
    }
    return std::uniform_real_distribution<double>(low, high)(engine);
}

class Item;

class Step {
public:
    virtual ~Step() = default;
    virtual void tick(sdk::Actor player) = 0;
    virtual void cancel() {
    }
    virtual void inherit(const Step&) {
    }
    // the item step carries a slot the next one inherits; everything else returns null, no RTTI needed
    [[nodiscard]] virtual const Item* as_item() const {
        return nullptr;
    }
    [[nodiscard]] bool finished() const {
        return finished_;
    }

protected:
    bool finished_ = false;
};

class Command final : public Step {
public:
    explicit Command(std::string text) : text_(std::move(text)) {
    }

    void tick(sdk::Actor) override {
        sdk::network::send_chat(text_);
        finished_ = true;
    }

private:
    std::string text_;
};

// select the item, click use (twice with double click), wait the delay, then go back to the slot you came from
class Item final : public Step {
public:
    explicit Item(Macro macro) : macro_(std::move(macro)) {
    }

    void cancel() override {
        finished_ = true;
    }

    [[nodiscard]] const Item* as_item() const override {
        return this;
    }

    void inherit(const Step& previous) override {
        if (const Item* item = previous.as_item()) {
            original_slot_ = item->original_slot_;
        }
    }

    void tick(sdk::Actor player) override {
        if (original_slot_ == -1) {
            const int slot = find_hotbar_slot(player, macro_.name);
            if (slot == -1) {
                finished_ = true;
                return;
            }
            original_slot_ = sdk::actor::selected_slot(player);
            sdk::actor::select_slot(player, slot);
            timer_ = Clock::now();
            // already holding use: the game is using the item, so skip straight past the click
            if (platform::input::held(Action::use)) {
                phase_ = 2;
            }
        }
        switch (phase_) {
        case 0:
            platform::input::send(Action::use, true);
            ++phase_;
            break;
        case 1:
            platform::input::send(Action::use, false);
            timer_ = Clock::now();
            ++phase_;
            break;
        case 2:
            if (macro_.double_click && !second_click_) {
                if (elapsed() < roll(macro_.double_click_low, macro_.double_click_high)) {
                    break;
                }
                second_click_ = true;
                phase_ = 0;
                break;
            }
            ++phase_;
            break;
        case 3:
            if (elapsed() >= roll(macro_.delay_low, macro_.delay_high) - 2.0) {
                ++phase_;
            }
            break;
        default:
            // a direct select moves the hand but leaves the hud highlight on the macro's slot, the game's own key
            // doesn't
            if (!platform::input::press_hotbar(original_slot_)) {
                sdk::actor::select_slot(player, original_slot_);
            }
            finished_ = true;
            break;
        }
    }

private:
    [[nodiscard]] double elapsed() const {
        return std::chrono::duration<double, std::milli>(Clock::now() - timer_).count();
    }

    Macro macro_;
    int phase_ = 0;
    int original_slot_ = -1;
    bool second_click_ = false;
    Clock::time_point timer_{};
};

std::unique_ptr<Step> active;
Clock::time_point ticked_at{};

std::unique_ptr<Step> create(sdk::Actor player, const Macro& macro) {
    if (client::macros::kind_of(macro.name) == Kind::command) {
        return std::make_unique<Command>(macro.name);
    }
    if (find_hotbar_slot(player, macro.name) == -1) {
        return nullptr;
    }
    return std::make_unique<Item>(macro);
}

void start(sdk::Actor player, int bind) {
    for (const Macro& macro : client::macros::list()) {
        if (macro.bind != bind) {
            continue;
        }
        auto next = create(player, macro);
        if (next == nullptr) {
            continue;
        }
        if (active != nullptr) {
            active->cancel();
            next->inherit(*active);
        }
        active = std::move(next);
        return;
    }
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player = sdk::as_actor(local_player_ref);
    if (const auto bind = client::macros::take_trigger()) {
        start(player, *bind);
    }
    const auto now = Clock::now();
    if (active == nullptr || now - ticked_at < kTick) {
        return;
    }
    ticked_at = now;
    active->tick(player);
    if (active->finished()) {
        active.reset();
    }
}

void install() {
    local_player::listen_turn(&on_turn);
}

}

const Registration registration{install, nullptr, nullptr};

}
