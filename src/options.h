// Tham số dòng lệnh dùng chung cho bản tuần tự và các bản MPI.
#pragma once
#include <string>

#include "renderer.h"

struct Options {
    std::string scenePath;
    std::string outputPath;   // rỗng: không ghi ảnh
    std::string heatmapPath;  // rỗng: không ghi bản đồ nhiệt
    RenderConfig config;
    bool help = false;
};

// Ném std::runtime_error nếu tham số sai.
Options parseOptions(int argc, char** argv);
// Đổi text thành số nguyên trong [lo, hi]; name chỉ dùng cho thông báo lỗi.
int parseInt(const std::string& name, const std::string& text, int lo, int hi);
std::string usage(const std::string& program);
