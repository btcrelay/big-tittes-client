#include "modules/hud/potionStatus/PotionStatus.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::overlay {

PotionStatus::PotionStatus() : Base("overlay.potion_status", "Potion Status", Category::hud) {
    describe("Shows your currently active potion effects");
    show_positive_.describe("Shows beneficial effects");
    show_negative_.describe("Shows harmful effects");
    background_.describe("Draws a dark background behind the overlay");
}

const Registration<PotionStatus> registration;

}
