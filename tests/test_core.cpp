// Kiểm thử phần lõi. Chạy: make test
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <stdexcept>
#include <string>

#include "image.h"
#include "options.h"
#include "renderer.h"
#include "rng.h"
#include "scene.h"

static int failures = 0;

#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            ++failures;                                                    \
            std::printf("  SAI %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
        }                                                                  \
    } while (0)

static bool near(double a, double b, double eps = 1e-9) { return std::fabs(a - b) < eps; }

static Scene sceneFrom(const std::string& text) {
    std::istringstream in(text);
    return Scene::parse(in, "test");
}

static Vec3 randomPoint(Rng& rng, double range) {
    double x = rng.uniform(), y = rng.uniform(), z = rng.uniform();
    return Vec3{2 * x - 1, 2 * y - 1, 2 * z - 1} * range;
}

static void testIntersections() {
    Ray ray{{0, 0, 5}, {0, 0, -1}};
    Hit hit;
    CHECK(Primitive::sphere({0, 0, 0}, 1, 7).intersect(ray, hit));
    CHECK(near(hit.t, 4) && near(hit.normal.z, 1) && hit.material == 7);

    Hit inside;  // gốc tia nằm trong hình cầu
    CHECK(Primitive::sphere({0, 0, 5}, 2, 0).intersect(ray, inside) && near(inside.t, 2));

    Hit behind;  // vật nằm sau gốc tia
    CHECK(!Primitive::sphere({0, 0, 9}, 1, 0).intersect(ray, behind));

    Primitive tri = Primitive::triangle({-1, -1, 0}, {1, -1, 0}, {0, 1, 0}, 0);
    Hit h1, h2;
    CHECK(tri.intersect(ray, h1) && near(h1.t, 5) && near(h1.normal.z, 1));
    CHECK(!tri.intersect({{0.9, 0.9, 5}, {0, 0, -1}}, h2));

    Hit h3;
    CHECK((Plane{{0, 0, -2}, {0, 0, 1}, 0}.intersect(ray, h3)) && near(h3.t, 7));
}

// BVH phải cho đúng kết quả của cách duyệt vét cạn trên mọi tia.
static void testBvhMatchesBruteForce() {
    Rng rng(1, 0);
    std::vector<Primitive> prims;
    for (int i = 0; i < 600; ++i) {
        Vec3 p = randomPoint(rng, 5);
        if (i % 2) {
            prims.push_back(Primitive::sphere(p, 0.05 + 0.3 * rng.uniform(), i % 3));
        } else {
            Vec3 b = p + randomPoint(rng, 0.6), c = p + randomPoint(rng, 0.6);
            prims.push_back(Primitive::triangle(p, b, c, i % 3));
        }
    }
    // 50 vật trùng tâm: không có mặt cắt nào tách được chúng.
    for (int i = 0; i < 50; ++i) prims.push_back(Primitive::sphere({1, 1, 1}, 0.1 + i * 0.001, 0));

    Bvh bvh;
    bvh.build(prims);
    std::vector<double> transparency = {0.0, 0.5, 0.9};
    int hits = 0, wrongHit = 0, wrongShadow = 0;
    for (int i = 0; i < 20000; ++i) {
        Vec3 dir = randomPoint(rng, 1);
        if (i % 10 == 0) dir = {0, i % 20 ? 1.0 : -1.0, 0};  // tia song song với trục
        Ray ray{randomPoint(rng, 7), normalize(dir)};
        RenderStats stats;
        Hit fast, slow;
        bvh.closestHit(prims, ray, fast, stats);
        double light = 1, tMax = 4;
        for (const Primitive& p : prims) {
            p.intersect(ray, slow);
            Hit h;
            h.t = tMax;
            if (p.intersect(ray, h)) light *= transparency[h.material];
        }
        hits += slow.material >= 0;
        wrongHit += fast.t != slow.t;
        wrongShadow += !near(bvh.transmittance(prims, transparency, ray, tMax, stats), light);
    }
    CHECK(hits > 1000);  // phép thử chỉ có nghĩa khi đủ nhiều tia trúng vật
    CHECK(wrongHit == 0);
    CHECK(wrongShadow == 0);
}

// Điều kiện để song song hóa đúng: ghép các khối tính riêng phải ra đúng ảnh tính một lần.
static void testTilesMatchFullImage() {
    Scene scene = sceneFrom(
        "camera 0 1 5  0 0.5 0  0 1 0  45\n"
        "light 3 5 4  0.8 0.8 0.8  0.5\n"
        "material f color 0.8 0.8 0.8 checker 0.1 0.1 0.1 1 reflect 0.2\n"
        "material g specular 0.5 50 transparent 0.9 1.5\n"
        "plane f 0 0 0 0 1 0\nsphere g 0 0.8 0 0.8\nsierpinski f 1.5 0 -1 1 2\n");
    RenderConfig cfg;
    cfg.width = 61;
    cfg.height = 47;
    cfg.samples = 3;
    Renderer renderer(scene, cfg);

    Image full(cfg.width, cfg.height), joined(cfg.width, cfg.height);
    std::vector<std::uint32_t> cost(static_cast<std::size_t>(cfg.width) * cfg.height);
    RenderStats fullStats, tileStats;
    renderer.renderRegion({0, 0, cfg.width, cfg.height}, full.rgb.data(), cost.data(), fullStats);

    const int tile = 16;
    // Duyệt ngược để chắc chắn kết quả không phụ thuộc thứ tự tính.
    for (int y = (cfg.height - 1) / tile * tile; y >= 0; y -= tile) {
        for (int x = (cfg.width - 1) / tile * tile; x >= 0; x -= tile) {
            Region r{x, y, std::min(x + tile, cfg.width), std::min(y + tile, cfg.height)};
            std::vector<std::uint8_t> buf(r.pixels() * 3);
            renderer.renderRegion(r, buf.data(), nullptr, tileStats);
            for (int row = 0; row < r.height(); ++row)
                std::memcpy(&joined.rgb[3 * ((r.y0 + row) * cfg.width + r.x0)],
                            &buf[3 * row * r.width()], 3 * r.width());
        }
    }
    CHECK(full.rgb == joined.rgb);
    CHECK(full.checksum() == joined.checksum());
    CHECK(fullStats.work() == tileStats.work());
    std::uint64_t sum = 0;
    for (std::uint32_t c : cost) sum += c;
    CHECK(sum == fullStats.work());
}

// Kết xuất ảnh 1 x 1 và trả về giá trị kênh đỏ của pixel duy nhất.
static int singlePixel(const std::string& sceneText) {
    Scene scene = sceneFrom(sceneText);
    RenderConfig cfg;
    cfg.width = cfg.height = cfg.samples = 1;
    std::uint8_t px[3];
    RenderStats stats;
    Renderer(scene, cfg).renderRegion({0, 0, 1, 1}, px, nullptr, stats);
    return px[0];
}

static void testShading() {
    const std::string view =
        "camera 0 0 5  0 0 0  0 1 0  40\nsky 0.25 0.25 0.25  0.25 0.25 0.25\n";
    // Không có vật nào trên đường tia: pixel là màu nền sau gamma, sqrt(0.25) * 255.
    CHECK(singlePixel(view + "material m\nsphere m 100 0 0 1\n") == 128);
    // Kính trắng có chiết suất 1 phải hoàn toàn vô hình.
    CHECK(singlePixel(view + "material m color 1 1 1 transparent 1 1\nsphere m 0 0 0 1\n") == 128);

    // Vật chắn giữa đèn và mặt sàn làm điểm nhìn chỉ còn ánh sáng môi trường.
    const std::string lit =
        "camera 0 3 3  0 0 0  0 1 0  10\nambient 0.04 0.04 0.04\nlight 0 10 0  1 1 1  0\n"
        "material m color 1 1 1\nplane m 0 0 0 0 1 0\n";
    CHECK(singlePixel(lit) == 255);
    CHECK(singlePixel(lit + "sphere m 0 6 0 1\n") == 51);  // sqrt(0.04) * 255
}

static void testSceneParser() {
    CHECK(sceneFrom("material m\nsphereflake m 0 0 0 1 2\n").prims.size() == 1 + 9 + 81);
    CHECK(sceneFrom("material m\nsierpinski m 0 0 0 1 2\n").prims.size() == 25 * 6);
    CHECK(sceneFrom("material m\nbox m 0 0 0 1 1 1 # chú thích\n").prims.size() == 12);

    const char* bad[] = {
        "sphere m 0 0 0 1\n",                            // vật liệu chưa khai báo
        "material m\nsphere m 0 0 0\n",                  // thiếu tham số
        "material m\nsphere m 0 0 0 -1\n",               // bán kính âm
        "material m\nsphere m 0 0 0 1 2\n",              // thừa tham số
        "material m\nmaterial m\nsphere m 0 0 0 1\n",    // khai báo hai lần
        "material m reflect 0.7 transparent 0.7 1.5\nsphere m 0 0 0 1\n",
        "material m\nsphereflake m 0 0 0 1 99\n",        // quá sâu
        "material m\nsphere m 0 0 0 1\ncamera 0 5 0  0 0 0  0 1 0  45\n",  // nhìn dọc theo 'up'
        "material m\nsphere m 0 0 0 1\ncube 1 2 3\n",    // từ khóa lạ
        "",                                              // cảnh rỗng
    };
    for (const char* text : bad) {
        bool thrown = false;
        try { sceneFrom(text); } catch (const std::runtime_error&) { thrown = true; }
        CHECK(thrown);
        if (!thrown) std::printf("  cảnh lỗi không bị phát hiện: %s\n", text);
    }
    std::string message;
    try { sceneFrom("material m\n\nsphere x 0 0 0 1\n"); }
    catch (const std::runtime_error& e) { message = e.what(); }
    CHECK(message.find("test:3:") == 0);  // báo đúng số dòng
}

static void testImage() {
    Image img(5, 3);
    for (std::size_t i = 0; i < img.rgb.size(); ++i) img.rgb[i] = static_cast<std::uint8_t>(i * 37 + 10);
    const std::string path = "build/test_roundtrip.ppm";
    img.save(path);
    Image back = Image::loadPpm(path);
    std::remove(path.c_str());
    CHECK(back.width == 5 && back.height == 3 && back.rgb == img.rgb);
    back.rgb[7] ^= 1;
    CHECK(back.checksum() != img.checksum());
}

static void testOptions() {
    auto parse = [](std::vector<std::string> args) {
        args.insert(args.begin(), "prog");
        std::vector<char*> argv;
        for (std::string& s : args) argv.push_back(&s[0]);
        return parseOptions(static_cast<int>(argv.size()), argv.data());
    };
    Options o = parse({"a.scene", "-w", "320", "-h", "200", "-s", "9", "-o", "x.png"});
    CHECK(o.scenePath == "a.scene" && o.config.width == 320 && o.config.height == 200);
    CHECK(o.config.samples == 9 && o.outputPath == "x.png");
    const std::vector<std::vector<std::string>> bad = {
        {}, {"a", "-w"}, {"a", "-w", "0"}, {"a", "-w", "12x"}, {"a", "--abc"}, {"a", "b"}};
    for (const auto& args : bad) {
        bool thrown = false;
        try { parse(args); } catch (const std::runtime_error&) { thrown = true; }
        CHECK(thrown);
    }
}

int main() {
    struct { const char* name; void (*run)(); } tests[] = {
        {"giao tia - vật", testIntersections},
        {"BVH so với vét cạn", testBvhMatchesBruteForce},
        {"ghép khối so với cả ảnh", testTilesMatchFullImage},
        {"tô màu", testShading},
        {"đọc file cảnh", testSceneParser},
        {"đọc/ghi ảnh", testImage},
        {"tham số dòng lệnh", testOptions},
    };
    for (auto& t : tests) {
        int before = failures;
        t.run();
        std::printf("[%s] %s\n", failures == before ? "ĐẠT" : "HỎNG", t.name);
    }
    if (failures) std::printf("%d phép kiểm tra sai\n", failures);
    else std::printf("Tất cả đều đạt\n");
    return failures ? 1 : 0;
}
