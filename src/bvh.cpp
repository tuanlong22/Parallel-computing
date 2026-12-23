#include "bvh.h"

#include <algorithm>
#include <utility>

namespace {

constexpr int kMaxLeafSize = 4;
constexpr int kBins = 12;
// Từ mức này trở đi luôn chia đôi theo số lượng, nên độ sâu cây không vượt quá
// kMedianLevel + log2(n) và ngăn xếp kích thước cố định khi duyệt luôn đủ chỗ.
constexpr int kMedianLevel = 40;
constexpr int kStackSize = 96;

struct Split {
    int axis = -1;
    int bin = 0;
    double cost = kInfinity;
};

int binOf(const Primitive& p, int axis, double lo, double scale) {
    int b = static_cast<int>((p.bounds().center()[axis] - lo) * scale);
    return std::min(std::max(b, 0), kBins - 1);
}

// Heuristic diện tích bề mặt (SAH): xác suất một tia đi vào hộp con tỉ lệ với diện tích hộp,
// nên chọn mặt cắt có tổng (diện tích x số vật) của hai phía nhỏ nhất.
Split findSplit(const std::vector<Primitive>& prims, int begin, int end, const Aabb& centers) {
    Split best;
    for (int axis = 0; axis < 3; ++axis) {
        double extent = centers.hi[axis] - centers.lo[axis];
        if (extent <= 0) continue;
        double scale = kBins / extent;
        Aabb box[kBins];
        int count[kBins] = {};
        for (int i = begin; i < end; ++i) {
            int b = binOf(prims[i], axis, centers.lo[axis], scale);
            box[b].expand(prims[i].bounds());
            ++count[b];
        }
        // Quét từ phải sang trái để có sẵn chi phí phía phải của mọi mặt cắt.
        double rightCost[kBins] = {};
        Aabb acc;
        int n = 0;
        for (int b = kBins - 1; b > 0; --b) {
            acc.expand(box[b]);
            n += count[b];
            rightCost[b] = acc.area() * n;
        }
        acc = Aabb{};
        n = 0;
        for (int b = 0; b + 1 < kBins; ++b) {
            acc.expand(box[b]);
            n += count[b];
            if (n == 0 || n == end - begin) continue;
            double cost = acc.area() * n + rightCost[b + 1];
            if (cost < best.cost) best = {axis, b, cost};
        }
    }
    return best;
}

Vec3 inverse(const Vec3& d) { return {1.0 / d.x, 1.0 / d.y, 1.0 / d.z}; }

}  // namespace

void Bvh::build(std::vector<Primitive>& prims) {
    nodes_.clear();
    depth_ = 0;
    if (prims.empty()) return;
    nodes_.reserve(prims.size());
    buildNode(prims, 0, static_cast<int>(prims.size()), 1);
}

int Bvh::buildNode(std::vector<Primitive>& prims, int begin, int end, int level) {
    int index = static_cast<int>(nodes_.size());
    nodes_.emplace_back();
    depth_ = std::max(depth_, level);

    Aabb box, centers;
    for (int i = begin; i < end; ++i) {
        Aabb b = prims[i].bounds();
        box.expand(b);
        centers.expand(b.center());
    }
    nodes_[index].box = box;

    int count = end - begin;
    if (count <= kMaxLeafSize) {
        nodes_[index].first = begin;
        nodes_[index].count = count;
        return index;
    }

    int mid = begin + count / 2;
    Split split;
    if (level < kMedianLevel) split = findSplit(prims, begin, end, centers);
    if (split.axis >= 0) {
        double lo = centers.lo[split.axis];
        double scale = kBins / (centers.hi[split.axis] - lo);
        auto it = std::partition(prims.begin() + begin, prims.begin() + end,
                                 [&](const Primitive& p) {
                                     return binOf(p, split.axis, lo, scale) <= split.bin;
                                 });
        mid = static_cast<int>(it - prims.begin());
    }

    buildNode(prims, begin, mid, level + 1);  // con trái nằm ở index + 1
    int right = buildNode(prims, mid, end, level + 1);
    nodes_[index].first = right;
    nodes_[index].count = 0;
    return index;
}

bool Bvh::closestHit(const std::vector<Primitive>& prims, const Ray& ray, Hit& hit,
                     RenderStats& stats) const {
    if (nodes_.empty()) return false;
    struct Entry { int node; double tNear; };
    Entry stack[kStackSize];
    int top = 0;
    Vec3 inv = inverse(ray.dir);
    double t;
    if (!nodes_[0].box.intersect(ray, inv, hit.t, t)) return false;
    stack[top++] = {0, t};
    bool found = false;

    while (top > 0) {
        Entry e = stack[--top];
        if (e.tNear >= hit.t) continue;  // đã có giao điểm gần hơn cả hộp này
        const Node& node = nodes_[e.node];
        ++stats.nodeVisits;
        if (node.count > 0) {
            for (int i = node.first; i < node.first + node.count; ++i) {
                ++stats.primTests;
                if (prims[i].intersect(ray, hit)) found = true;
            }
            continue;
        }
        int left = e.node + 1, right = node.first;
        double tl, tr;
        bool hitLeft = nodes_[left].box.intersect(ray, inv, hit.t, tl);
        bool hitRight = nodes_[right].box.intersect(ray, inv, hit.t, tr);
        // Đẩy hộp xa vào trước để hộp gần được duyệt trước.
        if (hitLeft && hitRight) {
            if (tl > tr) { std::swap(left, right); std::swap(tl, tr); }
            stack[top++] = {right, tr};
            stack[top++] = {left, tl};
        } else if (hitLeft) {
            stack[top++] = {left, tl};
        } else if (hitRight) {
            stack[top++] = {right, tr};
        }
    }
    return found;
}

double Bvh::transmittance(const std::vector<Primitive>& prims,
                          const std::vector<double>& transparency, const Ray& ray, double tMax,
                          RenderStats& stats) const {
    double light = 1.0;
    if (nodes_.empty()) return light;
    int stack[kStackSize];
    int top = 0;
    Vec3 inv = inverse(ray.dir);
    double t;
    if (nodes_[0].box.intersect(ray, inv, tMax, t)) stack[top++] = 0;

    while (top > 0) {
        int index = stack[--top];
        const Node& node = nodes_[index];
        ++stats.nodeVisits;
        if (node.count > 0) {
            for (int i = node.first; i < node.first + node.count; ++i) {
                ++stats.primTests;
                Hit h;
                h.t = tMax;
                if (!prims[i].intersect(ray, h)) continue;
                light *= transparency[h.material];
                if (light <= 0) return 0;  // bị che hoàn toàn thì không cần xét tiếp
            }
            continue;
        }
        if (nodes_[node.first].box.intersect(ray, inv, tMax, t)) stack[top++] = node.first;
        if (nodes_[index + 1].box.intersect(ray, inv, tMax, t)) stack[top++] = index + 1;
    }
    return light;
}
