#include "geometry.h"

#include <utility>

double Aabb::area() const {
    Vec3 d = hi - lo;
    if (d.x < 0) return 0;  // hộp rỗng
    return 2 * (d.x * d.y + d.y * d.z + d.z * d.x);
}

// Phương pháp "slab": giao của ba khoảng t ứng với ba cặp mặt song song.
bool Aabb::intersect(const Ray& ray, const Vec3& invDir, double tMax, double& tNear) const {
    double t0 = 0, t1 = tMax;
    for (int axis = 0; axis < 3; ++axis) {
        double inv = invDir[axis];
        double a = (lo[axis] - ray.origin[axis]) * inv;
        double b = (hi[axis] - ray.origin[axis]) * inv;
        if (inv < 0) std::swap(a, b);
        // Viết theo dạng này để NaN (0 * vô cực) bị bỏ qua thay vì loại nhầm hộp.
        if (a > t0) t0 = a;
        if (b < t1) t1 = b;
        if (t0 > t1) return false;
    }
    tNear = t0;
    return true;
}

Primitive Primitive::sphere(const Vec3& center, double radius, int material) {
    Primitive p;
    p.type = PrimType::Sphere;
    p.material = material;
    p.a = center;
    p.radius = radius;
    return p;
}

Primitive Primitive::triangle(const Vec3& a, const Vec3& b, const Vec3& c, int material) {
    Primitive p;
    p.type = PrimType::Triangle;
    p.material = material;
    p.a = a;
    p.b = b;
    p.c = c;
    return p;
}

Aabb Primitive::bounds() const {
    Aabb box;
    if (type == PrimType::Sphere) {
        Vec3 r{radius, radius, radius};
        box.expand(a - r);
        box.expand(a + r);
    } else {
        box.expand(a);
        box.expand(b);
        box.expand(c);
    }
    return box;
}

// Giải |o + t*d - c|^2 = r^2, là phương trình bậc hai theo t (với |d| = 1).
static bool intersectSphere(const Primitive& s, const Ray& ray, Hit& hit) {
    Vec3 oc = ray.origin - s.a;
    double halfB = dot(oc, ray.dir);
    double disc = halfB * halfB - (dot(oc, oc) - s.radius * s.radius);
    if (disc < 0) return false;
    double root = std::sqrt(disc);
    double t = -halfB - root;
    if (t <= kEpsilon) t = -halfB + root;  // gốc tia nằm trong hình cầu
    if (t <= kEpsilon || t >= hit.t) return false;
    hit.t = t;
    hit.normal = (ray.at(t) - s.a) * (1.0 / s.radius);
    hit.material = s.material;
    return true;
}

// Thuật toán Moller - Trumbore: tìm t và tọa độ trọng tâm (u, v) của giao điểm.
static bool intersectTriangle(const Primitive& tri, const Ray& ray, Hit& hit) {
    Vec3 e1 = tri.b - tri.a, e2 = tri.c - tri.a;
    Vec3 p = cross(ray.dir, e2);
    double det = dot(e1, p);
    if (std::fabs(det) < 1e-14) return false;  // tia song song với tam giác
    double inv = 1.0 / det;
    Vec3 s = ray.origin - tri.a;
    double u = dot(s, p) * inv;
    if (u < 0 || u > 1) return false;
    Vec3 q = cross(s, e1);
    double v = dot(ray.dir, q) * inv;
    if (v < 0 || u + v > 1) return false;
    double t = dot(e2, q) * inv;
    if (t <= kEpsilon || t >= hit.t) return false;
    hit.t = t;
    hit.normal = normalize(cross(e1, e2));
    hit.material = tri.material;
    return true;
}

bool Primitive::intersect(const Ray& ray, Hit& hit) const {
    return type == PrimType::Sphere ? intersectSphere(*this, ray, hit)
                                    : intersectTriangle(*this, ray, hit);
}

bool Plane::intersect(const Ray& ray, Hit& hit) const {
    double denom = dot(normal, ray.dir);
    if (std::fabs(denom) < 1e-12) return false;
    double t = dot(point - ray.origin, normal) / denom;
    if (t <= kEpsilon || t >= hit.t) return false;
    hit.t = t;
    hit.normal = normal;
    hit.material = material;
    return true;
}
