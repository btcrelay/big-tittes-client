#pragma once

#include "modules/hud/replay/Clip.hpp"

#include <unordered_map>

namespace bigtittes::replay {

struct Image {
    int width = 0;
    int height = 0;
    std::vector<Color> pixels;
};

class Scene {
public:
    void load(const Clip& clip);
    void seek(Time time);
    const Image& render(const Frame& frame, Camera camera, int width, int height, bool hide_local = false,
                        bool hide_actors = false);

private:
    struct Face {
        std::array<Vec3, 4> corners;
        Color color;
    };

    struct Geometry {
        Tile tile;
        std::vector<Face> faces;
        bool dirty = true;
    };

    [[nodiscard]] Material at(Cell cell) const;
    void change(const Change& value, Material material);
    void mesh(Geometry& geometry);

    std::unordered_map<Cell, Geometry, CellHash> terrain_;
    std::vector<Change> changes_;
    std::vector<Material> previous_;
    std::size_t next_change_ = 0;
    Image image_;
    std::vector<float> depths_;
};

}
