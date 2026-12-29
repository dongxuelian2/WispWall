#include "../src/coverage.h"

#include <cstdio>

#define CHECK(test) do { if (!(test)) { \
    std::fprintf(stderr, "coverage.cpp:%d failed: %s\n", __LINE__, #test); \
    return 1; \
} } while (false)

int main() {
    using namespace coverage;
    CHECK(!Candidate(0, 0));
    CHECK(!Candidate(WS_VISIBLE | WS_MINIMIZE, 0));
    CHECK(!Candidate(WS_VISIBLE | WS_CHILD, 0));
    CHECK(!Candidate(WS_VISIBLE, WS_EX_TRANSPARENT));
    CHECK(!Candidate(WS_VISIBLE, WS_EX_TOOLWINDOW));
    CHECK(Candidate(WS_VISIBLE | WS_POPUP, 0));
    CHECK(Candidate(WS_VISIBLE | WS_MAXIMIZE, WS_EX_APPWINDOW));
    CHECK(OpaqueLayer(LWA_ALPHA, 255));
    CHECK(!OpaqueLayer(LWA_ALPHA, 254));
    CHECK(!OpaqueLayer(LWA_ALPHA | LWA_COLORKEY, 255));
    CHECK(!OpaqueLayer(0, 255));

    const RECT work{0, 0, 1920, 1040};
    CHECK(VisibleArea(work).Subtract({0, 0, 1920, 1080}));
    CHECK(VisibleArea(work).Subtract(work));
    VisibleArea left({-1920, 0, 0, 1040});
    CHECK(!left.Subtract(work));
    CHECK(!left.Subtract({-1920, 0, -960, 1040}));
    CHECK(left.Subtract({-960, -20, 100, 1080}));

    VisibleArea gap(work);
    CHECK(!gap.Subtract({0, 0, 959, 1040}));
    CHECK(!gap.Subtract({960, 0, 1920, 1040}));
    CHECK(!gap.Subtract({960, 0, 1920, 1040}));
    CHECK(!gap.Subtract({10, 0, 1910, 1039}));
    CHECK(gap.Subtract({959, 1039, 960, 1040}));

    VisibleArea crowded(work);
    for (int x = 0; x < 1920; x += 2)
        CHECK(!crowded.Subtract({x, 0, x + 1, 1040}));
    CHECK(crowded.Subtract(work));

    // Cross-check small randomized layouts against a per-pixel oracle.
    unsigned seed = 42;
    auto point = [&] {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<int>((seed >> 16) % 13) - 3;
    };
    for (int trial = 0; trial < 500; ++trial) {
        VisibleArea area({0, 0, 7, 7});
        bool covered[7][7]{};
        int remaining = 49;
        for (int i = 0; i < 60; ++i) {
            const RECT r{point(), point(), point(), point()};
            for (int y = 0; y < 7; ++y) {
                for (int x = 0; x < 7; ++x) {
                    if (!covered[y][x] && x >= r.left && x < r.right && y >= r.top && y < r.bottom) {
                        covered[y][x] = true;
                        --remaining;
                    }
                }
            }
            CHECK(area.Subtract(r) == (remaining == 0));
        }
    }
    std::puts("Coverage checks passed");
}
