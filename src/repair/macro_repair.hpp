#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_set>
#include <vector>

namespace macro_repair {

constexpr int kTimingModelVersion = 2600;
constexpr int kMaxButton = 3;
constexpr double kGraceSeconds = 3.0;
constexpr uint64_t kRewindTolerance = 4;
constexpr size_t kCoreShiftCount = 9;
constexpr uint64_t kGradientMargin = 12;

enum class Era { Current, Legacy, Other };

struct VersionInfo {
    Era era = Era::Other;
    int raw = 0;
    std::string text;
};

inline std::string formatVersion(int raw) {
    if (raw <= 0)
        return "unknown";

    return std::to_string(raw / 1000) + "." + std::to_string((raw / 100) % 10) + "." +
           std::to_string(raw % 100);
}

inline VersionInfo describeVersion(std::string const& botName, int version) {
    VersionInfo info;
    info.raw = version;
    info.text = formatVersion(version);

    if (botName != "xdBot" || version <= 0)
        return info;

    info.era = version < kTimingModelVersion ? Era::Legacy : Era::Current;
    return info;
}

struct Report {
    size_t inputs = 0;
    size_t frameFixes = 0;
    size_t outOfOrderInputs = 0;
    size_t invalidButtons = 0;
    size_t duplicateInputs = 0;
    size_t orphanReleases = 0;
    size_t outOfOrderFixes = 0;
    size_t duplicateFixes = 0;
    size_t invalidFixes = 0;
    bool badFramerate = false;
    size_t redundantPresses = 0;
    size_t heldAtEnd = 0;

    size_t changes() const {
        return outOfOrderInputs + invalidButtons + duplicateInputs + orphanReleases +
               outOfOrderFixes + duplicateFixes + invalidFixes + (badFramerate ? 1 : 0);
    }

    bool clean() const {
        return changes() == 0;
    }
};

template <class In>
void repairInputs(std::vector<In>& inputs, Report& report) {
    report.inputs = inputs.size();

    for (size_t i = 1; i < inputs.size(); ++i) {
        if (inputs[i].frame < inputs[i - 1].frame)
            ++report.outOfOrderInputs;
    }

    if (report.outOfOrderInputs > 0) {
        std::stable_sort(inputs.begin(), inputs.end(), [](In const& a, In const& b) {
            return a.frame < b.frame;
        });
    }

    bool held[2][kMaxButton + 1] = {};
    bool seen[2][kMaxButton + 1] = {};
    uint64_t lastFrame[2][kMaxButton + 1] = {};

    std::vector<In> kept;
    kept.reserve(inputs.size());

    for (auto const& input : inputs) {
        int button = static_cast<int>(input.button);
        if (button < 1 || button > kMaxButton) {
            ++report.invalidButtons;
            continue;
        }

        int player = input.player2 ? 1 : 0;
        bool sameFrame = seen[player][button] && lastFrame[player][button] == input.frame;

        if (input.down) {
            if (held[player][button]) {
                if (sameFrame) {
                    ++report.duplicateInputs;
                    continue;
                }
                ++report.redundantPresses;
            }
            held[player][button] = true;
        } else {
            if (!held[player][button]) {
                if (sameFrame)
                    ++report.duplicateInputs;
                else
                    ++report.orphanReleases;
                continue;
            }
            held[player][button] = false;
        }

        seen[player][button] = true;
        lastFrame[player][button] = input.frame;
        kept.push_back(input);
    }

    for (int player = 0; player < 2; ++player) {
        for (int button = 1; button <= kMaxButton; ++button) {
            if (held[player][button])
                ++report.heldAtEnd;
        }
    }

    inputs = std::move(kept);
}

template <class Fx>
void repairFrameFixes(std::vector<Fx>& fixes, Report& report) {
    report.frameFixes = fixes.size();

    std::vector<Fx> valid;
    valid.reserve(fixes.size());

    for (auto const& fix : fixes) {
        bool finite = std::isfinite(fix.p1.pos.x) && std::isfinite(fix.p1.pos.y) &&
                      std::isfinite(fix.p2.pos.x) && std::isfinite(fix.p2.pos.y);
        if (!finite || fix.frame < 0) {
            ++report.invalidFixes;
            continue;
        }
        valid.push_back(fix);
    }

    for (size_t i = 1; i < valid.size(); ++i) {
        if (valid[i].frame < valid[i - 1].frame)
            ++report.outOfOrderFixes;
    }

    if (report.outOfOrderFixes > 0) {
        std::stable_sort(valid.begin(), valid.end(), [](Fx const& a, Fx const& b) {
            return a.frame < b.frame;
        });
    }

    std::vector<Fx> unique;
    unique.reserve(valid.size());

    for (auto& fix : valid) {
        if (!unique.empty() && unique.back().frame == fix.frame) {
            unique.back() = std::move(fix);
            ++report.duplicateFixes;
            continue;
        }
        unique.push_back(std::move(fix));
    }

    fixes = std::move(unique);
}

template <class In, class Fx>
Report repair(std::vector<In>& inputs, std::vector<Fx>& fixes, double& framerate) {
    Report report;

    if (!std::isfinite(framerate) || framerate <= 0.0) {
        framerate = 240.0;
        report.badFramerate = true;
    }

    repairInputs(inputs, report);
    repairFrameFixes(fixes, report);
    return report;
}

template <class In, class Fx>
Report analyze(std::vector<In> const& inputs, std::vector<Fx> const& fixes, double framerate) {
    auto inputsCopy = inputs;
    auto fixesCopy = fixes;
    return repair(inputsCopy, fixesCopy, framerate);
}

template <class In, class Fx>
size_t shiftFrames(std::vector<In>& inputs, std::vector<Fx>& fixes, int delta) {
    size_t clamped = 0;

    for (auto& input : inputs) {
        int64_t frame = static_cast<int64_t>(input.frame);
        int64_t value = frame + delta;

        if (delta < 0) {
            if (frame <= 0) {
                value = frame;
            } else if (value < 1) {
                ++clamped;
                value = 1;
            }
        }

        input.frame = static_cast<decltype(input.frame)>(value);
    }

    for (auto& fix : fixes) {
        int64_t value = static_cast<int64_t>(fix.frame) + delta;
        if (value < 0) {
            ++clamped;
            value = 0;
        }

        fix.frame = static_cast<decltype(fix.frame)>(value);
    }

    return clamped;
}

enum class FixStyle { None, Input, Frame };

template <class In, class Fx>
FixStyle inferFixStyle(std::vector<In> const& inputs, std::vector<Fx> const& fixes) {
    if (fixes.empty())
        return FixStyle::None;

    std::unordered_set<int64_t> inputFrames;
    for (auto const& input : inputs)
        inputFrames.insert(static_cast<int64_t>(input.frame));

    size_t matching = 0;
    for (auto const& fix : fixes) {
        if (inputFrames.count(static_cast<int64_t>(fix.frame)))
            ++matching;
    }

    return matching * 10 >= fixes.size() * 9 ? FixStyle::Input : FixStyle::Frame;
}

struct Trial {
    int shift = 0;
    bool reachedEnd = false;
    uint64_t frame = 0;
};

struct Decision {
    int shift = 0;
    bool baselineOk = false;
    bool verified = false;
    bool improved = false;
    uint64_t baselineFrame = 0;
    uint64_t chosenFrame = 0;
    bool tested = false;
};

inline std::vector<int> candidateShifts() {
    return {0, -2, 2, -1, 1, -3, 3, -4, 4, -5, 5, -6, 6, -7, 7, -8, 8};
}

inline bool betterTrial(Trial const& a, Trial const& b) {
    if (a.reachedEnd != b.reachedEnd)
        return a.reachedEnd;

    if (a.frame != b.frame)
        return a.frame > b.frame;

    return std::abs(a.shift) < std::abs(b.shift);
}

inline Decision decide(std::vector<Trial> const& trials, double framerate) {
    Decision decision;
    if (trials.empty())
        return decision;

    decision.tested = true;

    Trial const* baseline = nullptr;
    for (auto const& trial : trials) {
        if (trial.shift == 0) {
            baseline = &trial;
            break;
        }
    }

    if (baseline) {
        decision.baselineFrame = baseline->frame;
        decision.baselineOk = baseline->reachedEnd;
        decision.chosenFrame = baseline->frame;
    }

    if (decision.baselineOk) {
        decision.verified = true;
        return decision;
    }

    Trial const* best = &trials.front();
    for (auto const& trial : trials) {
        if (betterTrial(trial, *best))
            best = &trial;
    }

    if (best->shift == 0)
        return decision;

    uint64_t margin = static_cast<uint64_t>(std::max(1.0, std::round(framerate * 0.1)));

    if (best->reachedEnd) {
        decision.shift = best->shift;
        decision.verified = true;
        decision.improved = true;
        decision.chosenFrame = best->frame;
        return decision;
    }

    if (!baseline || best->frame > baseline->frame + margin) {
        decision.shift = best->shift;
        decision.improved = true;
        decision.chosenFrame = best->frame;
    }

    return decision;
}

inline uint64_t graceFrames(double framerate) {
    if (!std::isfinite(framerate) || framerate <= 0.0)
        framerate = 240.0;

    return static_cast<uint64_t>(std::max(1.0, std::round(framerate * kGraceSeconds)));
}

enum class Signal { Running, Reached, Died };

struct Observation {
    Signal signal = Signal::Running;
    uint64_t frame = 0;
};

class TrialWatch {
  public:
    void start(uint64_t lastInputFrame, uint64_t grace) {
        *this = TrialWatch();
        m_lastInputFrame = lastInputFrame;
        m_grace = grace;
        m_active = true;
    }

    bool active() const {
        return m_active;
    }

    uint64_t peak() const {
        return m_peak;
    }

    Observation observe(uint64_t frame, bool completed, bool inputsConsumed) {
        if (!m_active)
            return {Signal::Running, frame};

        if (completed) {
            m_active = false;
            return {Signal::Reached, frame};
        }

        if (frame + kRewindTolerance < m_peak) {
            m_active = false;
            return {Signal::Died, m_peak};
        }

        m_peak = std::max(m_peak, frame);

        if (inputsConsumed && frame >= m_lastInputFrame) {
            if (!m_consumed) {
                m_consumed = true;
                m_consumedAt = frame;
            }

            if (frame >= m_consumedAt + m_grace) {
                m_active = false;
                return {Signal::Reached, frame};
            }
        }

        return {Signal::Running, frame};
    }

  private:
    bool m_active = false;
    bool m_consumed = false;
    uint64_t m_lastInputFrame = 0;
    uint64_t m_grace = 0;
    uint64_t m_consumedAt = 0;
    uint64_t m_peak = 0;
};

class TrialPlanner {
  public:
    TrialPlanner() : m_shifts(candidateShifts()), m_core(kCoreShiftCount) {}

    explicit TrialPlanner(std::vector<int> shifts)
        : m_shifts(std::move(shifts)), m_core(m_shifts.size()) {}

    bool empty() const {
        return m_shifts.empty();
    }

    int current() const {
        return m_shifts[m_index];
    }

    size_t index() const {
        return m_index;
    }

    size_t total() const {
        return m_shifts.size();
    }

    bool record(bool reachedEnd, uint64_t frame) {
        m_trials.push_back({m_shifts[m_index], reachedEnd, frame});

        if (reachedEnd || m_index + 1 >= m_shifts.size()) {
            m_done = true;
            return false;
        }

        if (m_index + 1 == m_core && !hasGradient()) {
            m_done = true;
            return false;
        }

        ++m_index;
        return true;
    }

    bool done() const {
        return m_done;
    }

    std::vector<Trial> const& trials() const {
        return m_trials;
    }

    Decision decide(double framerate) const {
        return macro_repair::decide(m_trials, framerate);
    }

  private:
    bool hasGradient() const {
        if (m_trials.empty())
            return false;

        uint64_t baseline = m_trials.front().frame;
        for (auto const& trial : m_trials) {
            if (trial.frame > baseline + kGradientMargin)
                return true;
        }

        return false;
    }

    std::vector<int> m_shifts;
    size_t m_core = 0;
    std::vector<Trial> m_trials;
    size_t m_index = 0;
    bool m_done = false;
};

}
