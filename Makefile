# make            biên dịch chương trình vào bin/
# make test       biên dịch và chạy kiểm thử
# make test-mpi   so ảnh của các bản MPI với bản tuần tự
# make demo       kết xuất thử một cảnh vào results/
# make bench      đo mọi chiến lược, ghi results/bench*.csv (vài phút)
# make plots      vẽ biểu đồ từ số liệu đã đo (cần python3-matplotlib)
# make clean      xóa build/ và bin/

CXX      ?= g++
MPICXX   ?= mpicxx
CXXFLAGS ?= -O2 -Wall -Wextra
ALL_CXXFLAGS := -std=c++17 -Isrc -MMD -MP $(CXXFLAGS)

# Mã dùng chung cho bản tuần tự và các bản MPI.
CORE := $(patsubst src/%.cpp,build/%.o,$(filter-out src/main_%.cpp,$(wildcard src/*.cpp)))
MPI_OBJ := $(patsubst mpi/%.cpp,build/mpi_%.o,$(wildcard mpi/*.cpp))

.PHONY: all test test-mpi demo bench plots clean
.SECONDARY:

all: bin/render_seq bin/render_mpi bin/compare

bin/render_seq: build/main_seq.o $(CORE)
bin/compare: build/compare.o build/image.o
bin/test_core: build/test_core.o $(CORE)

bin/render_mpi: $(MPI_OBJ) $(CORE)
	@mkdir -p bin
	$(MPICXX) $(LDFLAGS) $^ -o $@

bin/stress_strategies: build/mpitest_stress_strategies.o $(filter-out build/mpi_main_mpi.o,$(MPI_OBJ)) $(CORE)
	@mkdir -p bin
	$(MPICXX) $(LDFLAGS) $^ -o $@

bin/%:
	@mkdir -p bin
	$(CXX) $(LDFLAGS) $^ -o $@

build/%.o: src/%.cpp
	@mkdir -p build
	$(CXX) $(ALL_CXXFLAGS) -c $< -o $@

build/mpi_%.o: mpi/%.cpp
	@mkdir -p build
	$(MPICXX) $(ALL_CXXFLAGS) -c $< -o $@

build/mpitest_%.o: tests/%.cpp
	@mkdir -p build
	$(MPICXX) $(ALL_CXXFLAGS) -Impi -c $< -o $@

build/%.o: tools/%.cpp
	@mkdir -p build
	$(CXX) $(ALL_CXXFLAGS) -c $< -o $@

build/%.o: tests/%.cpp
	@mkdir -p build
	$(CXX) $(ALL_CXXFLAGS) -c $< -o $@

test: bin/test_core
	./bin/test_core

test-mpi: bin/render_seq bin/render_mpi bin/compare bin/stress_strategies
	bash tests/test_mpi.sh

demo: bin/render_seq
	@mkdir -p results
	./bin/render_seq scenes/demo.scene -s 16 -o results/demo.png --heatmap results/demo_heat.png

bench: bin/render_seq bin/render_mpi
	python3 bench/bench.py

plots:
	python3 bench/plot.py

clean:
	rm -rf build bin

-include $(wildcard build/*.d)
