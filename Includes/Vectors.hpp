#pragma once
#include <cmath>

struct Vector2 {
    float x, y;

    Vector2() : x(0), y(0) {}
    Vector2(float x, float y) : x(x), y(y) {}

    Vector2 operator+(const Vector2& o) const { return { x + o.x, y + o.y }; }
    Vector2 operator-(const Vector2& o) const { return { x - o.x, y - o.y }; }
    Vector2 operator*(float s)          const { return { x * s,  y * s  }; }
    Vector2 operator/(float s)          const { return { x / s,  y / s  }; }
    Vector2& operator+=(const Vector2& o) { x += o.x; y += o.y; return *this; }
    Vector2& operator-=(const Vector2& o) { x -= o.x; y -= o.y; return *this; }

    float Length()   const { return std::sqrt(x * x + y * y); }
    float SqrLength()const { return x * x + y * y; }

    static float Distance(const Vector2& a, const Vector2& b) {
        float dx = a.x - b.x, dy = a.y - b.y;
        return std::sqrt(dx * dx + dy * dy);
    }
};

struct Vector3 {
    float x, y, z;

    Vector3() : x(0), y(0), z(0) {}
    Vector3(float x, float y, float z) : x(x), y(y), z(z) {}

    Vector3 operator+(const Vector3& o) const { return { x + o.x, y + o.y, z + o.z }; }
    Vector3 operator-(const Vector3& o) const { return { x - o.x, y - o.y, z - o.z }; }
    Vector3 operator*(float s)          const { return { x * s,  y * s,  z * s  }; }
    Vector3 operator/(float s)          const { return { x / s,  y / s,  z / s  }; }
    Vector3& operator+=(const Vector3& o) { x += o.x; y += o.y; z += o.z; return *this; }
    Vector3& operator-=(const Vector3& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }

    float Length()   const { return std::sqrt(x * x + y * y + z * z); }
    float SqrLength()const { return x * x + y * y + z * z; }

    Vector2 ToVector2() const { return { x, y }; }

    static float Distance(const Vector3& a, const Vector3& b) {
        float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
        return std::sqrt(dx * dx + dy * dy + dz * dz);
    }
};

struct Color {
    float r, g, b,a ;

    Color() : r(0), g(0), b(0), a(0) {}
    Color(float r, float g, float b,float a) : r(r), g(g), b(b), a(a) {}

    
};

struct Quaternion {
    float x, y, z, w;

    Quaternion() : x(0), y(0), z(0), w(0) {}
    Quaternion(float x, float y, float z, float w) : x(x), y(y), z(z), w(w) {}

    
};

inline Vector3 vec3_cross(Vector3 a, Vector3 b) {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}

inline float vec3_length(Vector3 v) {
    return sqrtf(v.x * v.x + v.y * v.y + v.z * v.z);
}

inline Vector3 vec3_normalize(Vector3 v) {
    float len = vec3_length(v);
    if (len > 0.0f) return { v.x / len, v.y / len, v.z / len };
    return { 0, 0, 0 };
}
