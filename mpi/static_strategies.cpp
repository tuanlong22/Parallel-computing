// Hai cách phân bổ tĩnh: mỗi tiến trình tự suy ra phần việc của mình từ rank và số tiến
// trình, nên không tốn thông điệp nào để chia việc. Truyền thông chỉ có ở bước gom ảnh.
#include <vector>

#include "strategy.h"

// Tiến trình r nhận các hàng [r*H/P, (r+1)*H/P). Số hàng của hai tiến trình bất kỳ lệch nhau
// không quá 1, nhưng khối lượng công việc có thể lệch nhiều vì các hàng nặng nhẹ khác nhau.
void renderStaticBlock(const Renderer& renderer, MPI_Comm comm, int /*chunk*/, Image& image,
                       RankReport& report) {
    int rank, size;
    MPI_Comm_rank(comm, &rank);
    MPI_Comm_size(comm, &size);
    const int width = renderer.config().width, height = renderer.config().height;
    auto firstRow = [&](int r) { return static_cast<int>(static_cast<long long>(r) * height / size); };

    double start = MPI_Wtime();
    Region mine{0, firstRow(rank), width, firstRow(rank + 1)};
    std::vector<std::uint8_t> local(3 * mine.pixels());
    renderer.renderRegion(mine, local.data(), nullptr, report.stats);
    report.rows = mine.height();
    report.tasks = mine.height() > 0;
    report.compute = MPI_Wtime() - start;

    waitForOthers(comm, report);

    // Các khối có thể lệch nhau một hàng nên phải dùng Gatherv thay cho Gather.
    start = MPI_Wtime();
    std::vector<int> counts(size), offsets(size);
    for (int r = 0; r < size; ++r) {
        offsets[r] = firstRow(r);
        counts[r] = firstRow(r + 1) - firstRow(r);
    }
    MPI_Datatype row = makeRowType(width);
    MPI_Gatherv(local.data(), mine.height(), row, image.rgb.data(), counts.data(), offsets.data(),
                row, 0, comm);
    MPI_Type_free(&row);
    report.comm = MPI_Wtime() - start;
}

// Tiến trình r nhận các hàng r, r+P, r+2P, ... Hàng cạnh nhau thường nặng gần bằng nhau,
// nên mỗi tiến trình được chia đều cả vùng nặng lẫn vùng nhẹ của ảnh.
void renderStaticCyclic(const Renderer& renderer, MPI_Comm comm, int /*chunk*/, Image& image,
                        RankReport& report) {
    int rank, size;
    MPI_Comm_rank(comm, &rank);
    MPI_Comm_size(comm, &size);
    const int width = renderer.config().width, height = renderer.config().height;
    const std::size_t rowBytes = 3 * static_cast<std::size_t>(width);
    // Số hàng y < height thỏa mãn y % size == r.
    auto rowCount = [&](int r) { return (height - r + size - 1) / size; };

    double start = MPI_Wtime();
    std::vector<std::uint8_t> local(rowBytes * rowCount(rank));
    for (int y = rank; y < height; y += size) {
        std::uint8_t* out = local.data() + rowBytes * report.rows++;
        renderer.renderRegion({0, y, width, y + 1}, out, nullptr, report.stats);
    }
    report.tasks = report.rows;
    report.compute = MPI_Wtime() - start;

    waitForOthers(comm, report);

    // Các hàng của một tiến trình nằm cách nhau P hàng trong ảnh. Kiểu dữ liệu vector mô tả
    // đúng cách sắp xếp đó, nên MPI ghi thẳng từng hàng vào chỗ mà không cần bộ đệm trung gian.
    start = MPI_Wtime();
    MPI_Datatype row = makeRowType(width);
    std::vector<MPI_Request> requests;
    if (rank == 0) {
        for (int r = 0; r < size && r < height; ++r) {
            MPI_Datatype everyPthRow;
            MPI_Type_vector(rowCount(r), 1, size, row, &everyPthRow);
            MPI_Type_commit(&everyPthRow);
            requests.emplace_back();
            MPI_Irecv(image.rgb.data() + rowBytes * r, 1, everyPthRow, r, 0, comm, &requests.back());
            MPI_Type_free(&everyPthRow);  // MPI chỉ giải phóng thật khi việc nhận đã xong
        }
    }
    // Tiến trình 0 cũng gửi cho chính nó; dùng Isend để không bị deadlock.
    if (rank < height) {
        requests.emplace_back();
        MPI_Isend(local.data(), rowCount(rank), row, 0, 0, comm, &requests.back());
    }
    MPI_Waitall(static_cast<int>(requests.size()), requests.data(), MPI_STATUSES_IGNORE);
    MPI_Type_free(&row);
    report.comm = MPI_Wtime() - start;
}
