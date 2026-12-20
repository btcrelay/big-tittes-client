#include "engine/hook/targeting/Kind.hpp"

#include "modules/TargetFilter.hpp"

#include <algorithm>
#include <iterator>

namespace bigtittes::engine::hook::targeting {
namespace {

constexpr std::string_view kHostile[]{"blaze",
                                      "bogged",
                                      "breeze",
                                      "creaking",
                                      "creeper",
                                      "drowned",
                                      "elder_guardian",
                                      "ender_dragon",
                                      "endermite",
                                      "evocation_illager",
                                      "ghast",
                                      "guardian",
                                      "hoglin",
                                      "husk",
                                      "magma_cube",
                                      "parched",
                                      "phantom",
                                      "piglin_brute",
                                      "pillager",
                                      "ravager",
                                      "shulker",
                                      "silverfish",
                                      "skeleton",
                                      "slime",
                                      "stray",
                                      "vex",
                                      "vindicator",
                                      "warden",
                                      "witch",
                                      "wither",
                                      "wither_skeleton",
                                      "zoglin",
                                      "zombie",
                                      "zombie_villager",
                                      "zombie_villager_v2"};

constexpr std::string_view kPassive[]{
    "allay",       "armadillo",      "axolotl",     "bat",          "camel",       "camel_husk",
    "cat",         "chicken",        "cod",         "copper_golem", "cow",         "donkey",
    "frog",        "glow_squid",     "happy_ghast", "horse",        "mooshroom",   "mule",
    "ocelot",      "parrot",         "pig",         "pufferfish",   "rabbit",      "salmon",
    "sheep",       "skeleton_horse", "sniffer",     "snow_golem",   "squid",       "strider",
    "tadpole",     "tropicalfish",   "turtle",      "villager",     "villager_v2", "wandering_trader",
    "zombie_horse"};

constexpr std::string_view kNeutral[]{
    "bee",        "cave_spider",  "dolphin",  "enderman",        "fox",          "goat",
    "iron_golem", "llama",        "nautilus", "panda",           "piglin",       "polar_bear",
    "spider",     "trader_llama", "wolf",     "zombie_nautilus", "zombie_pigman"};
}

std::string_view bare_type(std::string_view identifier) {
    if (const auto bracket = identifier.find('<'); bracket != std::string_view::npos) {
        identifier = identifier.substr(0, bracket);
    }
    if (const auto colon = identifier.rfind(':'); colon != std::string_view::npos) {
        identifier = identifier.substr(colon + 1);
    }
    return identifier;
}

Kind classify(std::string_view identifier) {
    const auto name = bare_type(identifier);
    if (std::find(std::begin(kHostile), std::end(kHostile), name) != std::end(kHostile)) {
        return Kind::hostile;
    }
    if (std::find(std::begin(kPassive), std::end(kPassive), name) != std::end(kPassive)) {
        return Kind::passive;
    }
    if (std::find(std::begin(kNeutral), std::end(kNeutral), name) != std::end(kNeutral)) {
        return Kind::neutral;
    }
    return Kind::unknown;
}

Kind visual_kind(std::string_view identifier) {
    const auto kind = classify(identifier);
    if (kind != Kind::neutral) {
        return kind;
    }
    // preserve the existing two visual groups while combat gets its own Neutral category.
    const auto name = bare_type(identifier);
    if (name == "cave_spider" || name == "spider" || name == "piglin" || name == "zombie_nautilus") {
        return Kind::hostile;
    }
    return Kind::passive;
}

std::string_view rejection(Kind kind, const client::feature::TargetFilter& filter) {
    switch (kind) {
    case Kind::hostile:
        return filter.mobs() ? "" : "ignored: Mobs is off";
    case Kind::passive:
        return filter.peaceful() ? "" : "ignored: Peaceful is off";
    case Kind::neutral:
        return filter.neutral() ? "" : "ignored: Neutral is off";
    case Kind::unknown:
        return "ignored: unknown entity";
    }
    return "ignored: unknown entity";
}

}
