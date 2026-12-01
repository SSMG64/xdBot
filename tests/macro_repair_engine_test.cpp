#include "../src/repair/macro_repair.hpp"

#include <cassert>
#include <cstdio>
#include <limits>
#include <random>

using namespace macro_repair;

struct Pt { float x = 0, y = 0; };
struct FD { Pt pos; float rotation = 0; };
struct FF { int frame = 0; FD p1; FD p2; };
struct In {
    uint64_t frame = 0;
    uint8_t button = 0;
    bool player2 = false;
    bool down = false;
    In() = default;
    In(uint64_t f, uint8_t b, bool p2, bool d) : frame(f), button(b), player2(p2), down(d) {}
};

static int failures = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::printf("FAIL line %d: %s\n", __LINE__, #cond);                  \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

static FF fix(int frame, float x = 1, float y = 2) {
    FF f;
    f.frame = frame;
    f.p1.pos = {x, y};
    f.p2.pos = {x, y};
    return f;
}

static bool sorted(std::vector<In> const& v) {
    for (size_t i = 1; i < v.size(); ++i)
        if (v[i].frame < v[i - 1].frame) return false;
    return true;
}

static void testVersions() {
    CHECK(describeVersion("xdBot", 2500).era == Era::Legacy);
    CHECK(describeVersion("xdBot", 2500).text == "2.5.0");
    CHECK(describeVersion("xdBot", 2311).text == "2.3.11");
    CHECK(describeVersion("xdBot", 2600).era == Era::Current);
    CHECK(describeVersion("xdBot", 2601).era == Era::Current);
    CHECK(describeVersion("xdBot", 0).era == Era::Other);
    CHECK(describeVersion("Pathfinder", 2500).era == Era::Other);
    CHECK(describeVersion("xdBot", 2400).era == Era::Legacy);
    CHECK(formatVersion(2601) == "2.6.1");
    CHECK(formatVersion(0) == "unknown");
}

static void testCleanMacroUntouched() {
    std::vector<In> in = {{10, 1, false, true}, {20, 1, false, false}, {30, 2, true, true}, {40, 2, true, false}};
    std::vector<FF> fx = {fix(5), fix(10), fix(15)};
    double fr = 240;
    auto before = in;
    auto r = repair(in, fx, fr);
    CHECK(r.clean());
    CHECK(in.size() == before.size());
    for (size_t i = 0; i < in.size(); ++i) CHECK(in[i].frame == before[i].frame && in[i].down == before[i].down);
    CHECK(fx.size() == 3);
    CHECK(r.heldAtEnd == 0);
}

static void testInputRepairs() {
    std::vector<In> in = {
        {50, 1, false, false},
        {30, 1, false, true},
        {10, 1, false, true},
        {10, 1, false, true},
        {20, 1, false, false},
        {20, 9, false, true},
        {20, 0, false, false},
        {60, 2, false, true},
        {70, 2, false, true},
        {80, 3, false, false},
    };
    std::vector<FF> fx;
    double fr = 240;
    auto r = repair(in, fx, fr);
    CHECK(r.outOfOrderInputs > 0);
    CHECK(r.invalidButtons == 2);
    CHECK(r.duplicateInputs == 1);
    CHECK(r.orphanReleases == 1);
    CHECK(r.redundantPresses == 1);
    CHECK(r.heldAtEnd == 1);
    CHECK(sorted(in));
    CHECK(in.size() == 6);
    CHECK(in[0].frame == 10 && in[0].down);
    CHECK(in[1].frame == 20 && !in[1].down);
    CHECK(in[2].frame == 30 && in[2].down);
    auto again = analyze(in, fx, fr);
    CHECK(again.clean());
}

static void testStableOrderSameFrame() {
    std::vector<In> in = {
        {10, 1, false, true},
        {10, 1, false, false},
        {10, 1, false, true},
        {5, 3, true, true},
    };
    std::vector<FF> fx;
    double fr = 240;
    repair(in, fx, fr);
    CHECK(in.size() == 4);
    CHECK(in[0].frame == 5);
    CHECK(in[1].down && in[2].down == false && in[3].down);
}

static void testFrameFixes() {
    float nan = std::numeric_limits<float>::quiet_NaN();
    float inf = std::numeric_limits<float>::infinity();
    std::vector<In> in;
    std::vector<FF> fx = {fix(30), fix(10), fix(10, 9, 9), fix(20, nan, 1), fix(25, 1, inf), fix(-3)};
    double fr = 240;
    auto r = repair(in, fx, fr);
    CHECK(r.invalidFixes == 3);
    CHECK(r.outOfOrderFixes == 1);
    CHECK(r.duplicateFixes == 1);
    CHECK(fx.size() == 2);
    CHECK(fx[0].frame == 10 && fx[0].p1.pos.x == 9);
    CHECK(fx[1].frame == 30);
}

static void testFramerate() {
    std::vector<In> in;
    std::vector<FF> fx;
    double fr = 0;
    auto r = repair(in, fx, fr);
    CHECK(r.badFramerate && fr == 240.0);
    fr = std::numeric_limits<double>::quiet_NaN();
    r = repair(in, fx, fr);
    CHECK(r.badFramerate && fr == 240.0);
    fr = 360;
    r = repair(in, fx, fr);
    CHECK(!r.badFramerate && fr == 360.0);
}

static void testShift() {
    std::vector<In> in = {{0, 1, false, true}, {1, 1, false, false}, {10, 1, false, true}};
    std::vector<FF> fx = {fix(0), fix(5)};
    auto copy = in;
    auto fcopy = fx;
    size_t clamped = shiftFrames(in, fx, -2);
    CHECK(clamped == 2);
    CHECK(in[0].frame == 0 && in[1].frame == 1 && in[2].frame == 8);
    CHECK(fx[0].frame == 0 && fx[1].frame == 3);
    CHECK(sorted(in));
    in = copy;
    fx = fcopy;
    clamped = shiftFrames(in, fx, 3);
    CHECK(clamped == 0);
    CHECK(in[0].frame == 3 && in[2].frame == 13 && fx[1].frame == 8);
}

static void testDecide() {
    CHECK(!decide({}, 240).tested);

    {
        std::vector<Trial> t = {{0, true, 5000}};
        auto d = decide(t, 240);
        CHECK(d.baselineOk && d.verified && d.shift == 0 && !d.improved);
    }
    {
        std::vector<Trial> t = {{0, false, 100}, {-2, true, 5000}};
        auto d = decide(t, 240);
        CHECK(d.verified && d.improved && d.shift == -2 && !d.baselineOk);
    }
    {
        std::vector<Trial> t = {{0, false, 100}, {-2, false, 3000}, {2, false, 400}};
        auto d = decide(t, 240);
        CHECK(!d.verified && d.improved && d.shift == -2 && d.chosenFrame == 3000);
    }
    {
        std::vector<Trial> t = {{0, false, 1000}, {-2, false, 1010}, {2, false, 900}};
        auto d = decide(t, 240);
        CHECK(!d.verified && !d.improved && d.shift == 0);
    }
    {
        std::vector<Trial> t = {{0, false, 100}, {-2, true, 5000}, {2, true, 5000}};
        auto d = decide(t, 240);
        CHECK(d.shift == -2);
    }
    {
        std::vector<Trial> t = {{0, false, 100}, {-3, false, 3000}, {-1, false, 3000}};
        auto d = decide(t, 240);
        CHECK(d.shift == -1);
    }
    {
        std::vector<Trial> t = {{0, false, 1000}, {-2, false, 1000 + 24}};
        auto d = decide(t, 240);
        CHECK(!d.improved && d.shift == 0);
        t = {{0, false, 1000}, {-2, false, 1000 + 25}};
        d = decide(t, 240);
        CHECK(d.improved && d.shift == -2);
    }
}

static void testPlanner() {
    TrialPlanner p;
    CHECK(p.total() == 17 && p.current() == 0);
    CHECK(p.record(false, 50) == true);
    CHECK(p.current() == -2 && !p.done());
    CHECK(p.record(true, 900) == false);
    CHECK(p.done() && p.trials().size() == 2);
    auto d = p.decide(240);
    CHECK(d.shift == -2 && d.verified);

    TrialPlanner q({0, 1});
    CHECK(q.record(false, 10));
    CHECK(!q.record(false, 20));
    CHECK(q.done());
    CHECK(q.decide(240).shift == 1 || q.decide(240).shift == 0);
    CHECK(q.decide(240).improved == false);
}

static void testGraceFrames() {
    CHECK(graceFrames(240) == 720);
    CHECK(graceFrames(60) == 180);
    CHECK(graceFrames(0) == 720);
    CHECK(graceFrames(std::numeric_limits<double>::quiet_NaN()) == 720);
}

static void testWatchCompletion() {
    TrialWatch w;
    w.start(500, 720);
    for (uint64_t f = 0; f < 300; ++f)
        CHECK(w.observe(f, false, false).signal == Signal::Running);
    auto o = w.observe(301, true, false);
    CHECK(o.signal == Signal::Reached && o.frame == 301);
    CHECK(!w.active());
}

static void testWatchConsumedNeedsGrace() {
    TrialWatch w;
    w.start(100, 50);
    for (uint64_t f = 0; f < 100; ++f)
        CHECK(w.observe(f, false, f > 90).signal == Signal::Running);
    for (uint64_t f = 100; f < 150; ++f)
        CHECK(w.observe(f, false, true).signal == Signal::Running);
    auto o = w.observe(150, false, true);
    CHECK(o.signal == Signal::Reached && o.frame == 150);
}

static void testWatchDeathAfterLastInput() {
    TrialWatch w;
    w.start(100, 50);
    for (uint64_t f = 0; f <= 120; ++f)
        CHECK(w.observe(f, false, f >= 100).signal == Signal::Running);
    auto o = w.observe(2, false, false);
    CHECK(o.signal == Signal::Died && o.frame == 120);
}

static void testWatchRewindTolerance() {
    TrialWatch w;
    w.start(1000, 50);
    CHECK(w.observe(100, false, false).signal == Signal::Running);
    CHECK(w.observe(97, false, false).signal == Signal::Running);
    CHECK(w.observe(101, false, false).signal == Signal::Running);
    CHECK(w.peak() == 101);
    CHECK(w.observe(96, false, false).signal == Signal::Died);
}

static void testWatchInactiveIgnores() {
    TrialWatch w;
    CHECK(!w.active());
    CHECK(w.observe(5, true, true).signal == Signal::Running);
    w.start(10, 5);
    CHECK(w.observe(20, true, true).signal == Signal::Reached);
    CHECK(w.observe(0, false, false).signal == Signal::Running);
    w.start(10, 5);
    CHECK(w.active() && w.peak() == 0);
}

static void testPlannerGating() {
    TrialPlanner flat;
    CHECK(flat.record(false, 100));
    for (int i = 1; i < 8; ++i)
        CHECK(flat.record(false, 90));
    CHECK(!flat.record(false, 100));
    CHECK(flat.done() && flat.trials().size() == 9);

    TrialPlanner slope;
    CHECK(slope.record(false, 100));
    CHECK(slope.record(false, 90));
    CHECK(slope.record(false, 90));
    CHECK(slope.record(false, 90));
    CHECK(slope.record(false, 90));
    CHECK(slope.record(false, 300));
    CHECK(slope.record(false, 90));
    CHECK(slope.record(false, 90));
    CHECK(slope.record(false, 90));
    CHECK(!slope.done() && slope.current() == -5);
    for (int i = 0; i < 7; ++i)
        CHECK(slope.record(false, 90));
    CHECK(!slope.record(false, 90));
    CHECK(slope.done() && slope.trials().size() == 17);
}

static void testShiftInputClamp() {
    std::vector<In> in = {{0, 1, false, true}, {1, 1, false, false}, {2, 1, false, true}, {9, 1, false, false}};
    std::vector<FF> fx;
    size_t clamped = shiftFrames(in, fx, -3);
    CHECK(clamped == 2);
    CHECK(in[0].frame == 0 && in[1].frame == 1 && in[2].frame == 1 && in[3].frame == 6);

    std::vector<In> up = {{0, 1, false, true}, {4, 1, false, false}};
    clamped = shiftFrames(up, fx, 2);
    CHECK(clamped == 0 && up[0].frame == 2 && up[1].frame == 6);
}

static void testFixStyle() {
    std::vector<In> in = {{5, 1, false, true}, {9, 1, false, false}, {20, 1, false, true}};
    std::vector<FF> none;
    CHECK(inferFixStyle(in, none) == FixStyle::None);

    std::vector<FF> perInput = {fix(5), fix(5), fix(9), fix(20)};
    CHECK(inferFixStyle(in, perInput) == FixStyle::Input);

    std::vector<FF> perFrame;
    for (int f = 5; f < 40; ++f)
        perFrame.push_back(fix(f));
    CHECK(inferFixStyle(in, perFrame) == FixStyle::Frame);
}

static void testFuzz() {
    std::mt19937 rng(1234);
    for (int iter = 0; iter < 3000; ++iter) {
        std::vector<In> in;
        int n = rng() % 60;
        for (int i = 0; i < n; ++i)
            in.emplace_back(rng() % 200, static_cast<uint8_t>(rng() % 6), rng() % 2, rng() % 2);
        std::vector<FF> fx;
        int m = rng() % 20;
        for (int i = 0; i < m; ++i) {
            float x = (rng() % 10 == 0) ? std::numeric_limits<float>::quiet_NaN() : static_cast<float>(rng() % 100);
            fx.push_back(fix(static_cast<int>(rng() % 100) - 5, x, 1));
        }
        double fr = 240;
        auto copyIn = in;
        auto copyFx = fx;
        auto preview = analyze(in, fx, fr);
        CHECK(in.size() == copyIn.size() && fx.size() == copyFx.size());
        auto r = repair(in, fx, fr);
        CHECK(r.changes() == preview.changes());
        CHECK(sorted(in));
        for (auto const& i : in) CHECK(i.button >= 1 && i.button <= 3);
        for (size_t i = 1; i < fx.size(); ++i) CHECK(fx[i].frame > fx[i - 1].frame);
        bool held[2][4] = {};
        for (auto const& i : in) {
            bool& h = held[i.player2][i.button];
            if (!i.down) CHECK(h);
            h = i.down;
        }
        auto again = analyze(in, fx, fr);
        CHECK(again.clean());
        CHECK(in.size() <= copyIn.size());
    }
}

int main() {
    testVersions();
    testCleanMacroUntouched();
    testInputRepairs();
    testStableOrderSameFrame();
    testFrameFixes();
    testFramerate();
    testShift();
    testDecide();
    testPlanner();
    testGraceFrames();
    testWatchCompletion();
    testWatchConsumedNeedsGrace();
    testWatchDeathAfterLastInput();
    testWatchRewindTolerance();
    testWatchInactiveIgnores();
    testPlannerGating();
    testShiftInputClamp();
    testFixStyle();
    testFuzz();
    if (failures == 0) std::printf("ALL ENGINE TESTS PASSED\n");
    else std::printf("%d FAILURES\n", failures);
    return failures == 0 ? 0 : 1;
}
