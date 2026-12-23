#include "options.h"

#include <stdexcept>

int parseInt(const std::string& name, const std::string& text, int lo, int hi) {
    std::size_t used = 0;
    long value = 0;
    try {
        value = std::stol(text, &used);
    } catch (const std::exception&) {
        used = 0;
    }
    if (used == 0 || used != text.size() || value < lo || value > hi)
        throw std::runtime_error("giá trị của " + name + " phải là số nguyên từ " +
                                 std::to_string(lo) + " đến " + std::to_string(hi));
    return static_cast<int>(value);
}

Options parseOptions(int argc, char** argv) {
    Options opt;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        auto value = [&]() -> std::string {
            if (i + 1 >= argc) throw std::runtime_error("thiếu giá trị sau " + arg);
            return argv[++i];
        };
        if (arg == "--help") opt.help = true;
        else if (arg == "-w") opt.config.width = parseInt(arg, value(), 1, 16384);
        else if (arg == "-h") opt.config.height = parseInt(arg, value(), 1, 16384);
        else if (arg == "-s") opt.config.samples = parseInt(arg, value(), 1, 4096);
        else if (arg == "-d") opt.config.maxDepth = parseInt(arg, value(), 0, 32);
        else if (arg == "-o") opt.outputPath = value();
        else if (arg == "--heatmap") opt.heatmapPath = value();
        else if (arg[0] == '-') throw std::runtime_error("tham số không hợp lệ: " + arg);
        else if (opt.scenePath.empty()) opt.scenePath = arg;
        else throw std::runtime_error("chỉ được chỉ định một file cảnh");
    }
    if (!opt.help && opt.scenePath.empty()) throw std::runtime_error("thiếu file cảnh");
    return opt;
}

std::string usage(const std::string& program) {
    return "Cách dùng: " + program + " <file.scene> [tùy chọn]\n"
           "  -w <n>            chiều rộng ảnh (mặc định 800)\n"
           "  -h <n>            chiều cao ảnh (mặc định 600)\n"
           "  -s <n>            số mẫu mỗi pixel (mặc định 4)\n"
           "  -d <n>            số lần phản xạ/khúc xạ tối đa (mặc định 6)\n"
           "  -o <file>         ghi ảnh kết quả (.png hoặc .ppm)\n"
           "  --heatmap <file>  ghi bản đồ khối lượng công việc của từng pixel\n"
           "  --help            in hướng dẫn này\n";
}
