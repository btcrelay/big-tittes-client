#pragma once

#include <algorithm>
#include <cmath>
#include <type_traits>

namespace bigtittes::engine::sdk::world {

struct Vec3 {
    float x{};
    float y{};
    float z{};

    [[nodiscard]] bool is_finite() const {
        return std::isfinite(x) && std::isfinite(y) && std::isfinite(z);
    }

    [[nodiscard]] constexpr Vec3 operator+() const {
        return *this;
    }
    [[nodiscard]] constexpr Vec3 operator-() const {
        return {-x, -y, -z};
    }

    [[nodiscard]] constexpr Vec3 operator+(const Vec3& other) const {
        return {x + other.x, y + other.y, z + other.z};
    }

    [[nodiscard]] constexpr Vec3 operator-(const Vec3& other) const {
        return {x - other.x, y - other.y, z - other.z};
    }

    [[nodiscard]] constexpr Vec3 operator*(const Vec3& other) const {
        return {x * other.x, y * other.y, z * other.z};
    }

    [[nodiscard]] constexpr Vec3 operator/(const Vec3& other) const {
        return {x / other.x, y / other.y, z / other.z};
    }

    [[nodiscard]] constexpr Vec3 operator*(float scalar) const {
        return {x * scalar, y * scalar, z * scalar};
    }

    [[nodiscard]] constexpr Vec3 operator/(float scalar) const {
        return {x / scalar, y / scalar, z / scalar};
    }

    constexpr Vec3& operator+=(const Vec3& other) {
        x += other.x;
        y += other.y;
        z += other.z;
        return *this;
    }

    constexpr Vec3& operator-=(const Vec3& other) {
        x -= other.x;
        y -= other.y;
        z -= other.z;
        return *this;
    }

    constexpr Vec3& operator*=(const Vec3& other) {
        x *= other.x;
        y *= other.y;
        z *= other.z;
        return *this;
    }

    constexpr Vec3& operator/=(const Vec3& other) {
        x /= other.x;
        y /= other.y;
        z /= other.z;
        return *this;
    }

    constexpr Vec3& operator*=(float scalar) {
        x *= scalar;
        y *= scalar;
        z *= scalar;
        return *this;
    }

    constexpr Vec3& operator/=(float scalar) {
        x /= scalar;
        y /= scalar;
        z /= scalar;
        return *this;
    }

    [[nodiscard]] constexpr bool operator==(const Vec3&) const = default;

    [[nodiscard]] constexpr bool is_zero() const {
        return x == 0.0F && y == 0.0F && z == 0.0F;
    }

    [[nodiscard]] constexpr float dot(const Vec3& other) const {
        return x * other.x + y * other.y + z * other.z;
    }

    [[nodiscard]] constexpr Vec3 cross(const Vec3& other) const {
        return {
            y * other.z - z * other.y,
            z * other.x - x * other.z,
            x * other.y - y * other.x,
        };
    }

    [[nodiscard]] constexpr float length_squared() const {
        return dot(*this);
    }

    [[nodiscard]] float length() const {
        return std::sqrt(length_squared());
    }

    [[nodiscard]] constexpr float horizontal_length_squared() const {
        return x * x + z * z;
    }

    [[nodiscard]] float horizontal_length() const {
        return std::sqrt(horizontal_length_squared());
    }

    [[nodiscard]] constexpr float distance_squared(const Vec3& other) const {
        return (*this - other).length_squared();
    }

    [[nodiscard]] float distance(const Vec3& other) const {
        return std::sqrt(distance_squared(other));
    }

    [[nodiscard]] constexpr float horizontal_distance_squared(const Vec3& other) const {
        const auto difference = *this - other;
        return difference.horizontal_length_squared();
    }

    [[nodiscard]] float horizontal_distance(const Vec3& other) const {
        return std::sqrt(horizontal_distance_squared(other));
    }

    [[nodiscard]] Vec3 normalized() const {
        const auto magnitude = length();
        return magnitude == 0.0F ? Vec3{} : *this / magnitude;
    }

    float normalize() {
        const auto magnitude = length();
        if (magnitude != 0.0F)
            *this /= magnitude;
        return magnitude;
    }

    [[nodiscard]] constexpr Vec3 lerp(const Vec3& other, float amount) const {
        return *this + (other - *this) * amount;
    }

    [[nodiscard]] constexpr Vec3 min(const Vec3& other) const {
        return {
            std::min(x, other.x),
            std::min(y, other.y),
            std::min(z, other.z),
        };
    }

    [[nodiscard]] constexpr Vec3 max(const Vec3& other) const {
        return {
            std::max(x, other.x),
            std::max(y, other.y),
            std::max(z, other.z),
        };
    }

    [[nodiscard]] Vec3 floor() const {
        return {std::floor(x), std::floor(y), std::floor(z)};
    }

    [[nodiscard]] Vec3 ceil() const {
        return {std::ceil(x), std::ceil(y), std::ceil(z)};
    }

    [[nodiscard]] Vec3 round() const {
        return {std::round(x), std::round(y), std::round(z)};
    }

    [[nodiscard]] Vec3 abs() const {
        return {std::fabs(x), std::fabs(y), std::fabs(z)};
    }
};

[[nodiscard]] constexpr Vec3 operator*(float scalar, const Vec3& value) {
    return value * scalar;
}

static_assert(sizeof(Vec3) == 0xC);
static_assert(std::is_standard_layout_v<Vec3>);

}
