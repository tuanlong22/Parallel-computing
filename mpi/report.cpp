#include "report.h"

#include <algorithm>
#include <cstdio>

RenderStats reduceStats(const RenderStats& mine, MPI_Comm comm) {
    const std::uint64_t in[5] = {mine.primaryRays, mine.secondaryRays, mine.shadowRays,
                                 mine.nodeVisits, mine.primTests};
    std::uint64_t out[5] = {};
    MPI_Reduce(in, out, 5, MPI_UINT64_T, MPI_SUM, 0, comm);
    RenderStats total;
    total.primaryRays = out[0];
    total.secondaryRays = out[1];
    total.shadowRays = out[2];
    total.nodeVisits = out[3];
    total.primTests = out[4];
    return total;
}

std::vector<RankReport> gatherReports(const RankReport& mine, MPI_Comm comm) {
    int size;
    MPI_Comm_size(comm, &size);
    // RankReport là khối dữ liệu phẳng và mọi tiến trình chạy cùng một file thực thi, nên có
    // thể gửi nguyên các byte. Cụm máy khác kiến trúc sẽ cần MPI_Type_create_struct.
    std::vector<RankReport> all(size);
    MPI_Gather(&mine, sizeof(RankReport), MPI_BYTE, all.data(), sizeof(RankReport), MPI_BYTE, 0, comm);
    return all;
}

Imbalance measureImbalance(const std::vector<RankReport>& reports) {
    // Master không tính pixel nên không đưa vào phép so giữa các tiến trình tính.
    double sumTime = 0, maxTime = 0, sumWork = 0, maxWork = 0, workers = 0;
    for (const RankReport& r : reports) {
        if (!r.worker) continue;
        double work = static_cast<double>(r.stats.work());
        sumTime += r.compute;
        maxTime = std::max(maxTime, r.compute);
        sumWork += work;
        maxWork = std::max(maxWork, work);
        ++workers;
    }
    return {maxWork * workers / sumWork, maxTime * workers / sumTime};
}

void printReports(const std::vector<RankReport>& reports) {
    double sumWork = 0;
    for (const RankReport& r : reports) sumWork += static_cast<double>(r.stats.work());

    // Tên cột viết không dấu để các cột thẳng hàng trên mọi terminal.
    std::printf("\n%5s %8s %8s %8s %10s %10s %10s\n", "rank", "so khoi", "so hang", "% viec",
                "tinh (s)", "cho (s)", "truyen (s)");
    for (std::size_t i = 0; i < reports.size(); ++i) {
        const RankReport& r = reports[i];
        std::printf("%5zu %8ld %8ld %8.1f %10.3f %10.3f %10.3f%s\n", i, r.tasks, r.rows,
                    100.0 * static_cast<double>(r.stats.work()) / sumWork, r.compute, r.idle, r.comm,
                    r.worker ? "" : "  (master)");
    }
    // Hai số lệch nhau khi các nhân CPU có tốc độ khác nhau.
    Imbalance imbalance = measureImbalance(reports);
    std::printf("\nMất cân bằng    : %.2f theo khối lượng việc, %.2f theo thời gian (lớn nhất / trung bình)\n",
                imbalance.work, imbalance.time);
}
