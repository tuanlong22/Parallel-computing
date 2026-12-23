// Phân bổ động phân tán (work stealing).
//
// Ban đầu mỗi tiến trình có một khối hàng liên tiếp như chiến lược block. Tiến trình hết việc
// chọn ngẫu nhiên một tiến trình khác và xin một nửa số hàng còn lại của nó. Không có tiến
// trình điều phối, nên cả P tiến trình đều tính pixel.
//
// Trả lời bốn câu hỏi của phân bổ động phân tán:
//   - Tương tác thế nào?     Gửi/nhận không chặn; người bị xin kiểm tra hộp thư sau mỗi vài chục pixel.
//   - Ai khởi xướng?         Bên nhận (tiến trình hết việc), chọn nạn nhân ngẫu nhiên.
//   - Chuyển bao nhiêu?      Một nửa số hàng còn lại, lấy từ cuối khối.
//   - Khi nào chuyển?        Khi tiến trình đi xin đã hết sạch việc.
//
// Kết thúc gồm hai bước:
//   1. Tổng số hàng H đã biết trước, nên tiến trình 0 chỉ cần đếm số hàng đã xong. Đủ H hàng thì
//      phát kTagStop. Đếm hàng thay vì đếm tiến trình rảnh giúp tránh kết luận sai khi có một
//      khối việc đang "bay" trên mạng.
//   2. Lúc đó có thể vẫn còn lời xin việc chưa được trả lời. Mỗi tiến trình vào MPI_Ibarrier khi
//      không còn chờ câu trả lời nào, và tiếp tục trả lời người khác cho đến khi barrier xong.
#include <algorithm>
#include <chrono>
#include <deque>
#include <thread>
#include <vector>

#include "rng.h"
#include "strategy.h"

namespace {

// Số pixel tính giữa hai lần kiểm tra hộp thư. Nếu chỉ kiểm tra sau mỗi hàng, tiến trình đi xin
// phải chờ người bị xin tính xong cả hàng, mà một hàng nặng có thể tốn hàng chục mili giây.
constexpr int kPollPixels = 32;

enum Tag {
    kTagSteal = 1,  // xin việc (nội dung bỏ qua)
    kTagGrant = 2,  // trả lời: khoảng hàng được chia, rỗng nếu không có gì để chia
    kTagDone = 3,   // báo cho tiến trình 0: vừa xong thêm (end - begin) hàng
    kTagStop = 4,   // tiến trình 0 báo đã đủ cả ảnh
};

// Khoảng hàng [begin, end). Cũng là nội dung của mọi thông điệp, để chỉ cần một kiểu nhận.
struct RowRange {
    int begin = 0;
    int end = 0;
    int count() const { return end - begin; }
};

class WorkStealer {
public:
    WorkStealer(const Renderer& renderer, MPI_Comm comm, RankReport& report)
        : renderer_(renderer), report_(report), height_(renderer.config().height),
          gatherComm_(comm) {
        // Thông điệp xin việc đi trên một bản sao có bối cảnh (context) riêng. Nếu dùng chung
        // communicator với bước gom ảnh, tiến trình 0 còn đang chờ barrier có thể nhận nhầm ảnh
        // của tiến trình đã xong trước, vì handleMessages nhận mọi nguồn và mọi tag.
        MPI_Comm_dup(comm, &comm_);
        MPI_Comm_rank(comm_, &rank_);
        MPI_Comm_size(comm_, &size_);
        long long h = height_;
        mine_ = {static_cast<int>(rank_ * h / size_), static_cast<int>((rank_ + 1) * h / size_)};
        report_.tasks = mine_.count() > 0;
    }
    ~WorkStealer() { MPI_Comm_free(&comm_); }
    WorkStealer(const WorkStealer&) = delete;
    WorkStealer& operator=(const WorkStealer&) = delete;

    void run() {
        double start = MPI_Wtime();
        Rng rng(static_cast<std::uint64_t>(rank_), 0);
        int failures = 0;
        while (!stopped_ || waitingGrant_) {
            handleMessages();
            if (mine_.count() > 0) {
                failures = 0;
                computeNextRow();
                continue;
            }
            // Phải kiểm tra ở đây chứ không phải ngay sau khi tính xong một hàng: những hàng còn
            // lại có thể vừa bị lấy hết trong handleMessages, khi đó cũng là lúc hết việc.
            if (unreported_ > 0) reportFinishedRows();
            if (!stopped_ && !waitingGrant_) {
                // Xin hụt nhiều lần liên tiếp nghĩa là gần như ai cũng sắp hết việc: nghỉ một
                // chút để không làm phiền các tiến trình còn đang tính.
                if (failures >= size_) std::this_thread::sleep_for(std::chrono::microseconds(50));
                ++failures;
                int victim = static_cast<int>(rng.uniform() * (size_ - 1));
                if (victim >= rank_) ++victim;  // bỏ qua chính mình
                send(victim, kTagSteal, {});
                waitingGrant_ = true;
            }
            std::this_thread::yield();  // đang rảnh: nhường CPU cho tiến trình còn việc
        }

        MPI_Request barrier;
        MPI_Ibarrier(comm_, &barrier);
        for (int finished = 0; !finished;) {
            handleMessages();
            MPI_Test(&barrier, &finished, MPI_STATUS_IGNORE);
            std::this_thread::yield();
        }
        for (Outgoing& o : outbox_) MPI_Wait(&o.request, MPI_STATUS_IGNORE);
        report_.rows = static_cast<long>(rowIds_.size());
        report_.idle = MPI_Wtime() - start - report_.compute;
    }

    // Gom ảnh: tiến trình 0 hỏi mỗi tiến trình đã tính những hàng nào, rồi dùng kiểu dữ liệu
    // indexed để nhận từng hàng vào thẳng vị trí của nó.
    void collect(Image& image) {
        double start = MPI_Wtime();
        int count = static_cast<int>(rowIds_.size());
        std::vector<int> counts(size_), offsets(size_), ids(rank_ == 0 ? height_ : 0);
        MPI_Gather(&count, 1, MPI_INT, counts.data(), 1, MPI_INT, 0, gatherComm_);
        for (int r = 1; r < size_; ++r) offsets[r] = offsets[r - 1] + counts[r - 1];
        MPI_Gatherv(rowIds_.data(), count, MPI_INT, ids.data(), counts.data(), offsets.data(), MPI_INT,
                    0, gatherComm_);

        MPI_Datatype row = makeRowType(renderer_.config().width);
        std::vector<MPI_Request> requests;
        if (rank_ == 0) {
            for (int r = 0; r < size_; ++r) {
                if (counts[r] == 0) continue;
                MPI_Datatype scattered;
                MPI_Type_create_indexed_block(counts[r], 1, ids.data() + offsets[r], row, &scattered);
                MPI_Type_commit(&scattered);
                requests.emplace_back();
                MPI_Irecv(image.rgb.data(), 1, scattered, r, 0, gatherComm_, &requests.back());
                MPI_Type_free(&scattered);
            }
        }
        if (count > 0) {
            requests.emplace_back();
            MPI_Isend(pixels_.data(), count, row, 0, 0, gatherComm_, &requests.back());
        }
        MPI_Waitall(static_cast<int>(requests.size()), requests.data(), MPI_STATUSES_IGNORE);
        MPI_Type_free(&row);
        report_.comm = MPI_Wtime() - start;
    }

private:
    struct Outgoing {
        RowRange data;  // phải còn nguyên cho đến khi việc gửi hoàn tất
        MPI_Request request;
    };

    // Luôn gửi không chặn: hai tiến trình xin việc lẫn nhau cùng lúc sẽ không bị deadlock.
    void send(int to, Tag tag, RowRange data) {
        while (!outbox_.empty()) {  // dọn các thông điệp cũ đã gửi xong
            int done = 0;
            MPI_Test(&outbox_.front().request, &done, MPI_STATUS_IGNORE);
            if (!done) break;
            outbox_.pop_front();
        }
        // deque không di chuyển phần tử cũ khi thêm vào cuối, nên địa chỉ bộ đệm luôn hợp lệ.
        outbox_.push_back({data, MPI_REQUEST_NULL});
        MPI_Isend(&outbox_.back().data, 2, MPI_INT, to, tag, comm_, &outbox_.back().request);
    }

    void handleMessages() {
        while (true) {
            int pending = 0;
            MPI_Status status;
            MPI_Iprobe(MPI_ANY_SOURCE, MPI_ANY_TAG, comm_, &pending, &status);
            if (!pending) return;
            RowRange data;
            MPI_Recv(&data, 2, MPI_INT, status.MPI_SOURCE, status.MPI_TAG, comm_, MPI_STATUS_IGNORE);
            switch (status.MPI_TAG) {
                case kTagSteal:
                    send(status.MPI_SOURCE, kTagGrant, giveHalf());
                    break;
                case kTagGrant:
                    waitingGrant_ = false;
                    mine_ = data;
                    if (data.count() == 0) break;
                    ++report_.tasks;
                    // Tính ngay ít nhất một hàng rồi mới xét lời xin việc khác. Nhờ vậy mỗi lần
                    // chuyển việc đều có tiến triển, một hàng không thể bị chuyền tay mãi.
                    return;
                case kTagDone:
                    countFinished(data.count());
                    break;
                case kTagStop:
                    stopped_ = true;
                    break;
            }
        }
    }

    // Tách nửa cuối (làm tròn lên) của phần việc chưa bắt đầu. Hàng đang tính không nằm trong
    // mine_, nên có thể cho đi cả hàng cuối cùng.
    RowRange giveHalf() {
        RowRange given{mine_.end - (mine_.count() + 1) / 2, mine_.end};
        mine_.end = given.begin;
        return given;
    }

    void computeNextRow() {
        double start = MPI_Wtime();
        const int width = renderer_.config().width;
        const int y = mine_.begin++;
        std::size_t offset = pixels_.size();
        pixels_.resize(offset + 3 * static_cast<std::size_t>(width));
        for (int x = 0; x < width; x += kPollPixels) {
            Region part{x, y, std::min(x + kPollPixels, width), y + 1};
            renderer_.renderRegion(part, pixels_.data() + offset + 3 * x, nullptr, report_.stats);
            handleMessages();
        }
        rowIds_.push_back(y);
        ++unreported_;
        report_.compute += MPI_Wtime() - start;
    }

    // Chỉ báo khi hết việc, để số thông điệp gửi về tiến trình 0 không tăng theo số hàng.
    void reportFinishedRows() {
        if (rank_ == 0) countFinished(unreported_);
        else send(0, kTagDone, {0, unreported_});
        unreported_ = 0;
    }

    void countFinished(int rows) {  // chỉ chạy ở tiến trình 0
        finishedRows_ += rows;
        if (finishedRows_ < height_) return;
        stopped_ = true;
        for (int r = 1; r < size_; ++r) send(r, kTagStop, {});
    }

    const Renderer& renderer_;
    RankReport& report_;
    const int height_;
    MPI_Comm gatherComm_;  // dùng khi gom ảnh
    MPI_Comm comm_;        // chỉ dùng cho kTagSteal, kTagGrant, kTagDone, kTagStop
    int rank_ = 0, size_ = 1;

    RowRange mine_;              // các hàng mình còn giữ
    bool waitingGrant_ = false;  // đã xin việc và chưa được trả lời
    bool stopped_ = false;
    int unreported_ = 0;         // số hàng đã tính nhưng chưa báo
    int finishedRows_ = 0;       // tiến trình 0: tổng số hàng đã được báo xong
    std::deque<Outgoing> outbox_;

    std::vector<int> rowIds_;           // các hàng đã tính, theo thứ tự tính
    std::vector<std::uint8_t> pixels_;  // dữ liệu của các hàng đó
};

}  // namespace

void renderWorkStealing(const Renderer& renderer, MPI_Comm comm, int /*chunk*/, Image& image,
                        RankReport& report) {
    WorkStealer stealer(renderer, comm, report);
    stealer.run();
    stealer.collect(image);
}
