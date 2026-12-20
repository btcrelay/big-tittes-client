#include "modules/visual/tracers/Tracers.hpp"

#include "modules/Manager.hpp"
#include "rendering/Overlay.hpp"
#include "rendering/world/View.hpp"

namespace bigtittes::client::feature::impl::visual {

Tracers::Tracers() : Base("visual.tracers", "Tracers", Category::visual) {
    describe("Draws a line from the middle of your screen to entities");
    enemy_only_.depends_on(render_players_);
    player_distance_check_.depends_on(render_players_);
    player_color_.depends_on(render_players_);
    player_distance_.depends_on(player_distance_check_);
    animal_distance_check_.depends_on(render_animals_);
    animal_color_.depends_on(render_animals_);
    animal_distance_.depends_on(animal_distance_check_);
    mob_distance_check_.depends_on(render_mobs_);
    mob_color_.depends_on(render_mobs_);
    mob_distance_.depends_on(mob_distance_check_);
    show_invisibles_.describe("Draws tracers to invisible entities too");
    color_by_distance_.describe("Colors tracers from red when close to green when far, by how far everyone is");
    highlight_focusing_.describe("If another player is looking at you their tracer will be highlighted");
    render_players_.describe("Draws tracers to players");
    enemy_only_.describe("Only draws tracers to players you could attack (no friends or teammates)");
    player_distance_check_.describe("Only draws tracers to players within a distance range");
    player_distance_.describe("Distance range players have to be in");
    player_color_.describe("Color of player tracers");
    render_animals_.describe("Draws tracers to animals and other passive entities");
    animal_distance_check_.describe("Only draws tracers to animals within a distance range");
    animal_distance_.describe("Distance range animals have to be in");
    animal_color_.describe("Color of animal tracers");
    render_mobs_.describe("Draws tracers to hostile mobs");
    mob_distance_check_.describe("Only draws tracers to mobs within a distance range");
    mob_distance_.describe("Distance range mobs have to be in");
    mob_color_.describe("Color of mob tracers");
}

void Tracers::publish(std::vector<Shown> shown) {
    std::lock_guard lock(mutex_);
    shown_ = std::move(shown);
}

void Tracers::render() {
    if (!is_enabled() || !rendering::world::ready() || !rendering::is_game_cursor_locked()) {
        return;
    }
    // from a point a block in front of the camera, which sits in the middle of the screen
    float start[3]{};
    if (!rendering::world::ahead(1.0F, start)) {
        return;
    }
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    std::lock_guard lock(mutex_);
    for (const Shown& line : shown_) {
        float shift[3]{};
        if (!rendering::world::render_offset(line.identifier, line.position, shift)) {
            const float behind = 1.0F - rendering::world::partial_tick();
            for (int axis = 0; axis < 3; ++axis) {
                shift[axis] = -line.delta[axis] * behind;
            }
        }
        const float target[3]{line.feet[0] + shift[0], line.feet[1] + shift[1] + line.eye_height,
                              line.feet[2] + shift[2]};
        if (line.focused) {
            rendering::world::line(draw, start, target, IM_COL32_BLACK, line.width + line.width * 0.5F);
        }
        rendering::world::line(draw, start, target, line.color, line.width);
    }
}

const Registration<Tracers> registration;

}
