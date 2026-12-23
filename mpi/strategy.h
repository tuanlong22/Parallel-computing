// Giao diện chung của các chiến lược chia việc.
//
// Mọi tiến trình đều có đủ cảnh và BVH (dữ liệu đầu vào được sao chép toàn phần), nên khi
// tính không cần trao đổi gì. Các chiến lược chỉ khác nhau ở cách phân rã dữ liệu đầu ra:
// tiến trình nào tính hàng nào của ảnh, và ảnh được gom về tiến trình 0 ra sao.
#pragma once
#include <mpi.h>

#include <string>
#include <vector>

#include "image.h"
#include "renderer.h"

// Kết quả đo của một tiến trình.
struct RankReport {
    double compute = 0;  // thời gian tính màu pixel
    double idle = 0;     // thời gian không có việc: chờ các tiến trình khác
    double comm = 0;     // thời gian xin việc và truyền ảnh
    long rows = 0;       // số hàng đã tính
    long tasks = 0;      // số khối hàng liên tiếp đã nhận
    bool worker = true;  // false: tiến trình chỉ điều phối, không tính pixel
    RenderStats stats;
};

struct Strategy {
    const char* name;
    const char* description;
    int defaultChunk;  // kích thước khối mặc định (số hàng); 0: chiến lược không dùng --chunk
    // Mọi tiến trình trong comm cùng gọi. image chỉ có dữ liệu ở tiến trình 0.
    void (*run)(const Renderer& renderer, MPI_Comm comm, int chunk, Image& image, RankReport& report);
};

const std::vector<Strategy>& allStrategies();
// Ném std::runtime_error nếu không có chiến lược nào mang tên này.
const Strategy& findStrategy(const std::string& name);

void renderStaticBlock(const Renderer&, MPI_Comm, int chunk, Image&, RankReport&);
void renderStaticCyclic(const Renderer&, MPI_Comm, int chunk, Image&, RankReport&);
void renderMasterFixed(const Renderer&, MPI_Comm, int chunk, Image&, RankReport&);
void renderMasterGuided(const Renderer&, MPI_Comm, int chunk, Image&, RankReport&);
void renderWorkStealing(const Renderer&, MPI_Comm, int chunk, Image&, RankReport&);

// --- Hàm dùng chung cho các chiến lược ---

// Một hàng ảnh là đơn vị truyền: 3 * width byte liên tiếp. Người gọi phải MPI_Type_free.
MPI_Datatype makeRowType(int width);

// Chờ mọi tiến trình tính xong và cộng thời gian chờ vào report.idle. Tách riêng bước này để
// thời gian rảnh do mất cân bằng tải không lẫn vào thời gian truyền dữ liệu.
void waitForOthers(MPI_Comm comm, RankReport& report);
