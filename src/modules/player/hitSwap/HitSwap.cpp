#include "modules/player/hitSwap/HitSwap.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::player {

HitSwap::HitSwap() : Base("player.hitswap", "HitSwap", Category::player) {
    describe("Swaps into another weapon on attack, copying its attributes\nAKA BreachSwap, ZeroTick");
    smash_only_.depends_on(maces_);
    breach_maces_.depends_on(maces_);
    density_maces_.depends_on(maces_);
    stun_slam_.depends_on(maces_);
    allowed_items_.depends_on(limit_to_items_);
    maces_.describe("Swaps to a mace in your hotbar");
    smash_only_.describe("Only swap to mace if will smash");
    breach_maces_.describe("Will use Maces with Breach enchantment");
    density_maces_.describe("Will use Maces with Density enchantment");
    stun_slam_.describe("When holding an axe and attacking a shielded player:\nHits with axe first (breaks shield), "
                        "then swaps to mace for a follow-up slam");
    axes_.describe("Swaps to an axe when the target is blocking with a shield");
    swords_.describe("Swaps to a sword in your hotbar");
    spears_.describe("Selects a spear and uses its normal jab against the clicked target");
    spear_distance_.depends_on(spears_);
    spear_chance_.depends_on(spears_);
    limit_to_items_.describe("Only swaps while holding selected items");
    allowed_items_.describe("Items you can swap from\nAdd items or categories: swords, axes, pickaxes, shovels, hoes, "
                            "blocks, food, potions, hand, slot1-9");
}

const Registration<HitSwap> registration;

}
