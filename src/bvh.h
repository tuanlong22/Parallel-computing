// BVH (Bounding Volume Hierarchy): cây hộp bao giúp mỗi tia chỉ phải thử giao với một số
// ít vật, trung bình cỡ O(log n), thay vì toàn bộ n vật trong cảnh.
#pragma once
#include <vector>

#include "geometry.h"

class Bvh {
public:
    // Dựng cây; mảng prims bị sắp xếp lại để các vật chung một lá nằm liền nhau.
    void build(std::vector<Primitive>& prims);

    // Tìm giao điểm gần gốc tia nhất.
    bool closestHit(const std::vector<Primitive>& prims, const Ray& ray, Hit& hit,
                    RenderStats& stats) const;

    // Tỉ lệ ánh sáng còn lại sau khi đi hết đoạn (0, tMax): 1 là không bị che, 0 là bị che
    // hoàn toàn. transparency[m] là độ trong suốt của vật liệu m.
    double transmittance(const std::vector<Primitive>& prims,
                         const std::vector<double>& transparency, const Ray& ray, double tMax,
                         RenderStats& stats) const;

    std::size_t nodeCount() const { return nodes_.size(); }
    int depth() const { return depth_; }

private:
    // Các nút được lưu theo thứ tự duyệt trước: con trái luôn nằm ngay sau nút cha.
    struct Node {
        Aabb box;
        int first = 0;  // lá: chỉ số vật đầu tiên; nút trong: chỉ số con phải
        int count = 0;  // lá: số vật; nút trong: 0
    };

    int buildNode(std::vector<Primitive>& prims, int begin, int end, int level);

    std::vector<Node> nodes_;
    int depth_ = 0;
};
