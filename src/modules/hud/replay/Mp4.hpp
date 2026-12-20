#pragma once

#include <filesystem>
#include <memory>

namespace bigtittes::replay {

struct Image;

class Mp4 {
public:
    Mp4(const std::filesystem::path& path, int width, int height, int fps);
    ~Mp4();
    [[nodiscard]] bool ready() const;
    bool frame(const Image& image);
    bool finish();

private:
    struct State;
    std::unique_ptr<State> state_;
};

}
