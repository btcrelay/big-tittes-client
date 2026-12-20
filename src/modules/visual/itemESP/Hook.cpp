#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/visual/itemESP/ItemESP.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/actor/NameTag.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace bigtittes::engine::hook::impl::item_esp {
namespace {

using client::feature::impl::visual::ItemESP;
using Clock = std::chrono::steady_clock;

constexpr std::uint32_t kItemActor = sdk::entity::type_hash("ItemActorFlagComponent");
using namespace sdk::entity::component;
constexpr std::uintptr_t kItemStack = layout::ItemActor::Stack;
constexpr std::size_t kMaxItems = 512;
constexpr auto kTick = std::chrono::milliseconds(50);

struct Item {
    float position[3]{};
    float previous[3]{};
    float distance = 0.0F;
    sdk::actor::HeldItem stack;
    std::string title;
};

// items close together share a tag; the tag sits on their average position
struct Group {
    std::vector<std::uint32_t> items;
    float position[3]{};
    float previous[3]{};
};

std::vector<Group> groups;
bool grouping = false;
Clock::time_point scanned_at{};
bool published = false;

ItemESP* module() {
    return client::feature::Manager::instance().enabled<ItemESP>();
}

float distance_between(const float* a, const float* b) {
    return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}

float merge_radius(float distance) {
    return std::max(1.5F, distance / 5.0F);
}

// "diamond_sword" reads "Diamond Sword", the way the game shows an item it has no custom name for
std::string title_of(const std::string& name) {
    std::string out;
    bool start = true;
    for (const char c : name) {
        if (c == '_') {
            out.push_back(' ');
            start = true;
            continue;
        }
        out.push_back(start ? static_cast<char>(std::toupper(static_cast<unsigned char>(c))) : c);
        start = false;
    }
    return out;
}

std::unordered_map<std::uint32_t, Item> scan(std::uintptr_t player, const ItemESP& esp) {
    std::unordered_map<std::uint32_t, Item> items;
    float own_box[6]{};
    if (!sdk::entity::read_floats(sdk::entity::find_component(sdk::Actor::from_address(player), kShape, kShapeSize), own_box, 6)) {
        return items;
    }
    const float own_feet[3]{(own_box[0] + own_box[3]) * 0.5F, own_box[1], (own_box[2] + own_box[5]) * 0.5F};
    const std::string allowed = esp.whitelist_only() ? esp.allowed_items() : std::string();
    std::array<sdk::entity::Found, kMaxItems> found{};
    const std::size_t count = sdk::entity::each_with(sdk::Actor::from_address(player), kItemActor, kStateVector, kStateVectorSize, found);
    for (std::size_t index = 0; index < count; ++index) {
        float state[6]{};
        const std::uintptr_t actor = sdk::actor::actor_of(sdk::Actor::from_address(player), found[index].identifier).address();
        if (actor == 0 || !sdk::entity::read_floats(found[index].component, state, 6) || !std::isfinite(state[0])) {
            continue;
        }
        Item item;
        if (!sdk::actor::read_stack(actor + kItemStack, item.stack) || item.stack.count == 0) {
            continue;
        }
        if (esp.whitelist_only() && !sdk::actor::item_matches(item.stack, 0, allowed)) {
            continue;
        }
        for (int axis = 0; axis < 3; ++axis) {
            item.position[axis] = state[axis];
            item.previous[axis] = state[axis + 3];
        }
        item.distance = distance_between(own_feet, item.position);
        item.title = sdk::actor::stack_custom_name(actor + kItemStack);
        if (item.title.empty()) {
            item.title = title_of(item.stack.name);
        }
        items.emplace(found[index].identifier, std::move(item));
    }
    return items;
}

void recenter(Group& group, const std::unordered_map<std::uint32_t, Item>& items) {
    float sum[3]{};
    for (const std::uint32_t identifier : group.items) {
        const Item& item = items.at(identifier);
        for (int axis = 0; axis < 3; ++axis) {
            sum[axis] += item.position[axis];
        }
    }
    for (int axis = 0; axis < 3; ++axis) {
        group.position[axis] = sum[axis] / static_cast<float>(group.items.size());
    }
}

void add_item(Group& group, std::uint32_t identifier, const Item& item) {
    if (group.items.empty()) {
        std::copy_n(item.position, 3, group.position);
        std::copy_n(item.previous, 3, group.previous);
    } else {
        const auto count = static_cast<float>(group.items.size());
        for (int axis = 0; axis < 3; ++axis) {
            group.position[axis] = (group.position[axis] * count + item.position[axis]) / (count + 1.0F);
        }
    }
    group.items.push_back(identifier);
}

// last tick's groups keep the items still in the world and still close to them
void update(Group& group, const std::unordered_map<std::uint32_t, Item>& items) {
    std::copy_n(group.position, 3, group.previous);
    const auto representative = items.find(group.items.front());
    const float radius = merge_radius(representative != items.end() ? representative->second.distance : 0.0F);
    std::erase_if(group.items, [&](std::uint32_t identifier) {
        const auto item = items.find(identifier);
        return item == items.end() || distance_between(item->second.position, group.position) > radius;
    });
    if (!group.items.empty()) {
        recenter(group, items);
    }
}

void merge_nearby(const std::unordered_map<std::uint32_t, Item>& items) {
    for (std::size_t first = 0; first < groups.size(); ++first) {
        for (std::size_t second = first + 1; second < groups.size(); ++second) {
            const float average =
                (items.at(groups[first].items.front()).distance + items.at(groups[second].items.front()).distance) /
                2.0F;
            if (distance_between(groups[first].position, groups[second].position) > merge_radius(average)) {
                continue;
            }
            for (const std::uint32_t identifier : groups[second].items) {
                if (std::find(groups[first].items.begin(), groups[first].items.end(), identifier) ==
                    groups[first].items.end()) {
                    groups[first].items.push_back(identifier);
                }
            }
            recenter(groups[first], items);
            groups.erase(groups.begin() + static_cast<std::ptrdiff_t>(second));
            --second;
        }
    }
}

void regroup(const std::unordered_map<std::uint32_t, Item>& items) {
    for (Group& group : groups) {
        update(group, items);
    }
    std::erase_if(groups, [](const Group& group) {
        return group.items.empty();
    });
    merge_nearby(items);
    std::vector<std::uint32_t> grouped;
    for (const Group& group : groups) {
        grouped.insert(grouped.end(), group.items.begin(), group.items.end());
    }
    for (const auto& [identifier, item] : items) {
        if (std::find(grouped.begin(), grouped.end(), identifier) != grouped.end()) {
            continue;
        }
        const float radius = merge_radius(item.distance);
        auto group = std::find_if(groups.begin(), groups.end(), [&](const Group& candidate) {
            return distance_between(item.position, candidate.position) <= radius;
        });
        if (group == groups.end()) {
            groups.emplace_back();
            group = groups.end() - 1;
        }
        add_item(*group, identifier, item);
        grouped.push_back(identifier);
    }
}

// one line per stack; grouped tags fold matching stacks into one line with their counts added up
ItemESP::Shown build(const ItemESP& esp, const Group& group, const std::unordered_map<std::uint32_t, Item>& items) {
    ItemESP::Shown tag;
    std::copy_n(group.position, 3, tag.position);
    std::copy_n(group.previous, 3, tag.previous);
    tag.distance = items.at(group.items.front()).distance;
    std::vector<const Item*> stacks;
    std::vector<int> counts;
    for (const std::uint32_t identifier : group.items) {
        const Item& item = items.at(identifier);
        const auto same = std::find_if(stacks.begin(), stacks.end(), [&](const Item* stack) {
            return stack->stack.name == item.stack.name && stack->stack.aux == item.stack.aux;
        });
        if (esp.group_items() && same != stacks.end()) {
            counts[static_cast<std::size_t>(same - stacks.begin())] += item.stack.count;
            continue;
        }
        stacks.push_back(&item);
        counts.push_back(item.stack.count);
    }
    for (std::size_t index = 0; index < stacks.size(); ++index) {
        std::string line = stacks[index]->title;
        if (esp.distance() && index == 0) {
            line = "\xC2\xA7"
                   "a[\xC2\xA7"
                   "f" +
                std::to_string(static_cast<int>(tag.distance)) +
                "\xC2\xA7"
                "a]\xC2\xA7"
                "r " +
                line;
        }
        // tools and armour never stack, everything without durability does
        if (stacks[index]->stack.max_damage <= 0 && counts[index] > 1) {
            line += "\xC2\xA7"
                    "r x" +
                std::to_string(counts[index]);
        }
        tag.lines.push_back(std::move(line));
    }
    return tag;
}

std::vector<ItemESP::Shown> collect(const ItemESP& esp, std::uintptr_t player) {
    const auto items = scan(player, esp);
    if (esp.group_items() != grouping) {
        groups.clear();
        grouping = esp.group_items();
    }
    if (!grouping) {
        groups.clear();
        for (const auto& [identifier, item] : items) {
            add_item(groups.emplace_back(), identifier, item);
        }
    } else {
        regroup(items);
    }
    std::vector<ItemESP::Shown> shown;
    shown.reserve(groups.size());
    for (const Group& group : groups) {
        shown.push_back(build(esp, group, items));
    }
    return shown;
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player = local_player_ref.address();
    ItemESP* esp = module();
    if (esp == nullptr || player == 0) {
        groups.clear();
        if (published) {
            if (auto* any = client::feature::Manager::instance().find<ItemESP>()) {
                any->publish({});
            }
            published = false;
        }
        return;
    }
    const auto now = Clock::now();
    if (now - scanned_at < kTick) {
        return;
    }
    scanned_at = now;
    esp->publish(collect(*esp, player));
    published = true;
}

void install() {
    if constexpr (kItemStack != 0) {
        local_player::listen_turn(&on_turn);
    }
}

}

const Registration registration{install};

}
