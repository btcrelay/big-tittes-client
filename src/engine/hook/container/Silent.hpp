#pragma once

namespace bigtittes::engine::hook::impl::container {

// silent open: while any owner asks for it, the inventory screen still opens and ticks for the moves but is never
// drawn (the hud and its hotbar draw as usual), and the player's own clicks are kept out of it
void hide_inventory(const void* owner, bool hide);

}
