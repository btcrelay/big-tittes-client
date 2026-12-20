#include "modules/player/blink/Blink.hpp"

#include "modules/Manager.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/world/PlayerList.hpp"
#include "rendering/Overlay.hpp"
#include "rendering/world/View.hpp"
#include "rendering/world/HumanoidRender.hpp"

#include <imgui.h>

#include <utility>

namespace bigtittes::client::feature::impl::player {
namespace {

constexpr ImU32 kFirstCrumb = IM_COL32(255, 255, 0, 255);
constexpr ImU32 kCrumb = IM_COL32(255, 0, 0, 255);
constexpr ImU32 kCrumbEdge = IM_COL32(0, 0, 0, 255);
constexpr float kCrumbHalf = 0.1F;

}

Blink::Blink() : Base("player.blink", "Blink", Category::player) {
    describe("Chokes packets until disabled.");
    send_threshold_.depends_on(auto_send_);
    direction_.describe("Outgoing only - only chokes packets that you're sending\nBi-directional - additionally chokes "
                        "incoming packets from the server");
    breadcrumbs_.describe("Drops breadcrumbs in case you forgot where you came from.");
    spawn_fake_.describe("Shows a client-side copy of your player where Blink started");
    auto_send_.describe("Automatically sends packets after a limit is reached");
    send_threshold_.describe("Allows you to choke your packets for a custom set limit.\nAfter the limit is reached, "
                             "all packets will be sent.\nNOTE: 0 = No Limit");
}

std::string Blink::simple_suffix() const {
    const int choked = choked_.load();
    return choked == 0 ? std::string() : std::to_string(choked);
}

void Blink::publish(int choked, std::vector<std::array<float, 3>> trail) {
    choked_ = choked;
    std::lock_guard lock(mutex_);
    trail_ = std::move(trail);
}

void Blink::show_local_fake(engine::sdk::LocalPlayer owner, const std::array<float, 3>& feet, float height, float pitch, float yaw,
                           std::shared_ptr<const engine::sdk::world::PlayerSkin> skin) {
    std::lock_guard lock(mutex_);
    rendering::world::humanoid::Pose pose;
    pose.body_yaw = pose.head_yaw = yaw;
    pose.pitch = pitch;
    pose.slim = skin != nullptr && skin->slim;
    local_fake_ = LocalFake{owner, feet, height, pose, std::move(skin)};
}

void Blink::clear_local_fake() {
    std::lock_guard lock(mutex_);
    local_fake_.reset();
}

void Blink::on_enable() {
    publish(0, {});
}

void Blink::on_disable() {
    publish(0, {});
    clear_local_fake();
}

void Blink::render() {
    if (!is_enabled() || !rendering::world::ready()) {
        return;
    }
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    std::lock_guard lock(mutex_);
    if (spawn_fake() && local_fake_ && local_fake_->owner == engine::sdk::actor::local_player()) {
        rendering::world::humanoid::draw_preview(local_fake_->pose, local_fake_->feet.data(), local_fake_->height,
                                                 local_fake_->skin.get());
    }
    if (breadcrumbs()) {
        // flat 0.2 squares on the ground, the first one yellow
        for (std::size_t index = 0; index < trail_.size(); ++index) {
            const auto& crumb = trail_[index];
            const float low[3]{crumb[0] - kCrumbHalf, crumb[1], crumb[2] - kCrumbHalf};
            const float high[3]{crumb[0] + kCrumbHalf, crumb[1], crumb[2] + kCrumbHalf};
            rendering::world::box_filled(draw, low, high, index == 0 ? kFirstCrumb : kCrumb);
            rendering::world::box_outline(draw, low, high, kCrumbEdge, 1.0F);
        }
    }
}

const Registration<Blink> registration;

}
