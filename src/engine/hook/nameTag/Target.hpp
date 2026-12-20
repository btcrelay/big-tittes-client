#pragma once

namespace bigtittes::engine::hook::impl::name_tag {

// the text draw the tag loop calls at BaseActorRenderer::RenderTextCall, decoded from that call; null when the site
// isn't mapped or isn't the call we expect
[[nodiscard]] void* render_text_target();

}
