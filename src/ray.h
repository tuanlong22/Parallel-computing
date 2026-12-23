// Tia, thông tin giao điểm và bộ đếm khối lượng công việc.
#pragma once
#include <cstdint>
#include <limits>

#include "vec3.h"

constexpr double kInfinity = std::numeric_limits<double>::infinity();
// Dịch gốc tia thứ cấp ra khỏi bề mặt để tia không cắt lại chính bề mặt đó.
constexpr double kEpsilon = 1e-6;

struct Ray {
    Vec3 origin;
    Vec3 dir;  // luôn được chuẩn hóa
    Vec3 at(double t) const { return origin + dir * t; }
};

struct Hit {
    double t = kInfinity;
    Vec3 normal;  // pháp tuyến hình học, hướng ra ngoài vật
    int material = -1;
};

// Đếm số thao tác thay vì đo giờ: kết quả giống nhau ở mọi lần chạy, nên dùng được
// để so sánh mức mất cân bằng tải giữa các cách chia việc.
struct RenderStats {
    std::uint64_t primaryRays = 0;    // tia từ camera
    std::uint64_t secondaryRays = 0;  // tia phản xạ và khúc xạ
    std::uint64_t shadowRays = 0;     // tia kiểm tra bóng đổ
    std::uint64_t nodeVisits = 0;     // số nút BVH đã duyệt
    std::uint64_t primTests = 0;      // số phép thử giao tia - vật

    std::uint64_t totalRays() const { return primaryRays + secondaryRays + shadowRays; }
    std::uint64_t work() const { return totalRays() + nodeVisits + primTests; }
    RenderStats& operator+=(const RenderStats& o) {
        primaryRays += o.primaryRays;
        secondaryRays += o.secondaryRays;
        shadowRays += o.shadowRays;
        nodeVisits += o.nodeVisits;
        primTests += o.primTests;
        return *this;
    }
};
