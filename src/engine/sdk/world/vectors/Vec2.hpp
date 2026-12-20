#pragma once

#include <algorithm>
#include <cmath>
#include <type_traits>

namespace bigtittes::engine::sdk::world {

struct Vec2 {
    float x{};
    float y{};

    [[nodiscard]] constexpr Vec2 operator+() const {
        return *this;
    }
    [[nodiscard]] constexpr Vec2 operator-() const {
        return {-x, -y};
    }

    [[nodiscard]] constexpr Vec2 operator+(const Vec2& other) const {
        return {x + other.x, y + other.y};
    }

    [[nodiscard]] constexpr Vec2 operator-(const Vec2& other) const {
        return {x - other.x, y - other.y};
    }

    [[nodiscard]] constexpr Vec2 operator*(const Vec2& other) const {
        return {x * other.x, y * other.y};
    }

    [[nodiscard]] constexpr Vec2 operator/(const Vec2& other) const {
        return {x / other.x, y / other.y};
    }

    [[nodiscard]] constexpr Vec2 operator*(float scalar) const {
        return {x * scalar, y * scalar};
    }

    [[nodiscard]] constexpr Vec2 operator/(float scalar) const {
        return {x / scalar, y / scalar};
    }

    constexpr Vec2& operator+=(const Vec2& other) {
        x += other.x;
        y += other.y;
        return *this;
    }

    constexpr Vec2& operator-=(const Vec2& other) {
        x -= other.x;
        y -= other.y;
        return *this;
    }

    constexpr Vec2& operator*=(const Vec2& other) {
        x *= other.x;
        y *= other.y;
        return *this;
    }

    constexpr Vec2& operator/=(const Vec2& other) {
        x /= other.x;
        y /= other.y;
        return *this;
    }

    constexpr Vec2& operator*=(float scalar) {
        x *= scalar;
        y *= scalar;
        return *this;
    }

    constexpr Vec2& operator/=(float scalar) {
        x /= scalar;
        y /= scalar;
        return *this;
    }

    [[nodiscard]] constexpr bool operator==(const Vec2&) const = default;

    [[nodiscard]] constexpr bool is_zero() const {
        return x == 0.0F && y == 0.0F;
    }

    [[nodiscard]] constexpr float dot(const Vec2& other) const {
        return x * other.x + y * other.y;
    }

    [[nodiscard]] constexpr float cross(const Vec2& other) const {
        return x * other.y - y * other.x;
    }

    [[nodiscard]] constexpr float length_squared() const {
        return dot(*this);
    }

    [[nodiscard]] float length() const {
        return std::sqrt(length_squared());
    }

    [[nodiscard]] constexpr float distance_squared(const Vec2& other) const {
        return (*this - other).length_squared();
    }

    [[nodiscard]] float distance(const Vec2& other) const {
        return std::sqrt(distance_squared(other));
    }

    [[nodiscard]] Vec2 normalized() const {
        const auto magnitude = length();
        return magnitude == 0.0F ? Vec2{} : *this / magnitude;
    }

    float normalize() {
        const auto magnitude = length();
        if (magnitude != 0.0F)
            *this /= magnitude;
        return magnitude;
    }

    [[nodiscard]] constexpr Vec2 lerp(const Vec2& other, float amount) const {
        return *this + (other - *this) * amount;
    }

    [[nodiscard]] constexpr Vec2 min(const Vec2& other) const {
        return {std::min(x, other.x), std::min(y, other.y)};
    }

    [[nodiscard]] constexpr Vec2 max(const Vec2& other) const {
        return {std::max(x, other.x), std::max(y, other.y)};
    }

    [[nodiscard]] Vec2 floor() const {
        return {std::floor(x), std::floor(y)};
    }

    [[nodiscard]] Vec2 ceil() const {
        return {std::ceil(x), std::ceil(y)};
    }

    [[nodiscard]] Vec2 round() const {
        return {std::round(x), std::round(y)};
    }

    [[nodiscard]] Vec2 abs() const {
        return {std::fabs(x), std::fabs(y)};
    }
};

[[nodiscard]] constexpr Vec2 operator*(float scalar, const Vec2& value) {
    return value * scalar;
}

static_assert(sizeof(Vec2) == 0x8);
static_assert(std::is_standard_layout_v<Vec2>);

}
