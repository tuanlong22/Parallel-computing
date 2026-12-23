#include "summary.h"

#include <cstdio>

void printSceneSummary(const Scene& scene, const Options& opt) {
    const RenderConfig& cfg = opt.config;
    std::printf("Cảnh            : %s\n", opt.scenePath.c_str());
    std::printf("Số vật          : %zu (+ %zu mặt phẳng), %zu đèn\n", scene.prims.size(),
                scene.planes.size(), scene.lights.size());
    std::printf("BVH             : %zu nút, sâu %d\n", scene.bvh.nodeCount(), scene.bvh.depth());
    std::printf("Ảnh             : %d x %d, %d mẫu/pixel, độ sâu %d\n", cfg.width, cfg.height,
                cfg.samples, cfg.maxDepth);
}

void printRayCounts(const RenderStats& stats) {
    std::printf("Số tia          : %llu chính, %llu thứ cấp, %llu bóng\n",
                static_cast<unsigned long long>(stats.primaryRays),
                static_cast<unsigned long long>(stats.secondaryRays),
                static_cast<unsigned long long>(stats.shadowRays));
}
