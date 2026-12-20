#include "modules/visual/chams/Chams.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::visual {

Chams::Chams() : Base("visual.chams", "Chams", Category::visual) {
    describe("Animated materials on player skins.");
    material_.describe("Satin glosses, Topographic draws moving contour lines, Nebula fills the model with space, Chrome turns the model into mirror chrome lit by the world's light and sun and Lava covers it in flowing magma.");
    color_.describe("Highlight color; alpha controls the strength of the effect.");
    self_.describe("Applies Chams to your own model in third person too.");
    outline_.describe("ShaderESP silhouette outline around the selected native models.");
    glow_.depends_on(outline_);
    glow_.describe("Adds a soft halo outside the outline, using the configured color.");
    items_.depends_on(self_);
    items_.describe("Applies Chams to dropped items and held items/blocks, including your first-person view.");
    through_walls_.describe("Shows player models through terrain while keeping their body parts in depth order.");
    speed_.describe("How quickly the shader pattern moves across the model.");
}

void Chams::publish() {
    Style next;
    next.color = color_.value();
    next.speed = static_cast<float>(speed_.value());
    next.material = material_.index();
    next.enabled = is_enabled() && backend_ready_.load(std::memory_order_acquire);
    next.self = self_.value();
    next.outline = outline_.value();
    next.glow = outline_.value() && glow_.value();
    next.items = self_.value() && items_.value();
    next.through_walls = through_walls_.value();
    std::lock_guard lock(mutex_);
    style_ = next;
}

void Chams::render() {
    publish();
}
void Chams::on_enable() {
    publish();
}
void Chams::on_disable() {
    publish();
}

Chams::Style Chams::style() const {
    std::lock_guard lock(mutex_);
    return style_;
}

std::string Chams::simple_suffix() const {
    return backend_ready_.load(std::memory_order_acquire) ? std::string(material_.value()) : "Loading shaders";
}

const Registration<Chams> registration;

}
