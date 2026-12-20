#include "modules/TargetFilter.hpp"

#include <string_view>

namespace bigtittes::client::feature {

TargetFilter::TargetFilter(Base& owner)
    : players_(owner, "target_players", "Players", true),
      mobs_(owner, "target_mobs", "Mobs", false),
      peaceful_(owner, "target_peaceful", "Peaceful", false),
      neutral_(owner, "target_neutral", "Neutral", false),
      ignore_naked_(owner, "target_ignore_naked", "Ignore naked", false),
      ignore_invisible_(owner, "target_ignore_invisible", "Ignore invisible", false),
      ignore_behind_walls_(owner, "target_ignore_walls", "Ignore behind walls", false) {
    players_.describe("Targets players");
    mobs_.describe("Targets hostile mobs");
    peaceful_.describe("Targets peaceful mobs and animals");
    neutral_.describe("Targets neutral mobs");
    ignore_naked_.describe("Ignores players without any armor");
    ignore_invisible_.describe("Ignores invisible entities");
    ignore_behind_walls_.describe("Ignores entities you cannot see");
    for (setting::Boolean* value : kinds()) {
        value->set_filter(*this);
    }
    for (setting::Boolean* value : ignores()) {
        value->set_filter(*this);
    }
}

std::string TargetFilter::summary() const {
    const auto append = [](std::string& out, bool on, std::string_view label) {
        if (on) {
            out += out.empty() ? "" : " ";
            out += label;
        }
    };
    std::string targets;
    append(targets, players(), "Players");
    append(targets, mobs(), "Mobs");
    append(targets, peaceful(), "Peaceful");
    append(targets, neutral(), "Neutral");
    std::string ignored;
    append(ignored, ignore_naked(), "NoNaked");
    append(ignored, ignore_invisible(), "NoInvis");
    append(ignored, ignore_behind_walls(), "NoWalls");
    if (targets.empty()) {
        targets = "None";
    }
    return ignored.empty() ? targets : targets + " | " + ignored;
}

}
