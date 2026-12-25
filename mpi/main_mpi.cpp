// Bản song song MPI. Ví dụ: mpirun -np 4 bin/render_mpi scenes/flake.scene --strategy cyclic
#include <mpi.h>

#include <cstdio>
#include <fstream>
#include <sstream>
#include <stdexcept>

#include "options.h"
#include "report.h"
#include "strategy.h"
#include "summary.h"

namespace {

struct MpiOptions {
    Options common;
    std::string strategy = "block";
    int chunk = 0;  // 0: dùng giá trị mặc định của chiến lược
};

// Tách các tham số riêng của bản MPI ra, phần còn lại dùng chung bộ đọc tham số với bản tuần tự.
MpiOptions parseMpiOptions(int argc, char** argv) {
    MpiOptions opt;
    std::vector<char*> rest;
    for (int i = 0; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg != "--strategy" && arg != "--chunk") {
            rest.push_back(argv[i]);
            continue;
        }
        if (i + 1 >= argc) throw std::runtime_error("thiếu giá trị sau " + arg);
        const std::string value = argv[++i];
        if (arg == "--strategy") opt.strategy = value;
        else opt.chunk = parseInt(arg, value, 1, 16384);
    }
    opt.common = parseOptions(static_cast<int>(rest.size()), rest.data());
    if (!opt.common.heatmapPath.empty())
        throw std::runtime_error("--heatmap chỉ có ở render_seq (bản đồ không phụ thuộc cách chia việc)");
    return opt;
}

void printHelp(const char* program) {
    std::fputs(usage(program).c_str(), stdout);
    std::printf("  --chunk <n>       số hàng mỗi khối, chỉ dùng cho cách chia động master\n");
    std::printf("  --strategy <tên>  cách chia việc (mặc định block):\n");
    for (const Strategy& s : allStrategies()) std::printf("      %-8s %s\n", s.name, s.description);
}

// Chỉ tiến trình 0 đọc đĩa, rồi phát nội dung file cho các tiến trình khác. Nhờ vậy file cảnh
// chỉ cần có trên một máy nếu sau này chạy trên cluster.
std::string broadcastFile(const std::string& path, int rank) {
    std::string text;
    long long size = -1;  // -1 báo cho mọi tiến trình biết là không đọc được file
    if (rank == 0) {
        std::ifstream in(path, std::ios::binary);
        std::ostringstream buffer;
        if (in && buffer << in.rdbuf()) {
            text = buffer.str();
            size = static_cast<long long>(text.size());
        }
    }
    MPI_Bcast(&size, 1, MPI_LONG_LONG, 0, MPI_COMM_WORLD);
    if (size < 0) throw std::runtime_error("không đọc được file cảnh (hoặc file rỗng): " + path);
    text.resize(static_cast<std::size_t>(size));
    MPI_Bcast(&text[0], static_cast<int>(size), MPI_CHAR, 0, MPI_COMM_WORLD);
    return text;
}

void run(const MpiOptions& opt, int rank, int size) {
    const RenderConfig& cfg = opt.common.config;
    const Strategy& strategy = findStrategy(opt.strategy);
    if (opt.chunk > 0 && strategy.defaultChunk == 0)
        throw std::runtime_error("chiến lược " + opt.strategy + " không dùng --chunk");
    const int chunk = opt.chunk > 0 ? opt.chunk : strategy.defaultChunk;

    MPI_Barrier(MPI_COMM_WORLD);
    double t0 = MPI_Wtime();
    std::istringstream text(broadcastFile(opt.common.scenePath, rank));
    Scene scene = Scene::parse(text, opt.common.scenePath);
    Renderer renderer(scene, cfg);
    Image image = rank == 0 ? Image(cfg.width, cfg.height) : Image();

    // Cùng xuất phát, và dừng đồng hồ khi tiến trình 0 đã có đủ ảnh: đây là T song song.
    MPI_Barrier(MPI_COMM_WORLD);
    double t1 = MPI_Wtime();
    RankReport mine;
    strategy.run(renderer, MPI_COMM_WORLD, chunk, image, mine);
    double t2 = MPI_Wtime();

    RenderStats total = reduceStats(mine.stats, MPI_COMM_WORLD);
    std::vector<RankReport> reports = gatherReports(mine, MPI_COMM_WORLD);
    if (rank != 0) return;

    printSceneSummary(scene, opt.common);
    printRayCounts(total);
    std::printf("Chiến lược      : %s, %d tiến trình", strategy.name, size);
    if (chunk > 0) std::printf(", khối %d hàng", chunk);
    std::printf("\n");
    printReports(reports);
    std::printf("Đọc cảnh + BVH  : %.3f s\n", t1 - t0);
    std::printf("Kết xuất        : %.3f s (%.2f triệu tia/s)\n", t2 - t1, total.totalRays() / (t2 - t1) / 1e6);
    std::printf("Mã kiểm tra ảnh : %016llx\n", static_cast<unsigned long long>(image.checksum()));
    if (!opt.common.outputPath.empty()) image.save(opt.common.outputPath);
}

}  // namespace

int main(int argc, char** argv) {
    MPI_Init(&argc, &argv);
    int rank, size, exitCode = 0;
    MPI_Comm_rank(MPI_COMM_WORLD, &rank);
    MPI_Comm_size(MPI_COMM_WORLD, &size);
    try {
        MpiOptions opt = parseMpiOptions(argc, argv);
        if (!opt.common.help) run(opt, rank, size);
        else if (rank == 0) printHelp(argv[0]);
    } catch (const std::runtime_error& e) {
        // Lỗi do người dùng (tham số, file cảnh) xảy ra giống nhau ở mọi tiến trình; lỗi ghi ảnh
        // chỉ có ở tiến trình 0 nhưng sau thông điệp cuối cùng. Cả hai đều kết thúc bình thường được.
        if (rank == 0) std::fprintf(stderr, "Lỗi: %s\nDùng --help để xem hướng dẫn.\n", e.what());
        exitCode = 1;
    } catch (const std::exception& e) {
        // Lỗi bất ngờ ở một tiến trình (ví dụ hết bộ nhớ): dừng tất cả, nếu không các tiến
        // trình còn lại sẽ chờ mãi mãi.
        std::fprintf(stderr, "Lỗi ở tiến trình %d: %s\n", rank, e.what());
        MPI_Abort(MPI_COMM_WORLD, 2);
    }
    MPI_Finalize();
    return exitCode;
}
