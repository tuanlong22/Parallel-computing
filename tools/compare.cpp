// So sánh hai ảnh PPM theo từng pixel. Mã thoát: 0 giống hệt, 1 khác nhau, 2 lỗi.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <exception>

#include "image.h"

int main(int argc, char** argv) {
    if (argc != 3) {
        std::fprintf(stderr, "Cách dùng: %s a.ppm b.ppm\n", argv[0]);
        return 2;
    }
    try {
        Image a = Image::loadPpm(argv[1]), b = Image::loadPpm(argv[2]);
        if (a.width != b.width || a.height != b.height) {
            std::printf("KHÁC: kích thước %dx%d và %dx%d\n", a.width, a.height, b.width, b.height);
            return 1;
        }
        std::size_t different = 0, first = 0;
        int maxDelta = 0;
        for (std::size_t i = 0; i < a.rgb.size(); i += 3) {
            int delta = 0;
            for (int c = 0; c < 3; ++c) delta = std::max(delta, std::abs(a.rgb[i + c] - b.rgb[i + c]));
            if (delta == 0) continue;
            if (different++ == 0) first = i / 3;
            maxDelta = std::max(maxDelta, delta);
        }
        if (different == 0) {
            std::printf("GIỐNG HỆT: %dx%d pixel\n", a.width, a.height);
            return 0;
        }
        std::printf("KHÁC: %zu pixel, lệch tối đa %d, pixel đầu tiên (x=%zu, y=%zu)\n", different,
                    maxDelta, first % a.width, first / a.width);
        return 1;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Lỗi: %s\n", e.what());
        return 2;
    }
}
