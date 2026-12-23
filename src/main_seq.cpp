// Bản tuần tự: mốc so sánh để tính speedup và để kiểm tra kết quả của các bản MPI.
#include <chrono>
#include <cstdio>
#include <exception>

#include "image.h"
#include "options.h"
#include "renderer.h"
#include "scene.h"
#include "summary.h"

namespace {

double now() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

void run(const Options& opt) {
    const RenderConfig& cfg = opt.config;

    double t0 = now();
    Scene scene = Scene::load(opt.scenePath);
    double t1 = now();

    Renderer renderer(scene, cfg);
    Image image(cfg.width, cfg.height);
    Region full{0, 0, cfg.width, cfg.height};
    std::vector<std::uint32_t> cost(opt.heatmapPath.empty() ? 0 : full.pixels());
    RenderStats stats;
    renderer.renderRegion(full, image.rgb.data(), cost.empty() ? nullptr : cost.data(), stats);
    double t2 = now();

    if (!opt.outputPath.empty()) image.save(opt.outputPath);
    if (!cost.empty()) makeHeatmap(cost, cfg.width, cfg.height).save(opt.heatmapPath);

    printSceneSummary(scene, opt);
    printRayCounts(stats);
    std::printf("Đọc cảnh + BVH  : %.3f s\n", t1 - t0);
    std::printf("Kết xuất        : %.3f s (%.2f triệu tia/s)\n", t2 - t1,
                stats.totalRays() / (t2 - t1) / 1e6);
    std::printf("Mã kiểm tra ảnh : %016llx\n", static_cast<unsigned long long>(image.checksum()));
}

}  // namespace

int main(int argc, char** argv) {
    try {
        Options opt = parseOptions(argc, argv);
        if (opt.help) {
            std::fputs(usage(argv[0]).c_str(), stdout);
            return 0;
        }
        run(opt);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Lỗi: %s\nDùng --help để xem hướng dẫn.\n", e.what());
        return 1;
    }
    return 0;
}
