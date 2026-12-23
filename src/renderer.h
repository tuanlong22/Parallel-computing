// Bộ kết xuất: tính màu của một vùng ảnh hình chữ nhật.
//
// renderRegion không dùng biến toàn cục và mỗi pixel độc lập với các pixel khác, nên một
// vùng ảnh chính là một "tác vụ" (task). Bản tuần tự gọi hàm này một lần cho cả ảnh, các bản
// MPI sẽ gọi cho từng khối mà tiến trình được giao.
#pragma once
#include <cstdint>
#include <vector>

#include "scene.h"

struct RenderConfig {
    int width = 800;
    int height = 600;
    int samples = 4;   // số tia trên mỗi pixel (khử răng cưa, bóng mờ)
    int maxDepth = 6;  // số lần phản xạ/khúc xạ tối đa
};

// Vùng ảnh gồm các pixel có x0 <= x < x1, y0 <= y < y1.
struct Region {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    int width() const { return x1 - x0; }
    int height() const { return y1 - y0; }
    std::size_t pixels() const { return static_cast<std::size_t>(width()) * height(); }
};

class Renderer {
public:
    Renderer(const Scene& scene, const RenderConfig& config);

    // rgb có 3 * region.pixels() byte, lưu theo hàng của vùng (không phải của cả ảnh).
    // Nếu cost khác nullptr, ghi thêm khối lượng công việc của từng pixel.
    void renderRegion(const Region& region, std::uint8_t* rgb, std::uint32_t* cost,
                      RenderStats& stats) const;

    const RenderConfig& config() const { return config_; }

private:
    Vec3 renderPixel(int x, int y, RenderStats& stats) const;
    Vec3 trace(const Ray& ray, int depth, class Rng& rng, RenderStats& stats) const;
    Vec3 directLight(const Vec3& p, const Vec3& normal, const Vec3& viewDir, const Material& m,
                     const Vec3& color, class Rng& rng, RenderStats& stats, Vec3& specular) const;

    const Scene& scene_;
    RenderConfig config_;
    Vec3 forward_, right_, up_;  // hệ trục của camera, đã nhân với kích thước khung nhìn
};
