#pragma once

#include <filesystem>

namespace bigtittes::replay::editor {

void open();
void close();
[[nodiscard]] bool is_open();
void draw();
bool save_recent();
void stop();
void release_viewport();

// Opens an existing file in the same editor, including the offline preview harness.
bool open_clip(const std::filesystem::path& path);

}
