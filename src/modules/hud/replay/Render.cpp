#include "modules/hud/replay/Render.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace bigtittes::replay {
namespace {

constexpr float kNear = 0.075F;
constexpr float kFar = 160.0F;
constexpr float kRadians = std::numbers::pi_v<float> / 180.0F;

constexpr Color rgb(unsigned r, unsigned g, unsigned b) {
    return 0xFF000000U | (b << 16) | (g << 8) | r;
}

constexpr Color kFog = rgb(169, 197, 216);

Color shade(Color color, float light) {
    const auto channel = [=](int shift) {
        return static_cast<unsigned>(std::clamp(static_cast<float>((color >> shift) & 255U) * light, 0.0F, 255.0F));
    };
    return rgb(channel(0), channel(8), channel(16));
}

Color blend(Color from, Color to, float t) {
    const auto channel = [=](int shift) {
        return static_cast<unsigned>(
            std::lerp(static_cast<float>((from >> shift) & 255U), static_cast<float>((to >> shift) & 255U), t));
    };
    return rgb(channel(0), channel(8), channel(16));
}

Color material_color(Material material, int axis, int normal, int seed) {
    constexpr std::array palette{rgb(0, 0, 0),       rgb(107, 153, 69),  rgb(129, 95, 64),   rgb(129, 139, 146),
                                 rgb(224, 204, 148), rgb(65, 138, 177),  rgb(67, 115, 59),   rgb(158, 118, 73),
                                 rgb(144, 196, 205), rgb(230, 239, 239), rgb(134, 184, 216), rgb(220, 92, 40),
                                 rgb(162, 85, 68),   rgb(71, 66, 83),    rgb(206, 132, 153), rgb(168, 177, 174),
                                 rgb(145, 159, 64),  rgb(113, 141, 146), rgb(196, 185, 164), rgb(81, 92, 103),
                                 rgb(153, 144, 132)};
    static_assert(palette.size() == static_cast<std::size_t>(Material::count));
    Color color = palette[static_cast<std::size_t>(material)];
    if (material == Material::grass && (axis != 1 || normal < 0))
        color = blend(palette[static_cast<std::size_t>(Material::dirt)], color, 0.35F);
    const float light = axis == 1 ? (normal > 0 ? 1.0F : 0.63F) : axis == 0 ? 0.76F : 0.88F;
    return shade(color, light * (0.95F + static_cast<float>(static_cast<unsigned>(seed) % 9) * 0.011F));
}

Vec3 vector(const std::array<int, 3>& coord) {
    return {static_cast<float>(coord[0]), static_cast<float>(coord[1]), static_cast<float>(coord[2])};
}

struct Projected {
    float x;
    float y;
    float depth;
};

float edge(Projected a, Projected b, float x, float y) {
    return (x - a.x) * (b.y - a.y) - (y - a.y) * (b.x - a.x);
}

class Raster {
public:
    Raster(Image& image, std::vector<float>& depth, Camera camera)
        : image_(image),
          depths_(depth),
          eye_(camera.position),
          width_(static_cast<float>(image.width)),
          height_(static_cast<float>(image.height)) {
        const float yaw = camera.yaw * kRadians, pitch = camera.pitch * kRadians;
        forward_ = {-std::sin(yaw) * std::cos(pitch), -std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
        right_ = {-std::cos(yaw), 0, -std::sin(yaw)};
        up_ = right_.cross(forward_);
        focal_ = height_ / (2 * std::tan(std::clamp(camera.fov, 20.0F, 125.0F) * kRadians / 2));
        tan_x_ = width_ / (2 * focal_);
        tan_y_ = height_ / (2 * focal_);
    }

    void sky() {
        for (int y = 0; y < image_.height; ++y) {
            const float altitude = forward_.y + up_.y * (height_ * 0.5F - static_cast<float>(y)) / focal_;
            const float amount = std::clamp(altitude * 1.4F, 0.0F, 1.0F);
            const auto ink = blend(kFog, rgb(91, 156, 210), amount);
            std::fill_n(image_.pixels.begin() + static_cast<std::size_t>(y) * image_.width, image_.width, ink);
        }
        std::fill(depths_.begin(), depths_.end(), 0.0F);
    }

    bool sees(Vec3 point, float radius) const {
        const auto local = view(point);
        return local.z >= -radius && local.z < kFar + radius &&
            std::abs(local.x) <= std::max(local.z, 0.0F) * tan_x_ + 2.0F * radius &&
            std::abs(local.y) <= std::max(local.z, 0.0F) * tan_y_ + 2.0F * radius;
    }

    void quad(const std::array<Vec3, 4>& face, Color color, bool cull = false) {
        if (cull && (face[1] - face[0]).cross(face[2] - face[0]).dot(eye_ - face[0]) <= 0)
            return;
        std::array<Vec3, 4> camera;
        for (int i = 0; i < 4; ++i)
            camera[i] = view(face[i]);

        // Clip the polygon in camera space before projecting across the near plane.
        std::array<Vec3, 6> clipped{};
        int count = 0;
        for (int i = 0; i < 4; ++i) {
            const auto a = camera[i], b = camera[(i + 1) % 4];
            const bool inside_a = a.z >= kNear, inside_b = b.z >= kNear;
            if (inside_a)
                clipped[count++] = a;
            if (inside_a != inside_b) {
                auto crossing = a.lerp(b, (kNear - a.z) / (b.z - a.z));
                crossing.z = kNear;
                clipped[count++] = crossing;
            }
        }
        if (count < 3)
            return;

        std::array<Projected, 6> points{};
        for (int i = 0; i < count; ++i) {
            const float reciprocal = 1.0F / clipped[i].z;
            points[i] = {width_ * 0.5F + focal_ * clipped[i].x * reciprocal,
                         height_ * 0.5F - focal_ * clipped[i].y * reciprocal, reciprocal};
        }
        const float z = (camera[0].z + camera[2].z) * 0.5F;
        color = blend(color, kFog, std::clamp((z - 24) / 115, 0.0F, 0.93F));
        for (int i = 1; i + 1 < count; ++i)
            triangle(points[0], points[i], points[i + 1], color);
    }

    void box(Vec3 origin, Vec3 low, Vec3 high, float yaw, Color color, float swing = 0, float pivot = 0) {
        std::array<Vec3, 8> points{};
        const float s = std::sin(yaw * kRadians), c = std::cos(yaw * kRadians);
        const float tilt_sin = std::sin(swing), tilt_cos = std::cos(swing);
        for (int i = 0; i < 8; ++i) {
            const float x = i & 1 ? high.x : low.x;
            const float y = (i & 2 ? high.y : low.y) - pivot;
            const float z = i & 4 ? high.z : low.z;
            const float tilted_z = z * tilt_cos + y * tilt_sin;
            points[i] = origin + Vec3{x * c - tilted_z * s, y * tilt_cos - z * tilt_sin + pivot, x * s + tilted_z * c};
        }
        constexpr int indices[6][4]{{0, 4, 6, 2}, {1, 3, 7, 5}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 2, 3, 1}, {4, 5, 7, 6}};
        constexpr float shading[]{0.75F, 0.78F, 0.6F, 1.0F, 0.84F, 0.9F};
        for (int i = 0; i < 6; ++i) {
            const auto& face = indices[i];
            quad({points[face[0]], points[face[1]], points[face[2]], points[face[3]]}, shade(color, shading[i]), true);
        }
    }

private:
    Vec3 view(Vec3 position) const {
        const auto relative = position - eye_;
        return {relative.dot(right_), relative.dot(up_), relative.dot(forward_)};
    }

    void triangle(Projected a, Projected b, Projected c, Color color) {
        const int x0 = static_cast<int>(std::clamp(std::floor(std::min({a.x, b.x, c.x})), 0.0F, width_));
        const int x1 = static_cast<int>(std::clamp(std::ceil(std::max({a.x, b.x, c.x})), 0.0F, width_));
        const int y0 = static_cast<int>(std::clamp(std::floor(std::min({a.y, b.y, c.y})), 0.0F, height_));
        const int y1 = static_cast<int>(std::clamp(std::ceil(std::max({a.y, b.y, c.y})), 0.0F, height_));
        const float area = edge(a, b, c.x, c.y);
        if (x0 >= x1 || y0 >= y1 || std::abs(area) < 0.0001F)
            return;
        const float scale = 1 / area;
        const float wx = (c.y - b.y) * scale, vx = (a.y - c.y) * scale;
        for (int y = y0; y < y1; ++y) {
            const float py = static_cast<float>(y) + 0.5F, px = static_cast<float>(x0) + 0.5F;
            float w = edge(b, c, px, py) * scale, v = edge(c, a, px, py) * scale;
            auto to = static_cast<std::size_t>(y) * image_.width + x0;
            for (int x = x0; x < x1; ++x, ++to, w += wx, v += vx) {
                const float u = 1 - w - v;
                if (w >= -0.00005F && v >= -0.00005F && u >= -0.00005F) {
                    const float z = w * a.depth + v * b.depth + u * c.depth;
                    if (z > depths_[to]) {
                        depths_[to] = z;
                        image_.pixels[to] = color;
                    }
                }
            }
        }
    }

    Image& image_;
    std::vector<float>& depths_;
    Vec3 eye_, forward_, right_, up_;
    float width_, height_, focal_, tan_x_, tan_y_;
};

void draw_actor(Raster& raster, const Actor& actor, Time time) {
    if (!raster.sees(actor.feet + Vec3{0, actor.height * 0.5F, 0}, actor.height))
        return;
    if (actor.kind == ActorKind::item) {
        const float spin = static_cast<float>(time % 3600) * 0.1F;
        raster.box(actor.feet, {-0.13F, 0.06F, -0.09F}, {0.13F, 0.32F, 0.09F}, spin, rgb(247, 185, 74));
        return;
    }

    const float step = std::sin(static_cast<float>(time % 60000) * 0.016F + actor.id % 17) * actor.gait * 0.69F;
    if (actor.kind == ActorKind::creature) {
        const float w = actor.width * 0.5F, h = actor.height;
        raster.box(actor.feet, {-w, h * 0.23F, -w}, {w, h * 0.8F, w}, actor.yaw, rgb(160, 143, 125));
        raster.box(actor.feet, {-w * 0.62F, h * 0.56F, w * 0.61F}, {w * 0.62F, h, w * 1.39F}, actor.yaw,
                   rgb(189, 168, 141));
        for (float x : {-w * 0.6F, w * 0.6F}) {
            for (float z : {-w * 0.65F, w * 0.65F}) {
                raster.box(actor.feet, {x - w * 0.19F, 0, z - w * 0.19F}, {x + w * 0.19F, h * 0.31F, z + w * 0.19F},
                           actor.yaw, rgb(121, 106, 98), (x * z > 0 ? step : -step) * 0.5F, h * 0.31F);
            }
        }
        return;
    }

    const float h = actor.height;
    const Color shirt = actor.tint ? actor.tint : rgb(96 + actor.id % 83, 87 + actor.id % 71, 122 + actor.id % 72);
    constexpr Color skin = rgb(212, 166, 126), pants = rgb(63, 72, 99);
    raster.box(actor.feet, {-0.22F, h * 0.75F, -0.22F}, {0.22F, h, 0.22F}, actor.yaw, skin,
               -actor.pitch * kRadians * 0.55F, h * 0.75F);
    raster.box(actor.feet, {-0.222F, h * 0.92F, -0.222F}, {0.222F, h + 0.004F, 0.222F}, actor.yaw, rgb(61, 43, 36),
               -actor.pitch * kRadians * 0.55F, h * 0.75F);
    raster.box(actor.feet, {-0.21F, h * 0.37F, -0.13F}, {0.21F, h * 0.75F, 0.13F}, actor.yaw, shirt);
    for (float direction : {-1.0F, 1.0F}) {
        const float arm = 0.285F * direction, leg = 0.11F * direction;
        raster.box(actor.feet, {arm - 0.075F, h * 0.38F, -0.11F}, {arm + 0.075F, h * 0.74F, 0.11F}, actor.yaw, shirt,
                   step * direction, h * 0.72F);
        raster.box(actor.feet, {leg - 0.098F, 0, -0.115F}, {leg + 0.098F, h * 0.4F, 0.115F}, actor.yaw, pants,
                   -step * direction, h * 0.39F);
    }
}

}

void Scene::load(const Clip& clip) {
    terrain_.clear();
    terrain_.reserve(clip.tiles.size());
    for (const auto& tile : clip.tiles)
        terrain_.emplace(tile.key, Geometry{.tile = tile});
    changes_ = clip.changes;
    previous_.assign(changes_.size(), Material::air);
    next_change_ = 0;
}

Material Scene::at(Cell cell) const {
    const auto match = terrain_.find(tile_of(cell));
    return match == terrain_.end() ? Material::air : match->second.tile.blocks[cell_index(cell)];
}

void Scene::change(const Change& value, Material material) {
    const auto match = terrain_.find(value.tile);
    if (match == terrain_.end() || match->second.tile.blocks[value.cell] == material)
        return;
    match->second.tile.blocks[value.cell] = material;
    match->second.dirty = true;
    const Cell cell = cell_at(value.tile, value.cell);
    const Cell adjacent[]{{cell.x + 1, cell.y, cell.z}, {cell.x - 1, cell.y, cell.z}, {cell.x, cell.y + 1, cell.z},
                          {cell.x, cell.y - 1, cell.z}, {cell.x, cell.y, cell.z + 1}, {cell.x, cell.y, cell.z - 1}};
    for (Cell neighbour : adjacent) {
        const Cell key = tile_of(neighbour);
        if (key != value.tile) {
            if (auto other = terrain_.find(key); other != terrain_.end())
                other->second.dirty = true;
        }
    }
}

void Scene::seek(Time time) {
    while (next_change_ > 0 && changes_[next_change_ - 1].time > time) {
        --next_change_;
        change(changes_[next_change_], previous_[next_change_]);
    }
    while (next_change_ < changes_.size() && changes_[next_change_].time <= time) {
        const auto& next = changes_[next_change_];
        previous_[next_change_] = at(cell_at(next.tile, next.cell));
        change(next, next.material);
        ++next_change_;
    }
}

void Scene::mesh(Geometry& geometry) {
    geometry.faces.clear();
    geometry.dirty = false;
    const Cell base = cell_at(geometry.tile.key, 0);
    const std::array origin{base.x, base.y, base.z};
    constexpr int n = kTileSize;
    for (int axis = 0; axis < 3; ++axis) {
        const int u = (axis + 1) % 3, v = (axis + 2) % 3;
        for (int normal : {-1, 1}) {
            for (int slice = 0; slice < n; ++slice) {
                std::array<Material, n * n> visible{};
                for (int j = 0; j < n; ++j) {
                    for (int i = 0; i < n; ++i) {
                        auto position = origin;
                        position[axis] += slice;
                        position[u] += i;
                        position[v] += j;
                        const auto a = geometry.tile.blocks[cell_index({position[0], position[1], position[2]})];
                        if (a == Material::air)
                            continue;
                        position[axis] += normal;
                        const auto b = at({position[0], position[1], position[2]});
                        if (b == Material::air || (a != b && (b == Material::water || b == Material::glass)))
                            visible[j * n + i] = a;
                    }
                }
                // Greedily combine adjacent coplanar faces of the same material.
                for (int j = 0; j < n; ++j) {
                    for (int i = 0; i < n; ++i) {
                        const Material material = visible[j * n + i];
                        if (material == Material::air)
                            continue;
                        int width = 1, height = 1;
                        while (i + width < n && visible[j * n + i + width] == material)
                            ++width;
                        while (j + height < n &&
                               std::all_of(
                                   visible.begin() + (j + height) * n + i,
                                   visible.begin() + (j + height) * n + i + width,
                                   [material](Material value) {
                                       return value == material;
                                   })) {
                            ++height;
                        }
                        auto a = origin;
                        a[axis] += slice + (normal > 0);
                        a[u] += i;
                        a[v] += j;
                        auto b = a, c = a, d = a;
                        b[u] += width;
                        c[u] += width;
                        c[v] += height;
                        d[v] += height;
                        if (normal < 0)
                            std::swap(b, d);
                        geometry.faces.push_back(
                            {{vector(a), vector(b), vector(c), vector(d)},
                             material_color(material, axis, normal,
                                            static_cast<int>(CellHash{}(base)) ^ (i + j + slice))});
                        for (int row = 0; row < height; ++row)
                            std::fill_n(visible.begin() + (j + row) * n + i, width, Material::air);
                    }
                }
            }
        }
    }
}

const Image& Scene::render(const Frame& frame, Camera camera, int width, int height, bool hide_local,
                           bool hide_actors) {
    image_.width = std::clamp(width, 1, 1920);
    image_.height = std::clamp(height, 1, 1080);
    const auto size = static_cast<std::size_t>(image_.width) * image_.height;
    image_.pixels.resize(size);
    depths_.resize(size);
    Raster raster(image_, depths_, camera);
    raster.sky();
    for (auto& [key, geometry] : terrain_) {
        const auto base = cell_at(key, 0);
        const Vec3 middle{base.x + 4.0F, base.y + 4.0F, base.z + 4.0F};
        if (!raster.sees(middle, 8))
            continue;
        if (geometry.dirty)
            mesh(geometry);
        for (const auto& face : geometry.faces)
            raster.quad(face.corners, face.color, true);
    }
    if (!hide_actors) {
        for (const auto& actor : frame.actors) {
            if (actor.id || !hide_local)
                draw_actor(raster, actor, frame.time);
        }
    }
    return image_;
}

}
