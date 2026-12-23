// Ảnh RGB 8 bit; đọc/ghi PPM và ghi PNG mà không cần thư viện ngoài.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct Image {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgb;  // 3 byte mỗi pixel, theo hàng từ trên xuống

    Image() = default;
    Image(int w, int h) : width(w), height(h), rgb(static_cast<std::size_t>(w) * h * 3) {}

    // Chọn định dạng theo phần mở rộng: .png hoặc .ppm.
    void save(const std::string& path) const;
    static Image loadPpm(const std::string& path);

    // Mã băm FNV-1a của dữ liệu ảnh, để so nhanh hai lần chạy mà không cần so file.
    std::uint64_t checksum() const;
};

// Bản đồ nhiệt của khối lượng công việc: tối là rẻ, sáng là tốn (thang logarit).
Image makeHeatmap(const std::vector<std::uint32_t>& cost, int width, int height);
