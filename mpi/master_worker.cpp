// Phân bổ động tập trung (master - worker).
//
// Tiến trình 0 (master) giữ danh sách hàng chưa tính và không tự tính pixel nào. Các tiến
// trình còn lại (worker) lặp lại: xin việc, tính, trả kết quả. Tiến trình nào nhanh hoặc gặp
// phần ảnh nhẹ sẽ quay lại xin sớm hơn nên tự nhiên nhận được nhiều việc hơn.
//
// Giao thức:
//   worker -> master  kTagResult  các hàng vừa tính xong. Thông điệp này cũng là lời xin việc
//                                 mới, nên mỗi khối chỉ tốn một thông điệp mỗi chiều. Lần đầu
//                                 chưa có kết quả thì gửi thông điệp rỗng.
//   master -> worker  kTagWork    Chunk cần tính; count = 0 nghĩa là đã hết việc.
#include <algorithm>
#include <vector>

#include "strategy.h"

namespace {

constexpr int kMaster = 0;
constexpr int kTagResult = 1;
constexpr int kTagWork = 2;

struct Chunk {
    int first = 0;  // hàng đầu tiên
    int count = 0;  // số hàng
};

// Quy tắc chọn kích thước khối tiếp theo; kết quả được cắt lại nếu vượt quá số hàng còn lại.
using ChunkRule = int (*)(int remaining, int workers, int chunk);

int fixedRule(int, int, int chunk) { return chunk; }

// Khối đầu lớn để ít thông điệp, khối cuối nhỏ để các worker xong gần như cùng lúc.
// Chia cho 2 * workers thay vì workers: nếu một khối lớn rơi đúng vào vùng nặng của ảnh thì
// một nửa phần chia đều vẫn còn đủ việc phía sau để các worker khác bù lại.
int guidedRule(int remaining, int workers, int chunk) {
    return std::max(chunk, remaining / (2 * workers));
}

void runMaster(MPI_Comm comm, MPI_Datatype row, int width, int height, int chunk, ChunkRule rule,
               Image& image, RankReport& report) {
    int size;
    MPI_Comm_size(comm, &size);
    const std::size_t rowBytes = 3 * static_cast<std::size_t>(width);
    std::vector<Chunk> assigned(size);  // khối mà mỗi worker đang giữ
    int nextRow = 0;
    int activeWorkers = size - 1;

    while (activeWorkers > 0) {
        // Probe cho biết ai gửi trước khi nhận, nhờ đó nhận thẳng dữ liệu vào đúng vị trí của
        // khối trong ảnh mà không cần bộ đệm trung gian.
        double t0 = MPI_Wtime();
        MPI_Status status;
        MPI_Probe(MPI_ANY_SOURCE, kTagResult, comm, &status);
        double t1 = MPI_Wtime();
        const int worker = status.MPI_SOURCE;
        Chunk& c = assigned[worker];
        MPI_Recv(image.rgb.data() + rowBytes * c.first, c.count, row, worker, kTagResult, comm,
                 MPI_STATUS_IGNORE);

        int remaining = height - nextRow;
        int count = remaining > 0 ? std::min(remaining, rule(remaining, size - 1, chunk)) : 0;
        c = {remaining > 0 ? nextRow : 0, count};
        nextRow += count;
        if (count == 0) --activeWorkers;
        MPI_Send(&c, 2, MPI_INT, worker, kTagWork, comm);

        report.idle += t1 - t0;
        report.comm += MPI_Wtime() - t1;
    }
}

void runWorker(const Renderer& renderer, MPI_Comm comm, MPI_Datatype row, RankReport& report) {
    const int width = renderer.config().width;
    std::vector<std::uint8_t> pixels;
    Chunk c;
    while (true) {
        double t0 = MPI_Wtime();
        // Master luôn nhận xong kết quả rồi mới gửi việc, còn worker luôn gửi xong rồi mới nhận,
        // nên hai bên không bao giờ cùng chờ nhau dù MPI có dùng bộ đệm hay không.
        MPI_Send(pixels.data(), c.count, row, kMaster, kTagResult, comm);
        MPI_Recv(&c, 2, MPI_INT, kMaster, kTagWork, comm, MPI_STATUS_IGNORE);
        double t1 = MPI_Wtime();
        report.comm += t1 - t0;
        if (c.count == 0) return;

        Region region{0, c.first, width, c.first + c.count};
        pixels.resize(3 * region.pixels());
        renderer.renderRegion(region, pixels.data(), nullptr, report.stats);
        report.compute += MPI_Wtime() - t1;
        report.rows += c.count;
        ++report.tasks;
    }
}

void renderMasterWorker(const Renderer& renderer, MPI_Comm comm, int chunk, ChunkRule rule,
                        Image& image, RankReport& report) {
    int rank, size;
    MPI_Comm_rank(comm, &rank);
    MPI_Comm_size(comm, &size);
    if (size == 1) {  // không có worker nào: tiến trình duy nhất tự tính cả ảnh
        renderStaticBlock(renderer, comm, 0, image, report);
        return;
    }
    const RenderConfig& cfg = renderer.config();
    MPI_Datatype row = makeRowType(cfg.width);
    if (rank == kMaster) {
        report.worker = false;
        runMaster(comm, row, cfg.width, cfg.height, chunk, rule, image, report);
    } else {
        runWorker(renderer, comm, row, report);
    }
    MPI_Type_free(&row);
    waitForOthers(comm, report);
}

}  // namespace

void renderMasterFixed(const Renderer& renderer, MPI_Comm comm, int chunk, Image& image,
                       RankReport& report) {
    renderMasterWorker(renderer, comm, chunk, fixedRule, image, report);
}

void renderMasterGuided(const Renderer& renderer, MPI_Comm comm, int chunk, Image& image,
                        RankReport& report) {
    renderMasterWorker(renderer, comm, chunk, guidedRule, image, report);
}
