#include "scene.h"

#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr int kMaxFractalDepth = 8;

// Đọc file .scene theo từng dòng: "từ_khóa tham_số...", phần sau dấu # là chú thích.
class SceneParser {
public:
    SceneParser(std::istream& in, std::string name, Scene& scene)
        : in_(in), name_(std::move(name)), scene_(scene) {}

    void run() {
        std::string text;
        while (std::getline(in_, text)) {
            ++lineNumber_;
            text = text.substr(0, text.find('#'));
            line_.clear();
            line_.str(text);
            std::string keyword;
            if (!(line_ >> keyword)) continue;
            handle(keyword);
            std::string extra;
            if (line_ >> extra) fail("thừa tham số '" + extra + "'");
        }
    }

private:
    [[noreturn]] void fail(const std::string& message) const {
        throw std::runtime_error(name_ + ":" + std::to_string(lineNumber_) + ": " + message);
    }

    double number() {
        double v;
        if (!(line_ >> v) || !std::isfinite(v)) fail("thiếu hoặc sai tham số kiểu số");
        return v;
    }
    double positive() {
        double v = number();
        if (v <= 0) fail("tham số phải lớn hơn 0");
        return v;
    }
    double fraction() {
        double v = number();
        if (v < 0 || v > 1) fail("tham số phải nằm trong [0, 1]");
        return v;
    }
    Vec3 vec() {
        double x = number(), y = number(), z = number();
        return {x, y, z};
    }
    Vec3 direction() {
        Vec3 v = vec();
        if (length(v) == 0) fail("vectơ hướng không được bằng 0");
        return normalize(v);
    }
    int depth() {
        double v = number();
        if (v != std::floor(v) || v < 0 || v > kMaxFractalDepth)
            fail("độ sâu phải là số nguyên từ 0 đến " + std::to_string(kMaxFractalDepth));
        return static_cast<int>(v);
    }
    int materialRef() {
        std::string id;
        if (!(line_ >> id)) fail("thiếu tên vật liệu");
        auto it = materialIds_.find(id);
        if (it == materialIds_.end()) fail("vật liệu '" + id + "' chưa được khai báo");
        return it->second;
    }

    void handle(const std::string& keyword) {
        if (keyword == "camera") {
            Camera& c = scene_.camera;
            c.eye = vec();
            c.lookAt = vec();
            c.up = direction();
            c.fovDegrees = positive();
            if (c.fovDegrees >= 180) fail("góc nhìn phải nhỏ hơn 180 độ");
            if (length(cross(c.lookAt - c.eye, c.up)) < 1e-9)
                fail("hướng nhìn không được trùng với hướng 'up'");
        } else if (keyword == "sky") {
            scene_.skyBottom = vec();
            scene_.skyTop = vec();
        } else if (keyword == "ambient") {
            scene_.ambient = vec();
        } else if (keyword == "light") {
            Light l;
            l.position = vec();
            l.color = vec();
            l.radius = number();
            if (l.radius < 0) fail("bán kính đèn không được âm");
            scene_.lights.push_back(l);
        } else if (keyword == "material") {
            parseMaterial();
        } else if (keyword == "plane") {
            Plane p;
            p.material = materialRef();
            p.point = vec();
            p.normal = direction();
            scene_.planes.push_back(p);
        } else if (keyword == "sphere") {
            int m = materialRef();
            Vec3 center = vec();
            scene_.prims.push_back(Primitive::sphere(center, positive(), m));
        } else if (keyword == "triangle") {
            int m = materialRef();
            Vec3 a = vec(), b = vec(), c = vec();
            if (length(cross(b - a, c - a)) < 1e-12) fail("tam giác suy biến");
            scene_.prims.push_back(Primitive::triangle(a, b, c, m));
        } else if (keyword == "box") {
            int m = materialRef();
            Vec3 lo = vec(), hi = vec();
            if (lo.x >= hi.x || lo.y >= hi.y || lo.z >= hi.z)
                fail("góc nhỏ của hộp phải nhỏ hơn góc lớn");
            addBox(m, lo, hi);
        } else if (keyword == "sphereflake") {
            int m = materialRef();
            Vec3 center = vec();
            double r = positive();
            addSphereflake(m, center, r, {0, 1, 0}, depth());
        } else if (keyword == "sierpinski") {
            int m = materialRef();
            Vec3 base = vec();
            double size = positive();
            addSierpinski(m, base, size, depth());
        } else {
            fail("từ khóa không hợp lệ '" + keyword + "'");
        }
    }

    void parseMaterial() {
        std::string id;
        if (!(line_ >> id)) fail("thiếu tên vật liệu");
        Material m;
        std::string key;
        while (line_ >> key) {
            if (key == "color") {
                m.color = vec();
            } else if (key == "checker") {
                m.color2 = vec();
                m.checkerSize = positive();
            } else if (key == "specular") {
                m.specular = fraction();
                m.shininess = positive();
            } else if (key == "reflect") {
                m.reflect = fraction();
            } else if (key == "transparent") {
                m.transparent = fraction();
                m.ior = positive();
            } else {
                fail("thuộc tính vật liệu không hợp lệ '" + key + "'");
            }
        }
        if (m.reflect + m.transparent > 1) fail("reflect + transparent không được vượt quá 1");
        if (!materialIds_.emplace(id, static_cast<int>(scene_.materials.size())).second)
            fail("vật liệu '" + id + "' bị khai báo hai lần");
        scene_.materials.push_back(m);
    }

    void addQuad(int m, const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d) {
        scene_.prims.push_back(Primitive::triangle(a, b, c, m));
        scene_.prims.push_back(Primitive::triangle(a, c, d, m));
    }

    // Hộp chữ nhật gồm 12 tam giác, các đỉnh theo chiều để pháp tuyến hướng ra ngoài.
    void addBox(int m, const Vec3& l, const Vec3& h) {
        addQuad(m, {l.x, l.y, h.z}, {h.x, l.y, h.z}, {h.x, h.y, h.z}, {l.x, h.y, h.z});  // +z
        addQuad(m, {h.x, l.y, l.z}, {l.x, l.y, l.z}, {l.x, h.y, l.z}, {h.x, h.y, l.z});  // -z
        addQuad(m, {h.x, l.y, h.z}, {h.x, l.y, l.z}, {h.x, h.y, l.z}, {h.x, h.y, h.z});  // +x
        addQuad(m, {l.x, l.y, l.z}, {l.x, l.y, h.z}, {l.x, h.y, h.z}, {l.x, h.y, l.z});  // -x
        addQuad(m, {l.x, h.y, h.z}, {h.x, h.y, h.z}, {h.x, h.y, l.z}, {l.x, h.y, l.z});  // +y
        addQuad(m, {l.x, l.y, l.z}, {h.x, l.y, l.z}, {h.x, l.y, h.z}, {l.x, l.y, h.z});  // -y
    }

    // Bông tuyết cầu: mỗi hình cầu mọc thêm 9 hình cầu có bán kính bằng 1/3,
    // gồm 6 quả quanh "xích đạo" và 3 quả gần "cực" theo hướng axis.
    void addSphereflake(int m, const Vec3& center, double r, const Vec3& axis, int level) {
        scene_.prims.push_back(Primitive::sphere(center, r, m));
        if (level == 0) return;
        Vec3 u, v;
        makeBasis(axis, u, v);
        double childR = r / 3;
        for (int i = 0; i < 9; ++i) {
            bool equator = i < 6;
            double phi = equator ? i * kPi / 3 : kPi / 6 + (i - 6) * 2 * kPi / 3;
            double theta = equator ? kPi / 2 : kPi / 5;  // góc lệch so với axis
            Vec3 dir = (u * std::cos(phi) + v * std::sin(phi)) * std::sin(theta) +
                       axis * std::cos(theta);
            dir = normalize(dir);
            addSphereflake(m, center + dir * (r + childR), childR, dir, level - 1);
        }
    }

    // Tháp Sierpinski đáy vuông: base là tâm đáy, size là cạnh đáy, chiều cao bằng size.
    void addSierpinski(int m, const Vec3& base, double size, int level) {
        double h = size / 2;
        if (level > 0) {
            double q = size / 4;
            addSierpinski(m, base + Vec3{-q, 0, -q}, h, level - 1);
            addSierpinski(m, base + Vec3{q, 0, -q}, h, level - 1);
            addSierpinski(m, base + Vec3{-q, 0, q}, h, level - 1);
            addSierpinski(m, base + Vec3{q, 0, q}, h, level - 1);
            addSierpinski(m, base + Vec3{0, h, 0}, h, level - 1);
            return;
        }
        Vec3 a = base + Vec3{-h, 0, h}, b = base + Vec3{h, 0, h};
        Vec3 c = base + Vec3{h, 0, -h}, d = base + Vec3{-h, 0, -h};
        Vec3 top = base + Vec3{0, size, 0};
        scene_.prims.push_back(Primitive::triangle(a, b, top, m));
        scene_.prims.push_back(Primitive::triangle(b, c, top, m));
        scene_.prims.push_back(Primitive::triangle(c, d, top, m));
        scene_.prims.push_back(Primitive::triangle(d, a, top, m));
        addQuad(m, a, d, c, b);
    }

    std::istream& in_;
    std::string name_;
    Scene& scene_;
    std::istringstream line_;
    int lineNumber_ = 0;
    std::map<std::string, int> materialIds_;
};

}  // namespace

Vec3 Material::colorAt(const Vec3& p) const {
    if (checkerSize <= 0) return color;
    // Cộng một lượng rất nhỏ để sai số làm tròn không gây nhiễu trên mặt y = const.
    auto cell = [&](double v) { return static_cast<long long>(std::floor(v / checkerSize + 1e-4)); };
    long long sum = cell(p.x) + cell(p.y) + cell(p.z);
    return sum % 2 == 0 ? color : color2;
}

Scene Scene::load(const std::string& path) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("không mở được file cảnh: " + path);
    return parse(in, path);
}

Scene Scene::parse(std::istream& in, const std::string& name) {
    Scene scene;
    SceneParser(in, name, scene).run();
    if (scene.prims.empty() && scene.planes.empty())
        throw std::runtime_error(name + ": cảnh không có vật nào");
    scene.finalize();
    return scene;
}

void Scene::finalize() {
    bvh.build(prims);
    transparency_.clear();
    for (const Material& m : materials) transparency_.push_back(m.transparent);
}

bool Scene::closestHit(const Ray& ray, Hit& hit, RenderStats& stats) const {
    bool found = false;
    for (const Plane& p : planes) {
        ++stats.primTests;
        if (p.intersect(ray, hit)) found = true;
    }
    if (bvh.closestHit(prims, ray, hit, stats)) found = true;
    return found;
}

double Scene::transmittance(const Ray& ray, double tMax, RenderStats& stats) const {
    double light = 1.0;
    for (const Plane& p : planes) {
        ++stats.primTests;
        Hit h;
        h.t = tMax;
        if (p.intersect(ray, h)) light *= transparency_[h.material];
        if (light <= 0) return 0;
    }
    return light * bvh.transmittance(prims, transparency_, ray, tMax, stats);
}

Vec3 Scene::background(const Vec3& dir) const {
    double k = 0.5 * (dir.y + 1);
    return skyBottom * (1 - k) + skyTop * k;
}
