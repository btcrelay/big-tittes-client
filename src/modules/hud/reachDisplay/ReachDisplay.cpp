#include "modules/hud/reachDisplay/ReachDisplay.hpp"

#include "modules/Manager.hpp"

#include <chrono>

namespace bigtittes::client::feature::impl::overlay {

ReachDisplay::ReachDisplay() : Base("overlay.reach_display", "Reach Display", Category::hud) {
    describe("Shows how far away your last attack was");
    background_.describe("Draws a dark background behind the overlay");
}

namespace {

long long now_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

}

void ReachDisplay::note_reach(float distance) {
    reach_ = distance;
    attacked_at_ = now_ms();
}

float ReachDisplay::last_reach() {
    if (now_ms() - attacked_at_.load() >= 5000) {
        reach_ = 0.0F;
    }
    return reach_.load();
}

const Registration<ReachDisplay> registration;

}
