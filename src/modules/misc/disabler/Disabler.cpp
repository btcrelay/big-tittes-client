#include "modules/misc/disabler/Disabler.hpp"

#include "modules/Manager.hpp"
#include "platform/config/Profile.hpp"

#include <set>
#include <string_view>

namespace bigtittes::client::feature::impl::misc {
namespace {

void migrate_profiles() {
    namespace config = platform::config;
    constexpr std::string_view migrated = "profiles.migrations.disabler_singleplayer";
    if (config::get_bool(migrated, false)) {
        return;
    }

    constexpr std::string_view saved_profiles = "profiles.data.";
    std::set<std::string> prefixes{""};
    for (const auto& key : config::keys(saved_profiles)) {
        const auto id_end = key.find('.', saved_profiles.size());
        if (id_end != std::string::npos && std::string_view(key).substr(id_end + 1).starts_with("misc.disabler.")) {
            prefixes.insert(key.substr(0, id_end + 1));
        }
    }

    config::Batch batch;
    for (const auto& prefix : prefixes) {
        const std::string enabled = prefix + "misc.disabler.enabled";
        const std::string mode = prefix + "misc.disabler.settings.mode";
        // An absent legacy mode selected the first, multiplayer option.
        if (config::get_bool(enabled, false) && config::get_number(mode, 0.0) != 1.0) {
            config::set_bool(enabled, false);
        }
        config::erase(mode);
        config::erase(prefix + "misc.disabler.settings.no_respawn");
    }
    config::set_bool(migrated, true);
}

}

Disabler::Disabler() : Base("misc.disabler", "Disabler", Category::misc) {
    migrate_profiles();
    reload(true);
    describe("Turns off movement and fall damage checks in singleplayer worlds.");
}

std::string Disabler::simple_suffix() const {
    return "Singleplayer";
}

const Registration<Disabler> registration;

}
