// Gom số liệu đo của các tiến trình về tiến trình 0 và in bảng tổng kết.
#pragma once
#include "strategy.h"

// Mọi tiến trình cùng gọi; kết quả (tổng bộ đếm, danh sách theo rank) chỉ có ở tiến trình 0.
RenderStats reduceStats(const RenderStats& mine, MPI_Comm comm);
std::vector<RankReport> gatherReports(const RankReport& mine, MPI_Comm comm);

// Mức mất cân bằng (lớn nhất / trung bình) giữa các tiến trình tính pixel; 1 là hoàn hảo.
struct Imbalance {
    double work = 1;  // theo khối lượng việc
    double time = 1;  // theo thời gian tính
};
Imbalance measureImbalance(const std::vector<RankReport>& reports);

void printReports(const std::vector<RankReport>& reports);
