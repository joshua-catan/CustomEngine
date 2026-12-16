#pragma once

struct Vector3
{
    float x = 0, y = 0, z = 0;
    constexpr Vector3() = default;
    constexpr Vector3(float x,float y,float z) : x(x),y(y),z(z) {}
    Vector3 operator+(Vector3 v) const { return {x+v.x, y+v.y, z+v.z}; }
    Vector3 operator-(Vector3 v) const { return {x-v.x, y-v.y, z-v.z}; }
    Vector3 operator*(float k) const { return {x*k, y*k, z*k}; }
    Vector3& operator+=(Vector3 v) { return *this = *this + v; }
    bool operator!=(Vector3 v) const { return x != v.x || y != v.y || z != v.z; }
};
