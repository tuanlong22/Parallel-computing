// Các hình cơ bản và phép thử giao với tia.
#pragma once
#include "ray.h"

// Hộp bao có các cạnh song song với trục tọa độ.
struct Aabb {
    Vec3 lo{kInfinity, kInfinity, kInfinity};
    Vec3 hi{-kInfinity, -kInfinity, -kInfinity};

    void expand(const Vec3& p) { lo = minVec(lo, p); hi = maxVec(hi, p); }
    void expand(const Aabb& b) { lo = minVec(lo, b.lo); hi = maxVec(hi, b.hi); }
    Vec3 center() const { return (lo + hi) * 0.5; }
    double area() const;

    // Tia có đi qua hộp trong khoảng (0, tMax) không; tNear là khoảng cách tới điểm vào.
    bool intersect(const Ray& ray, const Vec3& invDir, double tMax, double& tNear) const;
};

enum class PrimType { Sphere, Triangle };

// Dùng một struct phẳng (không con trỏ, không hàm ảo) để mảng vật nằm liền nhau trong bộ nhớ.
struct Primitive {
    PrimType type = PrimType::Sphere;
    int material = 0;
    Vec3 a, b, c;       // hình cầu: a là tâm; tam giác: ba đỉnh
    double radius = 0;  // chỉ dùng cho hình cầu

    static Primitive sphere(const Vec3& center, double radius, int material);
    static Primitive triangle(const Vec3& a, const Vec3& b, const Vec3& c, int material);

    Aabb bounds() const;
    // Trả về true và cập nhật hit nếu có giao điểm trong khoảng (kEpsilon, hit.t).
    bool intersect(const Ray& ray, Hit& hit) const;
};

// Mặt phẳng vô hạn: không có hộp bao nên được thử riêng, không đưa vào BVH.
struct Plane {
    Vec3 point;
    Vec3 normal;
    int material = 0;
    bool intersect(const Ray& ray, Hit& hit) const;
};
