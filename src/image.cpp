#include "image.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <stdexcept>

namespace {

using Bytes = std::vector<std::uint8_t>;

void putU32(Bytes& out, std::uint32_t v) {
    for (int shift = 24; shift >= 0; shift -= 8) out.push_back(static_cast<std::uint8_t>(v >> shift));
}

std::uint32_t crc32(const std::uint8_t* data, std::size_t n) {
    static const std::array<std::uint32_t, 256> table = [] {
        std::array<std::uint32_t, 256> t{};
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    std::uint32_t c = 0xFFFFFFFFu;
    for (std::size_t i = 0; i < n; ++i) c = table[(c ^ data[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

std::uint32_t adler32(const Bytes& data) {
    std::uint32_t a = 1, b = 0;
    for (std::uint8_t v : data) {
        a = (a + v) % 65521;
        b = (b + a) % 65521;
    }
    return (b << 16) | a;
}

// Khối PNG: độ dài, tên, dữ liệu, rồi CRC tính trên tên và dữ liệu.
void putChunk(Bytes& out, const char* type, const Bytes& data) {
    putU32(out, static_cast<std::uint32_t>(data.size()));
    std::size_t start = out.size();
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), data.begin(), data.end());
    putU32(out, crc32(out.data() + start, out.size() - start));
}

// PNG dùng các khối deflate "stored" (không nén): file to hơn nhưng không cần zlib.
Bytes encodePng(const Image& img) {
    const std::size_t stride = static_cast<std::size_t>(img.width) * 3;
    Bytes raw;
    raw.reserve((stride + 1) * img.height);
    for (int y = 0; y < img.height; ++y) {
        raw.push_back(0);  // mỗi hàng bắt đầu bằng mã bộ lọc, 0 là không lọc
        auto row = img.rgb.begin() + y * stride;
        raw.insert(raw.end(), row, row + stride);
    }

    Bytes zlib = {0x78, 0x01};
    for (std::size_t pos = 0; pos < raw.size();) {
        std::size_t n = std::min<std::size_t>(65535, raw.size() - pos);
        zlib.push_back(pos + n == raw.size());  // cờ khối cuối cùng
        zlib.push_back(n & 0xFF);
        zlib.push_back(n >> 8);
        zlib.push_back(~n & 0xFF);
        zlib.push_back((~n >> 8) & 0xFF);
        zlib.insert(zlib.end(), raw.begin() + pos, raw.begin() + pos + n);
        pos += n;
    }
    putU32(zlib, adler32(raw));

    Bytes header;
    putU32(header, img.width);
    putU32(header, img.height);
    header.insert(header.end(), {8, 2, 0, 0, 0});  // 8 bit mỗi kênh, RGB

    Bytes out = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    putChunk(out, "IHDR", header);
    putChunk(out, "IDAT", zlib);
    putChunk(out, "IEND", {});
    return out;
}

bool endsWith(const std::string& s, const std::string& suffix) {
    return s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

}  // namespace

void Image::save(const std::string& path) const {
    Bytes data;
    if (endsWith(path, ".png")) {
        data = encodePng(*this);
    } else if (endsWith(path, ".ppm")) {
        std::string header =
            "P6\n" + std::to_string(width) + " " + std::to_string(height) + "\n255\n";
        data.assign(header.begin(), header.end());
        data.insert(data.end(), rgb.begin(), rgb.end());
    } else {
        throw std::runtime_error("chỉ hỗ trợ ghi .png hoặc .ppm: " + path);
    }
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    out.close();
    if (!out) throw std::runtime_error("không ghi được file ảnh: " + path);
}

Image Image::loadPpm(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("không mở được file ảnh: " + path);
    std::string magic;
    int w = 0, h = 0, maxValue = 0;
    in >> magic >> w >> h >> maxValue;
    in.get();  // đúng một ký tự trắng ngăn phần đầu và dữ liệu
    if (!in || magic != "P6" || w <= 0 || h <= 0 || maxValue != 255)
        throw std::runtime_error("không phải file PPM P6 8 bit: " + path);
    Image img(w, h);
    in.read(reinterpret_cast<char*>(img.rgb.data()), static_cast<std::streamsize>(img.rgb.size()));
    if (static_cast<std::size_t>(in.gcount()) != img.rgb.size())
        throw std::runtime_error("file PPM bị thiếu dữ liệu: " + path);
    return img;
}

std::uint64_t Image::checksum() const {
    std::uint64_t h = 0xCBF29CE484222325ull;
    for (std::uint8_t v : rgb) h = (h ^ v) * 0x100000001B3ull;
    return h;
}

Image makeHeatmap(const std::vector<std::uint32_t>& cost, int width, int height) {
    // Các mốc màu: đen, tím, đỏ cam, vàng nhạt.
    static const double stops[4][3] = {{0, 0, 20}, {110, 20, 120}, {240, 100, 40}, {255, 250, 190}};
    Image img(width, height);
    if (cost.empty()) return img;
    auto range = std::minmax_element(cost.begin(), cost.end());
    double lo = std::log1p(*range.first), hi = std::log1p(*range.second);
    for (std::size_t i = 0; i < cost.size(); ++i) {
        double k = hi > lo ? (std::log1p(cost[i]) - lo) / (hi - lo) * 3 : 0;
        int s = std::min(static_cast<int>(k), 2);
        for (int c = 0; c < 3; ++c)
            img.rgb[3 * i + c] = static_cast<std::uint8_t>(
                stops[s][c] + (stops[s + 1][c] - stops[s][c]) * (k - s) + 0.5);
    }
    return img;
}
