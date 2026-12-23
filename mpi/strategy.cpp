#include "strategy.h"

#include <stdexcept>

const std::vector<Strategy>& allStrategies() {
    static const std::vector<Strategy> list = {
        {"block", "chia tĩnh, mỗi tiến trình một khối hàng liên tiếp", 0, renderStaticBlock},
        {"cyclic", "chia tĩnh, các hàng được phát xen kẽ như chia bài", 0, renderStaticCyclic},
        {"master", "chia động, tiến trình 0 phát từng khối --chunk hàng (mặc định 4)", 4,
         renderMasterFixed},
        {"guided", "chia động, khối nhỏ dần đến tối thiểu --chunk hàng (mặc định 1)", 1,
         renderMasterGuided},
        {"steal", "chia động phân tán, hết việc thì xin một nửa của tiến trình khác", 0,
         renderWorkStealing},
    };
    return list;
}

const Strategy& findStrategy(const std::string& name) {
    std::string names;
    for (const Strategy& s : allStrategies()) {
        if (name == s.name) return s;
        names += std::string(names.empty() ? "" : ", ") + s.name;
    }
    throw std::runtime_error("chiến lược không hợp lệ '" + name + "' (có: " + names + ")");
}

MPI_Datatype makeRowType(int width) {
    MPI_Datatype row;
    MPI_Type_contiguous(3 * width, MPI_UNSIGNED_CHAR, &row);
    MPI_Type_commit(&row);
    return row;
}

void waitForOthers(MPI_Comm comm, RankReport& report) {
    double start = MPI_Wtime();
    MPI_Barrier(comm);
    report.idle += MPI_Wtime() - start;
}
