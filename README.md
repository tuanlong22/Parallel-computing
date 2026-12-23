# Ray tracing song song với MPI: so sánh các chiến lược cân bằng tải

Chương trình kết xuất ảnh 3D bằng ray tracing, viết bằng C++17, không dùng thư viện đồ họa.

**Trạng thái:** đã xong bản tuần tự và năm chiến lược MPI, script đo và vẽ biểu đồ.

## Cài đặt (Ubuntu / WSL)

```bash
sudo apt update
sudo apt install -y g++ make openmpi-bin libopenmpi-dev
```

Nếu chưa cài OpenMPI, `make bin/render_seq` vẫn dựng được bản tuần tự.

## Chạy

```bash
make          # biên dịch vào bin/
make test     # kiểm thử phần lõi
make test-mpi # so ảnh của các bản MPI với bản tuần tự
make demo     # tạo results/demo.png và results/demo_heat.png

./bin/render_seq scenes/flake.scene -w 1280 -h 720 -s 16 -o results/flake.png
mpirun -np 12 --use-hwthread-cpus ./bin/render_mpi scenes/flake.scene --strategy cyclic -o results/flake.png
./bin/compare a.ppm b.ppm    # so hai ảnh theo từng pixel
```

`mpirun` mặc định chỉ cho số tiến trình bằng số nhân; `--use-hwthread-cpus` cho phép dùng đến số luồng.

`./bin/render_seq --help` liệt kê mọi tùy chọn. Cú pháp file cảnh nằm ở đầu `scenes/demo.scene`.

## Cấu trúc

| File | Vai trò |
|---|---|
| `src/vec3.h`, `ray.h`, `rng.h` | Vectơ, tia, bộ đếm công việc, số giả ngẫu nhiên |
| `src/geometry.*` | Hình cầu, tam giác, mặt phẳng, hộp bao và phép thử giao |
| `src/bvh.*` | Cây BVH (chia theo SAH) |
| `src/scene.*` | Camera, đèn, vật liệu, đọc file `.scene` |
| `src/renderer.*` | Tô màu, phản xạ, khúc xạ, bóng mờ; `renderRegion` tính một vùng ảnh |
| `src/image.*` | Đọc/ghi PPM, ghi PNG, bản đồ nhiệt, mã kiểm tra |
| `src/options.*` | Tham số dòng lệnh |
| `src/summary.*` | In thông tin cảnh, dùng chung |
| `src/main_seq.cpp` | Chương trình tuần tự |
| `mpi/main_mpi.cpp` | Chương trình MPI: phát file cảnh, chạy chiến lược, đo thời gian |
| `mpi/strategy.*` | Giao diện chung và danh sách các chiến lược |
| `mpi/static_strategies.cpp` | Chia tĩnh `block` và `cyclic` |
| `mpi/master_worker.cpp` | Chia động `master` và `guided` |
| `mpi/work_stealing.cpp` | Chia động phân tán `steal` |
| `mpi/report.*` | Gom số liệu đo và in bảng theo từng tiến trình |
| `tools/compare.cpp` | So sánh hai ảnh |
| `bench/bench.py`, `bench/plot.py` | Đo hiệu năng và vẽ biểu đồ |
| `tests/test_core.cpp`, `tests/test_mpi.sh`, `tests/stress_strategies.cpp` | Kiểm thử |

## Các quyết định thiết kế phục vụ song song hóa

- **Tác vụ là một vùng ảnh.** `Renderer::renderRegion` tính một hình chữ nhật bất kỳ, không
  dùng biến toàn cục. Mỗi cách chia việc chỉ khác nhau ở chỗ tiến trình nào nhận vùng nào.
- **Kết quả không phụ thuộc cách chia.** Hạt giống ngẫu nhiên tính từ chỉ số pixel và số thứ tự
  mẫu, nên ảnh song song phải trùng từng byte với ảnh tuần tự. Hai bản chạy cùng tham số phải in
  ra cùng một "Mã kiểm tra ảnh".
- **Đo khối lượng công việc bằng số thao tác.** Bộ đếm (số tia, số nút BVH, số phép thử giao)
  cho kết quả giống nhau ở mọi lần chạy, khác với đo thời gian.

## Các chiến lược

| Tên | Tiến trình r (trong P) tính | Cách truyền |
|---|---|---|
| `block` | các hàng từ r·H/P đến (r+1)·H/P | `MPI_Gatherv` |
| `cyclic` | các hàng r, r+P, r+2P, ... | `MPI_Isend`/`MPI_Irecv` với `MPI_Type_vector` |
| `master` | khối `--chunk` hàng (mặc định 4), tính xong lại xin tiếp | `MPI_Probe`, `MPI_Send`/`MPI_Recv` với tiến trình 0 |
| `guided` | như `master`, nhưng mỗi khối bằng số hàng còn lại / (2 x số worker), tối thiểu `--chunk` (mặc định 1) | như `master` |
| `steal` | khối ban đầu như `block`; hết việc thì xin một nửa của tiến trình ngẫu nhiên khác | `MPI_Iprobe`, `MPI_Isend`, kết thúc bằng `MPI_Ibarrier` |

Với `master` và `guided`, tiến trình 0 chỉ điều phối nên chỉ có P - 1 tiến trình tính pixel. Khi P = 1,
tiến trình duy nhất tự tính cả ảnh.

Thời gian "Kết xuất" tính từ lúc mọi tiến trình cùng xuất phát đến khi tiến trình 0 có đủ ảnh, không
gồm phần đọc cảnh và dựng BVH (mỗi tiến trình tự dựng một bản nên phần này không được song song hóa).

## Đo hiệu năng

```bash
make bench                              # khoảng 10 phút, ghi results/bench.csv và bench_ranks.csv
sudo apt install -y python3-matplotlib  # chỉ cần một lần
make plots                              # vẽ results/fig_*.png và in bảng tổng hợp
```

Trước khi đo nên cắm sạc và tắt các chương trình nặng (máy ảo, trình duyệt). `python3 bench/bench.py
--help` liệt kê các tùy chọn.
