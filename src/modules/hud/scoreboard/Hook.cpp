#include "engine/hook/Manager.hpp"
#include "engine/hook/screenView/Render.hpp"

#include "modules/Manager.hpp"
#include "modules/hud/scoreboard/Scoreboard.hpp"
#include "engine/sdk/ui/Control.hpp"
#include "engine/abi/String.hpp"

#include <string>
#include <unordered_map>
#include <vector>

namespace bigtittes::engine::hook::impl::scoreboard {
namespace {

using client::feature::impl::overlay::Scoreboard;

struct Written {
    std::string original;
    std::string output;
};

std::uintptr_t root = 0;
std::uintptr_t sidebar = 0;
std::uintptr_t hidden_scores = 0;
std::unordered_map<std::uintptr_t, Written> written;

void restore() {
    if (hidden_scores != 0) {
        sdk::ui::set_visible(hidden_scores, true);
        hidden_scores = 0;
    }
    for (const auto& [address, text] : written) {
        if (abi::read_string(address) == text.output) {
            abi::write_string(address, text.original);
        }
    }
    written.clear();
}

void rewrite(const Scoreboard& self, std::uintptr_t label) {
    const std::uintptr_t address = sdk::ui::label_text(label);
    if (address == 0) {
        return;
    }
    const std::string current = abi::read_string(address);
    auto& entry = written[address];
    if (entry.output.empty() || current != entry.output) {
        entry.original = current;
    }
    const std::string output = self.replace(entry.original);
    if (output != current) {
        abi::write_string(address, output);
    }
    entry.output = output;
}

void update(std::uintptr_t view) {
    auto* self = client::feature::Manager::instance().find<Scoreboard>();
    const std::uintptr_t hud = sdk::ui::hud_root(view);
    if (hud == 0) {
        return;
    }
    if (self == nullptr || !self->is_enabled()) {
        restore();
        return;
    }
    if (hud != root || sdk::ui::name(sidebar) != "sidebar") {
        root = hud;
        sidebar = sdk::ui::find(hud, "sidebar");
        written.clear();
        hidden_scores = 0;
    }
    const std::uintptr_t main = sdk::ui::child(sidebar, "main");
    const std::uintptr_t lists = sdk::ui::child(main, "lists");
    if (const std::uintptr_t scores = sdk::ui::child(lists, "scores")) {
        sdk::ui::set_visible(scores, self->show_score_numbers());
        hidden_scores = self->show_score_numbers() ? 0 : scores;
    }
    if (self->replacements().entries().empty() && written.empty()) {
        return;
    }
    rewrite(*self, sdk::ui::child(main, "displayed_objective"));
    for (const auto line : sdk::ui::children(sdk::ui::child(lists, "players"))) {
        rewrite(*self, line);
    }
}

bool before_render(std::uintptr_t view) {
    update(view);
    return true;
}

void install() {
    screen_view::filter_render(&before_render);
}

void remove() {
    if (hidden_scores != 0) {
        sdk::ui::set_visible(hidden_scores, true);
        hidden_scores = 0;
    }
}

}

const Registration registration{install, nullptr, remove};

}
