#include "macro_repair_flow.hpp"

#include "macro_repair.hpp"
#include "../core/macro_conversion.hpp"

#include <memory>
#include <optional>
#include <string>
#include <unordered_set>

using namespace geode::prelude;

namespace macro_repair_flow {
namespace {

constexpr char const* kTestSpeed = "6.0";

enum class Phase { Waiting, Running };

struct SavedSettings {
    bool lockDelta = false;
    bool lockDeltaFast = false;
    bool lockDeltaRealTime = false;
    bool lockDeltaUseVisualUpdates = false;
    bool speedhackEnabled = false;
    bool stopPlaying = false;
    bool frameFixes = false;
    bool inputFixes = false;
    int frameOffset = 0;
    std::string speed;
};

struct Session {
    std::filesystem::path path;
    BotReplay original;
    BotReplay base;
    macro_repair::Report report;
    macro_repair::TrialPlanner planner;
    macro_repair::TrialWatch watch;
    macro_repair::VersionInfo version;
    macro_repair::FixStyle style = macro_repair::FixStyle::None;
    Phase phase = Phase::Waiting;
    bool trialLive = false;
    bool pendingNext = false;
    bool finishing = false;
    bool settingsApplied = false;
    uint64_t lastInputFrame = 0;
    SavedSettings saved;
};

std::optional<Session> g_session;
std::unordered_set<std::string> g_declined;

void begin(std::filesystem::path const& path);
void startTrial();
void conclude(bool tested, std::string const& skipReason);

std::string pathKey(std::filesystem::path const& path) {
    return geode::utils::string::pathToString(path);
}

SaveFormat formatFor(std::filesystem::path const& path) {
    auto ext = path.extension();
    if (ext == ".gdr2")
        return SaveFormat::GDR2;
    if (ext == ".gdr")
        return SaveFormat::GDR1;
    if (ext == ".json")
        return SaveFormat::JSON;
    return SaveFormat::GDR2;
}

void notify(std::string const& text, NotificationIcon icon, float seconds = 1.5f) {
    Notification::create(text, icon, seconds)->show();
}

void alertBox(std::string const& title, std::string const& body) {
    FLAlertLayer::create(title.c_str(), body, "OK")->show();
}

void applySettings(Session& session) {
    auto& bot = Bot::get();

    session.saved.lockDelta = bot.lockDelta;
    session.saved.lockDeltaFast = bot.lockDeltaFast;
    session.saved.lockDeltaRealTime = bot.lockDeltaRealTime;
    session.saved.lockDeltaUseVisualUpdates = bot.lockDeltaUseVisualUpdates;
    session.saved.speedhackEnabled = bot.speedhackEnabled;
    session.saved.stopPlaying = bot.stopPlaying;
    session.saved.frameFixes = bot.frameFixes;
    session.saved.inputFixes = bot.inputFixes;
    session.saved.frameOffset = bot.frameOffset;
    session.saved.speed = bot.mod->getSavedValue<std::string>("macro_speedhack");

    bot.lockDelta = true;
    bot.lockDeltaFast = false;
    bot.lockDeltaRealTime = true;
    bot.lockDeltaUseVisualUpdates = false;
    bot.speedhackEnabled = true;
    bot.stopPlaying = false;
    bot.frameFixes = session.style == macro_repair::FixStyle::Frame;
    bot.inputFixes = session.style == macro_repair::FixStyle::Input;
    bot.frameOffset = 0;
    bot.mod->setSavedValue<std::string>("macro_speedhack", kTestSpeed);
    bot.updater.resetStepState();

    session.settingsApplied = true;
}

void restoreSettings(Session& session) {
    if (!session.settingsApplied)
        return;

    auto& bot = Bot::get();
    bot.lockDelta = session.saved.lockDelta;
    bot.lockDeltaFast = session.saved.lockDeltaFast;
    bot.lockDeltaRealTime = session.saved.lockDeltaRealTime;
    bot.lockDeltaUseVisualUpdates = session.saved.lockDeltaUseVisualUpdates;
    bot.speedhackEnabled = session.saved.speedhackEnabled;
    bot.stopPlaying = session.saved.stopPlaying;
    bot.frameFixes = session.saved.frameFixes;
    bot.inputFixes = session.saved.inputFixes;
    bot.frameOffset = session.saved.frameOffset;
    bot.mod->setSavedValue<std::string>("macro_speedhack", session.saved.speed);
    bot.updater.resetStepState();

    if (!bot.speedhackEnabled)
        Bot::updatePitch(1.f);

    session.settingsApplied = false;
}

std::string styleName(macro_repair::FixStyle style) {
    switch (style) {
        case macro_repair::FixStyle::Frame:
            return "Frame Fixes";
        case macro_repair::FixStyle::Input:
            return "Input Fixes";
        default:
            return "Vanilla";
    }
}

std::string testNote(Session const& session) {
    std::string note = fmt::format("Tested as a <cy>{}</c> macro.", styleName(session.style));

    if (session.saved.frameOffset != 0) {
        note += fmt::format(
            " Your Frame Offset setting is <cy>{}</c>. The test ran with it at 0, so set it back "
            "to 0 to play the repaired macro.",
            session.saved.frameOffset);
    }

    return note;
}

std::string shiftsTried(Session const& session) {
    std::string out;

    for (auto const& trial : session.planner.trials()) {
        if (!out.empty())
            out += ", ";

        out += trial.shift == 0 ? std::string("0") : fmt::format("{:+}", trial.shift);
    }

    return out;
}

void loadIntoBot(BotReplay replay, bool restartPlayback) {
    auto& bot = Bot::get();
    bot.replay = std::move(replay);
    bot.replay.canChangeFPS = false;
    bot.replay.xdBotMacro = bot.replay.botInfo.name == "xdBot";
    bot.currentAction = 0;
    bot.currentFrameFix = 0;

    if (restartPlayback && bot.state == state::playing)
        bot.restart = true;

    Bot::updateMacroTPS();
}

std::optional<std::string> blocker(BotReplay const& replay) {
    auto& bot = Bot::get();
    auto* pl = PlayLayer::get();

    if (!pl)
        return std::string("No level is open. Open the level this macro was recorded on and load "
                           "the macro again from inside it to run the timing test.");

    if (replay.levelInfo.id != 0 &&
        static_cast<uint32_t>(pl->m_level->m_levelID.value()) != replay.levelInfo.id) {
        return fmt::format(
            "This macro was recorded on <cy>{}</c> (ID {}). Open that level and load the macro "
            "again to run the timing test.",
            replay.levelInfo.name,
            replay.levelInfo.id);
    }

    if (pl->m_levelEndAnimationStarted || pl->m_hasCompletedLevel)
        return std::string("The level has already been completed. Restart the level and load the "
                           "macro again to run the timing test.");

    if (pl->m_isPracticeMode)
        return std::string("Practice mode is on. Leave practice mode and load the macro again to "
                           "run the timing test.");

    if (bot.state == state::recording)
        return std::string("Recording is active. Stop recording and load the macro again to run "
                           "the timing test.");

    if (bot.frameStepper)
        return std::string("The frame stepper is on. Turn it off and load the macro again to run "
                           "the timing test.");

#ifndef GEODE_IS_IOS
    if (bot.renderer.recording)
        return std::string("The renderer is recording. Stop it and load the macro again to run "
                           "the timing test.");
#endif

    return std::nullopt;
}

std::string cleanupText(macro_repair::Report const& report) {
    std::vector<std::string> parts;

    auto add = [&](size_t count, char const* label) {
        if (count > 0)
            parts.push_back(fmt::format("{} ({})", label, count));
    };

    add(report.outOfOrderInputs, "inputs put back in order");
    add(report.duplicateInputs, "duplicate inputs removed");
    add(report.orphanReleases, "stray releases removed");
    add(report.invalidButtons, "invalid inputs removed");
    add(report.outOfOrderFixes, "frame fixes put back in order");
    add(report.duplicateFixes, "duplicate frame fixes removed");
    add(report.invalidFixes, "broken frame fixes removed");

    if (report.badFramerate)
        parts.push_back("framerate reset to 240");

    std::string text;
    for (size_t i = 0; i < parts.size(); ++i)
        text += (i == 0 ? "" : ", ") + parts[i];

    return text;
}

std::optional<std::filesystem::path> makeBackup(std::filesystem::path const& path,
                                                std::string const& versionText) {
    std::error_code ec;
    std::filesystem::path target;

    for (int i = 0; i < 1000; ++i) {
        target = path;
        target += fmt::format(".v{}{}.bak", versionText, i == 0 ? "" : fmt::format("-{}", i));
        if (!std::filesystem::exists(target, ec))
            break;
    }

    std::filesystem::copy_file(path, target, std::filesystem::copy_options::none, ec);
    if (ec)
        return std::nullopt;

    return target;
}

bool writeReplay(BotReplay& replay, std::filesystem::path const& path) {
    auto dataResult = macro_conversion::exportData(replay, formatFor(path));
    if (dataResult.isErr())
        return false;

    auto data = std::move(dataResult).unwrap();
    if (data.empty())
        return false;

    auto temp = path;
    temp += ".tmp";

    if (geode::utils::file::writeBinary(temp, data).isErr())
        return false;

    std::error_code ec;
    std::filesystem::rename(temp, path, ec);
    if (ec) {
        std::filesystem::remove(temp, ec);
        return false;
    }

    return true;
}

BotReplay buildFinal(Session const& session, int shift, bool stamp) {
    BotReplay out = session.base;
    macro_repair::shiftFrames(out.inputs, out.frameFixes, shift);

    if (!out.inputs.empty() && out.framerate > 0.f)
        out.duration = static_cast<float>(out.inputs.back().frame) / out.framerate;

    if (stamp)
        out.botInfo.version = getModVersionInt();

    return out;
}

void commit(std::shared_ptr<Session> session, int shift, bool stamp, std::string headline) {
    auto repaired = buildFinal(*session, shift, stamp);

    auto backup = makeBackup(session->path, session->version.text);
    if (!backup) {
        loadIntoBot(session->original, false);
        alertBox("Macro Repair",
                 "<cr>Nothing was changed.</c> A backup of the original macro could not be "
                 "created, so it was left untouched.");
        return;
    }

    if (!writeReplay(repaired, session->path)) {
        loadIntoBot(session->original, false);
        alertBox("Macro Repair",
                 fmt::format("<cr>Saving failed.</c> Your original macro is untouched. A copy was "
                             "also kept as <cy>{}</c>.",
                             geode::utils::string::pathToString(backup->filename())));
        return;
    }

    loadIntoBot(repaired, true);

    std::string body = headline;
    auto cleanup = cleanupText(session->report);
    if (!cleanup.empty())
        body += "\n\nCleanup: " + cleanup + ".";

    body += fmt::format("\n\nThe original was saved as <cy>{}</c>.",
                        geode::utils::string::pathToString(backup->filename()));

    alertBox("Macro Repair", body);
}

void conclude(bool tested, std::string const& skipReason) {
    if (!g_session)
        return;

    auto session = std::make_shared<Session>(std::move(*g_session));
    g_session.reset();
    restoreSettings(*session);

    auto decision = tested ? session->planner.decide(session->base.framerate)
                           : macro_repair::Decision{};
    bool hasCleanup = !session->report.clean();

    if (!tested) {
        log::info("[Macro Repair] timing test skipped: {}", skipReason);

        if (!hasCleanup) {
            loadIntoBot(session->original, false);
            alertBox("Macro Repair",
                     "<cy>Timing was not tested, so the macro was not changed.</c>\n\n" +
                         skipReason + "\n\nThe macro file itself has no structural problems.");
            return;
        }

        std::string head = "<cg>Structural problems repaired.</c>\n\nTiming was not tested.\n\n" +
                           skipReason;
        commit(session, 0, false, head);
        return;
    }

    log::info("[Macro Repair] decision: shift {:+}, verified {}, improved {}, baseline frame {}, "
              "chosen frame {}",
              decision.shift,
              decision.verified,
              decision.improved,
              decision.baselineFrame,
              decision.chosenFrame);

    if (decision.verified) {
        std::string head;
        if (decision.shift == 0) {
            head = "<cg>No timing problems found.</c>\n\nThe macro played through in the test "
                   "run, so it is now marked as compatible with this version of xdBot.";
        } else {
            head = fmt::format(
                "<cg>Timing repaired.</c>\n\nEvery input and frame fix was shifted by <cy>{:+}</c> "
                "frames. The macro now plays through in the test run.",
                decision.shift);
        }
        head += "\n\n" + testNote(*session);
        commit(session, decision.shift, true, head);
        return;
    }

    if (decision.improved) {
        auto text = fmt::format(
            "A shift of <cy>{:+}</c> frames helps: the macro now survives until frame <cy>{}</c> "
            "instead of frame <cy>{}</c>, but it still does not play through.\n\n{}\n\nApply "
            "this shift and save?",
            decision.shift,
            decision.chosenFrame,
            decision.baselineFrame,
            testNote(*session));

        int shift = decision.shift;

        geode::createQuickPopup(
            "Macro Repair",
            text,
            "Keep Original",
            "Apply Shift",
            [session, hasCleanup, shift](auto, bool apply) {
                if (apply) {
                    commit(session,
                           shift,
                           false,
                           "<cy>Timing partly repaired.</c>\n\nThe macro still does not play "
                           "through, so it was not marked as compatible.");
                    return;
                }

                g_declined.insert(pathKey(session->path));

                if (hasCleanup) {
                    commit(session,
                           0,
                           false,
                           "<cg>Structural problems repaired.</c>\n\nThe timing shift was not "
                           "applied.");
                    return;
                }

                loadIntoBot(session->original, false);
            });
        return;
    }

    std::string head = fmt::format(
        "<cr>No timing fix found.</c>\n\nThe macro died around frame <cy>{}</c> in every variant "
        "that was tested. Something else may differ from where it was recorded, such as the level "
        "version, the accuracy mode or the seed.\n\nShifts tried: <cy>{}</c>.\n{}",
        decision.baselineFrame,
        shiftsTried(*session),
        testNote(*session));

    g_declined.insert(pathKey(session->path));

    if (hasCleanup) {
        commit(session, 0, false, head);
        return;
    }

    loadIntoBot(session->original, false);
    alertBox("Macro Repair", head);
}

void startTrial() {
    if (!g_session)
        return;

    auto& session = *g_session;
    auto& bot = Bot::get();

    if (!PlayLayer::get())
        return cancelTest();

    if (!session.settingsApplied)
        applySettings(session);

    BotReplay candidate = session.base;
    macro_repair::shiftFrames(candidate.inputs, candidate.frameFixes, session.planner.current());
    candidate.canChangeFPS = false;
    candidate.xdBotMacro = true;
    session.lastInputFrame = candidate.inputs.back().frame;
    session.watch.start(session.lastInputFrame, macro_repair::graceFrames(candidate.framerate));

    bot.replay = std::move(candidate);
    bot.currentAction = 0;
    bot.currentFrameFix = 0;

    if (bot.state != state::playing) {
        Bot::togglePlaying();
        if (bot.state != state::playing)
            return cancelTest();
    }

    bot.restart = true;
    session.trialLive = true;
    Bot::updateMacroTPS();

    notify(fmt::format("Macro Repair: test {}, shift {:+}",
                       session.planner.index() + 1,
                       session.planner.current()),
           NotificationIcon::Loading);
}

void endTrial(bool reachedEnd, int frame) {
    auto& session = *g_session;
    session.trialLive = false;

    log::info("[Macro Repair] trial {}/{} (shift {:+}): {} at frame {}",
              session.planner.index() + 1,
              session.planner.total(),
              session.planner.current(),
              reachedEnd ? "reached the end" : "died",
              frame);

    bool next = session.planner.record(reachedEnd, static_cast<uint64_t>(std::max(frame, 0)));
    if (next) {
        session.pendingNext = true;
        return;
    }

    session.finishing = true;
    Loader::get()->queueInMainThread([] {
        if (g_session && g_session->finishing)
            conclude(true, "");
    });
}

void begin(std::filesystem::path const& path) {
    if (g_session)
        return;

    log::info("[Macro Repair] checking {}", path);

    auto loaded = macro_conversion::load(path);
    if (loaded.replay.inputs.empty()) {
        alertBox("Macro Repair", "This macro could not be read.");
        return;
    }

    Session session;
    session.path = path;
    session.original = loaded.replay;
    session.base = loaded.replay;
    session.version = macro_repair::describeVersion(session.original.botInfo.name,
                                                    session.original.botInfo.version);

    double framerate = session.base.framerate;
    session.report =
        macro_repair::repair(session.base.inputs, session.base.frameFixes, framerate);
    session.base.framerate = static_cast<float>(framerate);

    if (session.base.inputs.empty()) {
        alertBox("Macro Repair", "This macro has no valid inputs left after checking it.");
        return;
    }

    session.style = macro_repair::inferFixStyle(session.base.inputs, session.base.frameFixes);

    log::info("[Macro Repair] {} inputs, {} frame fixes ({}), recorded on xdBot {}, {} problems "
              "found",
              session.base.inputs.size(),
              session.base.frameFixes.size(),
              styleName(session.style),
              session.version.text,
              session.report.changes());

    auto reason = blocker(session.base);

    g_session.emplace(std::move(session));

    if (reason)
        return conclude(false, *reason);

    auto* pl = PlayLayer::get();
    if (pl && pl->m_isPaused) {
        notify("The timing test starts when you resume the game", NotificationIcon::Info, 3.f);
        g_session->phase = Phase::Waiting;
        return;
    }

    g_session->phase = Phase::Running;
    startTrial();
}

}

void offer(std::filesystem::path const& path, BotReplay const& replay) {
    if (g_session)
        return;

    if (!Mod::get()->getSettingValue<bool>("macro_repair_prompt"))
        return;

    if (path.extension() == ".xd")
        return;

    auto version = macro_repair::describeVersion(replay.botInfo.name, replay.botInfo.version);
    log::info("[Macro Repair] loaded macro from bot '{}' version {} ({})",
              replay.botInfo.name,
              replay.botInfo.version,
              version.text);

    if (version.era != macro_repair::Era::Legacy)
        return;

    auto key = pathKey(path);
    if (g_declined.contains(key))
        return;

    auto text = fmt::format(
        "This macro was recorded using an older version of xdBot (<cy>v{}</c>) and may be prone "
        "to desync, would you like xdBot to check and test it for errors and, if found, repair "
        "them?",
        version.text);

    geode::createQuickPopup("Older Macro Detected",
                            text,
                            "Not Now",
                            "Check",
                            [path, key](auto, bool check) {
                                if (!check) {
                                    g_declined.insert(key);
                                    return;
                                }
                                begin(path);
                            });
}

bool isTesting() {
    return g_session && g_session->phase == Phase::Running && Bot::get().state == state::playing;
}

bool interceptDeath() {
    if (!isTesting())
        return false;

    auto& session = *g_session;
    if (session.trialLive && !Bot::get().restart) {
        session.watch = macro_repair::TrialWatch();
        endTrial(false, Bot::getCurrentFrame());
    }

    return true;
}

void onStep(PlayLayer* pl, int frame) {
    if (!g_session || g_session->phase != Phase::Running)
        return;

    auto& session = *g_session;
    auto& bot = Bot::get();

    if (session.pendingNext) {
        session.pendingNext = false;
        startTrial();
        return;
    }

    if (!session.trialLive || bot.restart)
        return;

    bool completed = pl->m_levelEndAnimationStarted || pl->m_hasCompletedLevel;
    bool consumed = bot.currentAction >= bot.replay.inputs.size();

    auto observation = session.watch.observe(static_cast<uint64_t>(std::max(frame, 0)),
                                             completed,
                                             consumed);
    if (observation.signal == macro_repair::Signal::Running)
        return;

    endTrial(observation.signal == macro_repair::Signal::Reached,
             static_cast<int>(observation.frame));
}

void tick(PlayLayer* pl) {
    if (!g_session)
        return;

    auto& session = *g_session;

    if (session.phase == Phase::Waiting) {
        if (!pl->m_isPaused) {
            session.phase = Phase::Running;
            startTrial();
        }
        return;
    }

    if (!session.finishing && Bot::get().state != state::playing)
        cancelTest();
}

void cancelTest() {
    if (!g_session)
        return;

    auto session = std::move(*g_session);
    g_session.reset();
    restoreSettings(session);
    loadIntoBot(session.original, false);
    notify("Macro repair test cancelled", NotificationIcon::Warning, 2.f);
}

}
