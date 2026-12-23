#!/bin/bash
# Kiểm tra: ảnh của mọi chiến lược MPI phải trùng từng byte với ảnh tuần tự.
# Chạy: make test-mpi
set -u
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
all="block cyclic master guided steal"
failed=0

# check <cảnh> <rộng> <cao> <danh sách số tiến trình> [chiến lược] [tham số thêm]
check() {
    local scene=$1 w=$2 h=$3 extra=${6:-}
    ./bin/render_seq "scenes/$scene.scene" -w "$w" -h "$h" -s 2 -o "$tmp/seq.ppm" > /dev/null || exit 1
    for np in $4; do
        for strategy in ${5:-$all}; do
            rm -f "$tmp/mpi.ppm"
            result=""
            if timeout 60 mpirun --oversubscribe -np "$np" ./bin/render_mpi "scenes/$scene.scene" \
                    -w "$w" -h "$h" -s 2 --strategy "$strategy" $extra -o "$tmp/mpi.ppm" > "$tmp/log" 2>&1 &&
                result=$(./bin/compare "$tmp/seq.ppm" "$tmp/mpi.ppm"); then
                echo "[ĐẠT]  $scene ${w}x$h np=$np $strategy $extra"
            else
                echo "[HỎNG] $scene ${w}x$h np=$np $strategy $extra: $result"
                tail -5 "$tmp/log"
                failed=1
            fi
        done
    done
}

check demo 97 61 "1 2 3 7 12"   # chiều cao là số nguyên tố, không chia hết cho số tiến trình
check demo 40 5 "8"             # nhiều tiến trình hơn số hàng: có tiến trình không có việc
check flake 120 90 "4"
check glass 120 90 "4"
check demo 97 61 "6" "master guided" "--chunk 7" # khối cuối bị cắt ngắn
check demo 97 61 "3" "master guided" "--chunk 1000" # một khối lớn hơn cả ảnh

# Các cách chia động có thứ tự thông điệp khác nhau ở mỗi lần chạy nên lỗi tranh chấp chỉ lộ ra
# khi lặp lại rất nhiều lần. Bị treo sẽ thành mã thoát 124 của timeout.
for np in 2 3 5 12; do
    timeout 60 mpirun --oversubscribe -np "$np" ./bin/stress_strategies 300 > "$tmp/log" 2>&1
    code=$?
    if [ $code = 0 ]; then
        echo "[ĐẠT]  lặp 300 lần mỗi chiến lược, np=$np"
    else
        echo "[HỎNG] lặp nhiều lần, np=$np (mã $code)"
        tail -5 "$tmp/log"
        failed=1
    fi
done

# Lỗi của người dùng phải kết thúc với mã khác 0, không được treo (timeout trả về 124).
for args in "khong_co.scene" "scenes/demo.scene --strategy abc" "scenes/demo.scene -w 0" \
            "scenes/demo.scene --strategy master --chunk 0" "scenes/demo.scene --strategy block --chunk 4" \
            "scenes/demo.scene -w 8 -h 8 -o /khong/co/a.png"; do
    timeout 30 mpirun --oversubscribe -np 3 ./bin/render_mpi $args > "$tmp/log" 2>&1
    code=$?
    if [ $code -ne 0 ] && [ $code -ne 124 ] && [ "$(grep -c '^Lỗi' "$tmp/log")" = 1 ]; then
        echo "[ĐẠT]  báo lỗi: $args"
    else
        echo "[HỎNG] báo lỗi (mã $code): $args"
        tail -5 "$tmp/log"
        failed=1
    fi
done

[ $failed = 0 ] && echo "Tất cả đều đạt"
exit $failed
