#pragma once

namespace bigtittes::engine::hook::impl::first_person {

// GameRenderer::rendersFirstPersonObjects as the game last answered it, before any override
[[nodiscard]] bool game_first_person();
// while set the game draws no first person objects (hand, held item), whatever it would have said
void set_hidden(bool hidden);

}
