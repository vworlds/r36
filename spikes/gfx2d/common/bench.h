// bench.h - frame timing shared by the three versions: after a warmup, collects frame times and CPU times for
// MEASURE seconds and prints one RESULT line (avg and p95 frame ms, avg CPU ms, fps). Env:
//   BENCH_FREEZE=<seconds>  stop the clock there (same picture in every version, for screenshots)
#pragma once
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "scene.h"

struct Bench {
    const char *name;
    double start = Now(), last = start, freeze = -1, cpuStart = 0;
    std::vector<double> frames, cpu;
    bool done = false;

    explicit Bench(const char *n) : name(n) {
        const char *f = getenv("BENCH_FREEZE");
        if (f && *f) freeze = atof(f);
    }
    static double Now() {
        return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    // Scene time: what the animations and the camera use.
    double T() const { return freeze >= 0 ? freeze : Now() - start; }

    void FrameStart() {   // call at the start of each frame (before update)
        double now = Now(), el = now - start;
        if (el > scene::WARMUP && !done) frames.push_back(now - last);
        last = now;
        cpuStart = now;
        if (!done && el > scene::WARMUP + scene::MEASURE) Report();
    }
    void CpuEnd() {   // call when the frame's drawing is submitted (before the swap)
        if (Now() - start > scene::WARMUP && !done) cpu.push_back(Now() - cpuStart);
    }
    void Report() {
        done = true;
        if (frames.empty()) return;
        std::vector<double> s = frames;
        std::sort(s.begin(), s.end());
        double avg = 0, cavg = 0;
        for (double f : frames) avg += f;
        for (double c : cpu) cavg += c;
        avg /= frames.size();
        cavg /= cpu.empty() ? 1 : cpu.size();
        printf("RESULT %-10s frame avg %6.2f ms  p95 %6.2f ms  cpu %5.2f ms  fps %5.1f\n", name, avg * 1000,
               s[(size_t)(s.size() * 0.95)] * 1000, cavg * 1000, 1 / avg);
        fflush(stdout);
    }
};
