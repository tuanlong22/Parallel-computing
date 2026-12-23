#include "renderer.h"

#include <stdexcept>

#include "rng.h"

namespace {

constexpr double kPi = 3.14159265358979323846;

Vec3 reflectDir(const Vec3& d, const Vec3& n) { return d - n * (2 * dot(d, n)); }

// Định luật Snell. Trả về false khi xảy ra phản xạ toàn phần.
bool refractDir(const Vec3& d, const Vec3& n, double eta, Vec3& out) {
    double cosIn = -dot(d, n);
    double k = 1 - eta * eta * (1 - cosIn * cosIn);
    if (k < 0) return false;
    out = normalize(d * eta + n * (eta * cosIn - std::sqrt(k)));
    return true;
}

// Xấp xỉ Schlick cho hệ số phản xạ Fresnel: nhìn càng xiên thì mặt kính càng giống gương.
double fresnel(double cosine, double ior) {
    double r0 = (1 - ior) / (1 + ior);
    r0 *= r0;
    return r0 + (1 - r0) * std::pow(1 - cosine, 5);
}

// Điểm ngẫu nhiên phân bố đều trên mặt cầu của đèn.
Vec3 sampleLight(const Light& light, Rng& rng) {
    if (light.radius <= 0) return light.position;
    double z = 1 - 2 * rng.uniform();
    double phi = 2 * kPi * rng.uniform();
    double r = std::sqrt(std::max(0.0, 1 - z * z));
    return light.position + Vec3{r * std::cos(phi), r * std::sin(phi), z} * light.radius;
}

// Hiệu chỉnh gamma 2.0 rồi lượng tử hóa về 8 bit.
std::uint8_t toByte(double v) {
    v = std::sqrt(std::min(std::max(v, 0.0), 1.0));
    return static_cast<std::uint8_t>(v * 255 + 0.5);
}

}  // namespace

Renderer::Renderer(const Scene& scene, const RenderConfig& config)
    : scene_(scene), config_(config) {
    if (config.width <= 0 || config.height <= 0 || config.samples <= 0 || config.maxDepth < 0)
        throw std::runtime_error("tham số kết xuất không hợp lệ");
    const Camera& cam = scene.camera;
    double halfH = std::tan(cam.fovDegrees * kPi / 360);
    double halfW = halfH * config.width / config.height;
    forward_ = normalize(cam.lookAt - cam.eye);
    Vec3 r = normalize(cross(forward_, cam.up));
    up_ = cross(r, forward_) * halfH;
    right_ = r * halfW;
}

void Renderer::renderRegion(const Region& region, std::uint8_t* rgb, std::uint32_t* cost,
                            RenderStats& stats) const {
    for (int y = region.y0; y < region.y1; ++y) {
        for (int x = region.x0; x < region.x1; ++x) {
            RenderStats pixelStats;
            Vec3 c = renderPixel(x, y, pixelStats);
            *rgb++ = toByte(c.x);
            *rgb++ = toByte(c.y);
            *rgb++ = toByte(c.z);
            if (cost) *cost++ = static_cast<std::uint32_t>(pixelStats.work());
            stats += pixelStats;
        }
    }
}

Vec3 Renderer::renderPixel(int x, int y, RenderStats& stats) const {
    std::uint64_t index = static_cast<std::uint64_t>(y) * config_.width + x;
    Vec3 sum;
    for (int s = 0; s < config_.samples; ++s) {
        Rng rng(index, s);
        // Chỉ có một mẫu thì bắn vào tâm pixel, nhiều mẫu thì rải ngẫu nhiên trong pixel.
        double dx = config_.samples == 1 ? 0.5 : rng.uniform();
        double dy = config_.samples == 1 ? 0.5 : rng.uniform();
        double px = 2 * (x + dx) / config_.width - 1;
        double py = 1 - 2 * (y + dy) / config_.height;
        Ray ray{scene_.camera.eye, normalize(forward_ + right_ * px + up_ * py)};
        ++stats.primaryRays;
        sum += trace(ray, 0, rng, stats);
    }
    return sum * (1.0 / config_.samples);
}

Vec3 Renderer::trace(const Ray& ray, int depth, Rng& rng, RenderStats& stats) const {
    Hit hit;
    if (!scene_.closestHit(ray, hit, stats)) return scene_.background(ray.dir);

    const Material& m = scene_.materials[hit.material];
    Vec3 p = ray.at(hit.t);
    bool entering = dot(ray.dir, hit.normal) < 0;
    Vec3 n = entering ? hit.normal : -hit.normal;  // luôn quay về phía người nhìn

    Vec3 result;
    double diffusePart = 1 - m.reflect - m.transparent;
    if (diffusePart > 0 || m.specular > 0) {
        Vec3 color = m.colorAt(p);
        Vec3 specular;
        Vec3 diffuse = directLight(p, n, -ray.dir, m, color, rng, stats, specular);
        result = (scene_.ambient * color + diffuse) * diffusePart + specular;
    }
    if (depth >= config_.maxDepth) return result;

    double reflectPart = m.reflect;
    if (m.transparent > 0) {
        double eta = entering ? 1 / m.ior : m.ior;
        Vec3 dir;
        double kr = 1;  // phản xạ toàn phần
        if (refractDir(ray.dir, n, eta, dir)) {
            // Schlick cần góc ở phía môi trường có chiết suất nhỏ hơn.
            bool fromThinner = eta <= 1;
            double cosine = fromThinner ? -dot(ray.dir, n) : -dot(dir, n);
            kr = fresnel(cosine, m.ior);
            ++stats.secondaryRays;
            Vec3 through = trace({p - n * kEpsilon, dir}, depth + 1, rng, stats);
            result += through * m.color * (m.transparent * (1 - kr));
        }
        reflectPart += m.transparent * kr;
    }
    if (reflectPart > 0) {
        ++stats.secondaryRays;
        Ray reflected{p + n * kEpsilon, normalize(reflectDir(ray.dir, n))};
        result += trace(reflected, depth + 1, rng, stats) * reflectPart;
    }
    return result;
}

// Chiếu sáng trực tiếp theo mô hình Blinn - Phong; mỗi đèn cần một tia kiểm tra bóng đổ.
Vec3 Renderer::directLight(const Vec3& p, const Vec3& normal, const Vec3& viewDir,
                           const Material& m, const Vec3& color, Rng& rng, RenderStats& stats,
                           Vec3& specular) const {
    Vec3 diffuse;
    Vec3 origin = p + normal * kEpsilon;
    for (const Light& light : scene_.lights) {
        Vec3 toLight = sampleLight(light, rng) - origin;
        double distance = length(toLight);
        Vec3 l = toLight * (1 / distance);
        double cosine = dot(normal, l);
        if (cosine <= 0) continue;
        ++stats.shadowRays;
        double visible = scene_.transmittance({origin, l}, distance, stats);
        if (visible <= 0) continue;
        diffuse += color * light.color * (cosine * visible);
        if (m.specular > 0) {
            double h = std::max(0.0, dot(normal, normalize(l + viewDir)));
            specular += light.color * (m.specular * std::pow(h, m.shininess) * visible);
        }
    }
    return diffuse;
}
