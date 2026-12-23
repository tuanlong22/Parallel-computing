// Chạy mỗi chiến lược rất nhiều lần trên các ảnh tí hon, nơi các tiến trình liên tục hết việc và
// kết thúc sát nhau, để bắt lỗi tranh chấp và lỗi treo. Tham số: số lần lặp.
#include <cstdio>
#include <cstdlib>
#include <sstream>

#include "strategy.h"

int main(int argc, char** argv) {
    MPI_Init(&argc, &argv);
    int rank;
    MPI_Comm_rank(MPI_COMM_WORLD, &rank);
    const int repeats = argc > 1 ? std::atoi(argv[1]) : 100;

    std::istringstream text(
        "camera 0 1 5  0 0.5 0  0 1 0  45\nlight 3 5 4  0.8 0.8 0.8  0.5\n"
        "material f color 0.8 0.8 0.8 checker 0.1 0.1 0.1 1 reflect 0.2\n"
        "material g specular 0.5 50 transparent 0.9 1.5\nplane f 0 0 0 0 1 0\nsphere g 0 0.8 0 0.8\n");
    Scene scene = Scene::parse(text, "stress");
    int wrong = 0;
    for (int i = 0; i < repeats; ++i) {
        RenderConfig cfg;
        cfg.samples = 1;
        cfg.width = 1 + i % 70;   // có cả ảnh hẹp hơn và rộng hơn khoảng kiểm tra hộp thư
        cfg.height = 1 + i % 23;  // có cả ảnh ít hàng hơn số tiến trình
        Renderer renderer(scene, cfg);
        Image expected(cfg.width, cfg.height);
        RenderStats stats;
        renderer.renderRegion({0, 0, cfg.width, cfg.height}, expected.rgb.data(), nullptr, stats);
        for (const Strategy& s : allStrategies()) {
            Image image = rank == 0 ? Image(cfg.width, cfg.height) : Image();
            RankReport report;
            s.run(renderer, MPI_COMM_WORLD, s.defaultChunk, image, report);
            long rows = 0;
            MPI_Reduce(&report.rows, &rows, 1, MPI_LONG, MPI_SUM, 0, MPI_COMM_WORLD);
            if (rank == 0 && (image.rgb != expected.rgb || rows != cfg.height)) {
                ++wrong;
                std::printf("SAI: %s, lần %d, %ld/%d hàng\n", s.name, i, rows, cfg.height);
            }
        }
    }
    MPI_Bcast(&wrong, 1, MPI_INT, 0, MPI_COMM_WORLD);
    MPI_Finalize();
    return wrong ? 1 : 0;
}
