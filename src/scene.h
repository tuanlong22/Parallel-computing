// Mô tả cảnh: camera, đèn, vật liệu, vật thể; và bộ đọc file .scene.
#pragma once
#include <iosfwd>
#include <string>
#include <vector>

#include "bvh.h"
#include "geometry.h"

struct Camera {
    Vec3 eye{0, 1, 5};
    Vec3 lookAt{0, 0, 0};
    Vec3 up{0, 1, 0};
    double fovDegrees = 45;  // góc nhìn theo chiều dọc
};

struct Light {
    Vec3 position;
    Vec3 color;
    double radius = 0;  // > 0: đèn hình cầu, tạo bóng mờ ở viền
};

struct Material {
    Vec3 color{0.8, 0.8, 0.8};
    Vec3 color2;              // màu thứ hai của họa tiết bàn cờ
    double checkerSize = 0;   // 0: không có họa tiết
    double specular = 0;      // cường độ đốm sáng (mô hình Blinn - Phong)
    double shininess = 32;
    double reflect = 0;       // phần ánh sáng phản xạ gương
    double transparent = 0;   // phần ánh sáng truyền qua
    double ior = 1.5;         // chiết suất

    Vec3 colorAt(const Vec3& p) const;
};

class Scene {
public:
    // Ném std::runtime_error kèm số dòng nếu file sai cú pháp.
    static Scene load(const std::string& path);
    static Scene parse(std::istream& in, const std::string& name);

    bool closestHit(const Ray& ray, Hit& hit, RenderStats& stats) const;
    double transmittance(const Ray& ray, double tMax, RenderStats& stats) const;
    Vec3 background(const Vec3& dir) const;

    Camera camera;
    Vec3 ambient{0.1, 0.1, 0.1};
    Vec3 skyBottom{1, 1, 1};
    Vec3 skyTop{0.4, 0.6, 1.0};
    std::vector<Light> lights;
    std::vector<Material> materials;
    std::vector<Primitive> prims;
    std::vector<Plane> planes;
    Bvh bvh;

private:
    // Dựng BVH và bảng độ trong suốt sau khi đã đọc xong mọi vật.
    void finalize();
    std::vector<double> transparency_;
};
