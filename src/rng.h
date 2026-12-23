// Bộ sinh số giả ngẫu nhiên SplitMix64.
//
// Hạt giống chỉ phụ thuộc vào (chỉ số pixel trên toàn ảnh, thứ tự mẫu), không phụ thuộc
// vào tiến trình nào tính pixel hay tính theo thứ tự nào. Nhờ vậy ảnh của bản song song
// phải trùng từng bit với ảnh của bản tuần tự.
#pragma once
#include <cstdint>

class Rng {
public:
    Rng(std::uint64_t pixelIndex, std::uint64_t sample)
        : state_(mix(pixelIndex + 0x9E3779B97F4A7C15ull) ^ mix(sample * 0xD1B54A32D192ED03ull + 1)) {}

    // Số thực phân bố đều trong [0, 1).
    double uniform() {
        state_ += 0x9E3779B97F4A7C15ull;
        return static_cast<double>(mix(state_) >> 11) * (1.0 / 9007199254740992.0);
    }

private:
    static std::uint64_t mix(std::uint64_t z) {
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    std::uint64_t state_;
};
