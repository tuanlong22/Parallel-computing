// Phần in thông tin chung của bản tuần tự và các bản MPI.
#pragma once
#include "options.h"
#include "scene.h"

void printSceneSummary(const Scene& scene, const Options& opt);
void printRayCounts(const RenderStats& stats);
