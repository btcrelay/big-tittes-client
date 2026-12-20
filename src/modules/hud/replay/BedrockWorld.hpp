#pragma once

#include "modules/hud/replay/Clip.hpp"

namespace bigtittes::replay {

// Writes an independent world import. The caller chooses where to open it.
[[nodiscard]] bool save_bedrock_world(const std::filesystem::path& path, const Clip& clip, std::string& error);

}
