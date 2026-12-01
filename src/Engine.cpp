// Playback, xdBot link, cache and the trajectory-based analyser.
#include "XFC.hpp"
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <map>
#include <algorithm>
#include <fstream>
#include <cmath>
#include <tuple>
#include <chrono>

namespace xfc {

// Frame = the game's own physics-step counter (GJGameState::m_currentProgress): the same number xdBot stamps on every
// input, +1 per 1/240 s step, 0 on a fresh attempt, saved/restored with every checkpoint, unaffected by timewarp / TPS.
int currentFrame(GJBaseGameLayer* gl) { return gl ? gl->m_gameState.m_currentProgress : 0; }

// Runs a callback once, a moment later, on the running scene (used to start things after the pause menu closed / a level loaded).
namespace {
struct Later : CCNode {
    std::function<void()> fn;
    static void run(CCNode* parent, float delay, std::function<void()> f) {
        if (!parent) return;
        auto n = new Later();
        if (!n->init()) { delete n; return; }
        n->autorelease(); n->fn = std::move(f);
        parent->addChild(n);
        n->scheduleOnce(schedule_selector(Later::fire), delay);
    }
    void fire(float) { auto f = std::move(fn); this->removeFromParent(); if (f) f(); }
};
// close the pause menu if the level is paused; returns true when it was paused
bool resumeIfPaused(PlayLayer* pl) {
    if (!pl || !pl->m_isPaused) return false;
    if (auto scene = CCDirector::get()->getRunningScene())
        if (auto pause = scene->getChildByType<PauseLayer>(0)) pause->onResume(nullptr);
    return true;
}
}

// TPS the loaded macro was recorded at: frames in the .gdr are physics steps of THAT rate, so the analyser and the
// playback must step at the same rate (a 480 TPS macro stepped at 240 TPS would be measured completely wrong).
double macroTps() {
    double f = (double)State::get().macro.fps;
    return (f >= 30.0 && f <= 4800.0) ? f : 240.0;
}

double activeTps() {
    auto& s = State::get();
    if (s.simulating) return macroTps() * (s.hiMode ? s.hiMul : 1);
    if (s.playing) return macroTps();
    auto& c = cfgFast();
    return c.tpsOn ? (double)c.tps : 240.0;
}

void applyFps() {
    if (!optB("fps-enabled")) return;
    double fps = (double)optI("fps");
    CCDirector::get()->setAnimationInterval(1.0 / fps);
}

bool State::levelMatches(std::string& why) {
    auto pl = PlayLayer::get();
    if (!pl || !pl->m_level || macro.levelId <= 0) return true;
    if (pl->m_level->m_levelID.value() == macro.levelId) return true;
    why = fmt::format("This macro is for \"{}\" (id {}), you are in a different level", macro.levelName, macro.levelId);
    return false;
}

void State::analyzeAndPlay() {
    // PLAY: analyse first when there is no analysis yet (so frames are counted and shown), then play by itself
    if (!ensureMacro()) return;
    if (windows.empty()) { playAfter = true; startAnalysis(); if (phase != Phase::Recording && !starting) { playAfter = false; startPlayback(); } return; }
    startPlayback();
}

bool State::enterLevel(int action) {
    if (macro.levelId <= 0) { status = "Open the macro's level first, then press the button"; return false; }
    auto lvl = GameLevelManager::get()->getSavedLevel(macro.levelId);
    if (!lvl) { status = fmt::format("Level {} is not saved on this device - open it once from the level list, then press again", macro.levelId); return false; }
    pending = action; starting = true;
    status = fmt::format("Opening level \"{}\"...", lvl->m_levelName.c_str());
    CCDirector::get()->replaceScene(CCTransitionFade::create(0.5f, PlayLayer::scene(lvl, false, false)));
    return true;
}

void onLevelReady(PlayLayer* pl) {
    auto& s = State::get();
    int action = s.pending; s.pending = 0;
    if (!action || !pl) { s.starting = false; return; }
    Later::run(pl, 0.7f, [action] {
        auto& st = State::get(); st.starting = false;
        if (!PlayLayer::get()) return;
        if (action == 1) st.startAnalysis(); else st.analyzeAndPlay();
    });
}

std::filesystem::path State::xfcDir() {
    auto d = Mod::get()->getSaveDir() / "macros";
    std::error_code ec; std::filesystem::create_directories(d, ec);
    return d;
}

bool State::xdbotLoaded() const { return Loader::get()->getLoadedMod("zilko.xdbot") != nullptr; }

std::filesystem::path State::xdbotFolder() {
    std::error_code ec;
    if (auto xd = Loader::get()->getLoadedMod("zilko.xdbot")) {
        std::filesystem::path p;
        if (xd->hasSetting("macros_folder")) p = xd->getSettingValue<std::filesystem::path>("macros_folder");   // xdBot's own "Macro Save Location"
        if (p.empty()) p = xd->getSaveDir() / "macros";
        std::filesystem::create_directories(p, ec);
        return p;
    }
    // xdBot not loaded (or not installed): its default macro folder sits next to XFC's own save folder
    auto guess = Mod::get()->getSaveDir().parent_path() / "zilko.xdbot" / "macros";
    if (std::filesystem::is_directory(guess, ec)) return guess;
    return {};
}

bool State::sendToXdbot() {
    if (!macro.ok() || macroPath.empty()) { status = "Load a macro first"; return false; }
    auto dir = xdbotFolder();
    if (dir.empty()) { status = "xdBot is not installed / loaded"; return false; }
    std::error_code ec;
    std::filesystem::copy_file(macroPath, dir / macroName, std::filesystem::copy_options::overwrite_existing, ec);
    status = ec ? "Copy to xdBot failed: " + ec.message() : "Sent to xdBot - open xdBot > Load and pick " + macroName;
    return !ec;
}

std::vector<std::filesystem::path> State::findMacros() {
    std::vector<std::filesystem::path> out, dirs{xfcDir()};
    auto xf = xdbotFolder(); if (!xf.empty()) dirs.push_back(xf);
    for (auto& d : dirs) {
        std::error_code ec;
        // two levels deep: some xdBot setups keep macros in sub-folders
        for (auto it = std::filesystem::recursive_directory_iterator(d, std::filesystem::directory_options::skip_permission_denied, ec);
             !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
            std::error_code e2;
            if (it->is_directory(e2) && it.depth() >= 1) { it.disable_recursion_pending(); continue; }   // never deeper than one sub-folder
            if (e2 || !it->is_regular_file(e2) || e2 || !endsWithGdr(it->path().string())) continue;      // .gdr only (any letter case)
            out.push_back(it->path());
        }
    }
    std::sort(out.begin(), out.end(), [](auto& a, auto& b) {
        auto x = a.filename().string(), y = b.filename().string();
        for (auto& c : x) c = (char)std::tolower((unsigned char)c);
        for (auto& c : y) c = (char)std::tolower((unsigned char)c);
        return x < y;
    });
    out.erase(std::unique(out.begin(), out.end(), [](auto& a, auto& b) { return a.filename() == b.filename(); }), out.end());
    // recent macros first (most recently loaded = first), everything else keeps the alphabetical order
    std::vector<std::filesystem::path> ordered;
    for (auto& r : recents()) {
        auto it = std::find_if(out.begin(), out.end(), [&](auto& a) { return a.string() == r; });
        if (it == out.end()) continue;
        ordered.push_back(*it); out.erase(it);
    }
    ordered.insert(ordered.end(), out.begin(), out.end());
    return ordered;
}

std::vector<std::string> State::recents() const {
    return Mod::get()->getSavedValue<std::vector<std::string>>("recent-macros", {});
}
void State::pushRecent(const std::string& path) {
    if (path.empty()) return;
    auto r = recents();
    r.erase(std::remove(r.begin(), r.end(), path), r.end());
    r.insert(r.begin(), path);
    if (r.size() > 30) r.resize(30);
    Mod::get()->setSavedValue<std::vector<std::string>>("recent-macros", r);
}

// A run captured from the real inputs becomes the macro (name "xdBot live run"): analysable / playable like any file.
bool State::commitCapture(bool force) {
    if (cap.empty()) { status = "Nothing captured yet - play the macro with xdBot first"; return false; }
    if (!force && cap.size() < 2) return false;
    std::vector<Input> in = cap;
    std::stable_sort(in.begin(), in.end(), [](const Input& a, const Input& b) { return a.frame < b.frame; });
    if (liveMacro && macro.inputs.size() == in.size()) {          // the same run again: keep the analysis it already has
        bool same = true;
        for (size_t i = 0; i < in.size() && same; i++) { auto& a = in[i]; auto& b = macro.inputs[i]; same = a.frame == b.frame && a.button == b.button && a.down == b.down && a.player2 == b.player2; }
        if (same) return true;
    }
    stopPlayback(); clearResults();
    Macro m; m.botName = "XFC live"; m.fps = macroTps(); m.inputs = std::move(in);
    if (auto pl = PlayLayer::get()) if (pl->m_level) { m.levelId = pl->m_level->m_levelID.value(); m.levelName = std::string(pl->m_level->m_levelName.c_str()); }
    macro = std::move(m); macroPath.clear(); macroName = "xdBot live run"; liveMacro = true;
    status = fmt::format("Captured {} real inputs  |  not analysed yet - press ANALYZE", macro.inputs.size());
    return true;
}

std::string State::lastMacro() const { return Mod::get()->getSavedValue<std::string>("last-macro", ""); }

// Makes sure a macro is loaded: keeps the current one, else the remembered one, else the first one found.
bool State::ensureMacro() {
    if (macro.ok()) return true;
    std::error_code ec;
    auto last = lastMacro();
    if (!last.empty() && std::filesystem::exists(last, ec) && loadMacro(last)) return true;
    for (auto& f : findMacros()) if (loadMacro(f)) return true;
    status = "No .gdr macro found - press UPLOAD, or put the file in the xdBot macros folder";
    return false;
}

void State::clearResults() { windows.clear(); clickInput.clear(); inputClick.clear(); summary = {}; phase = Phase::Idle; progress = 0; }

bool State::loadMacro(const std::filesystem::path& p) {
    stopPlayback(); clearResults();
    auto m = loadMacroFile(p.string());
    if (!m.ok()) {
        status = m.error.empty() ? "Failed to load macro" : m.error;
        log::error("XFC loadMacro failed: {} ({})", status, p.string());
        return false;
    }
    macro = std::move(m);
    macroPath = p.string();
    macroName = p.filename().string();
    liveMacro = false;
    Mod::get()->setSavedValue<std::string>("last-macro", macroPath);
    pushRecent(macroPath);                                    // the loaded macro is always the first one in the list

    // No made-up windows: click windows come only from the real physics analysis (or its cache).
    windows.clear(); clickInput.clear(); inputClick.clear(); summary = {}; phase = Phase::Idle; progress = 0;
    status = fmt::format("{}  |  {} inputs  |  not analysed yet", macroName, macro.inputs.size());
    if (macro.fps > 1 && std::abs(macro.fps - 240.0) > 0.5)
        status += fmt::format("  (fps {:.0f})", macro.fps);

    if (loadCache()) {
        progress = 1.f;
        status = fmt::format("{}  |  {} inputs  |  {} clicks  |  tightest {:.3f}f  [cache]", macroName, macro.inputs.size(), summary.total, summary.tightest);
        if (macro.fps > 1 && std::abs(macro.fps - 240.0) > 0.5) status += fmt::format("  (fps {:.0f})", macro.fps);
    }
    log::info("XFC loaded {} — {} inputs, {} click windows", macroName, macro.inputs.size(), windows.size());
    return true;
}

std::filesystem::path State::cachePath() const {
    auto d = Mod::get()->getSaveDir() / "cache";
    std::error_code ec; std::filesystem::create_directories(d, ec);
    uint64_t h = 1469598103934665603ull;                       // content hash: an edited / different macro with the same name never reuses a stale cache
    for (auto& in : macro.inputs) { h ^= ((uint64_t)in.frame << 3) ^ ((uint64_t)in.button << 1) ^ (in.down ? 1u : 0u) ^ (in.player2 ? 0x100u : 0u); h *= 1099511628211ull; }
    std::string safe = macroName; for (auto& c : safe) if (!std::isalnum((unsigned char)c) && c != '.' && c != '-' && c != '_') c = '_';
    return d / fmt::format("{}_{}_{:016x}_v6.xfc", safe, macro.inputs.size(), h);
}

void State::saveCache() {
    std::ofstream f(cachePath());
    for (size_t i = 0; i < windows.size(); i++) {
        auto& w = windows[i];
        f << clickInput[i] << ' ' << w.early << ' ' << w.late << ' ' << w.fracEarly << ' ' << w.fracLate << ' ' << w.blockedEarly << ' ' << w.blockedLate
          << ' ' << w.gapEarly << ' ' << w.gapLate << ' ' << w.baseDies << ' ' << w.capped << ' ' << w.frames << ' ' << w.tier << '\n';
    }
}

bool State::loadCache() {
    std::ifstream f(cachePath()); if (!f) return false;
    windows.clear(); clickInput.clear();
    size_t idx; Window w;
    while (f >> idx >> w.early >> w.late >> w.fracEarly >> w.fracLate >> w.blockedEarly >> w.blockedLate >> w.gapEarly >> w.gapLate >> w.baseDies >> w.capped >> w.frames >> w.tier) {
        if (idx >= macro.inputs.size()) { windows.clear(); clickInput.clear(); return false; }   // stale / foreign cache
        w.tier = std::clamp(w.tier, 0, (int)kTierCount - 1);
        clickInput.push_back(idx); windows.push_back(w);
    }
    summary = summarize(windows); phase = windows.empty() ? Phase::Idle : Phase::Done;
    buildInputClick();
    return !windows.empty();
}

namespace { void clearHeld(GJBaseGameLayer* gl); }   // defined with the input injection below

static void restartLevel(PlayLayer* pl) {
    // a macro always starts at the very beginning - not at a practice checkpoint
    if (pl->m_levelSettings->m_platformerMode || pl->m_isPracticeMode) pl->resetLevelFromStart(); else pl->resetLevel();
    auto& s = State::get();
    if (s.playing || s.simulating) clearHeld(pl);
}

void State::startPlayback() {
    if (!ensureMacro()) return;
    auto pl = PlayLayer::get();
    if (!pl) { enterLevel(2); return; }
    { std::string why; if (!levelMatches(why)) { status = why; return; } }
    auto begin = [] {
        auto& s = State::get(); s.starting = false;
        auto pl = PlayLayer::get();
        if (!pl) return;
        s.run = s.macro.inputs; s.next = 0; s.nextClick = 0; s.playing = true;
        s.runFix = s.macro.fixes; s.nextFix = 0; s.deaths = 0; s.resetAnnounced();
        if (s.hud) s.hud->resetCounts();
        clearRings();
        restartLevel(pl);
        s.status = "Playing...";
    };
    if (resumeIfPaused(pl)) {                    // started from the pause menu: close it first, the paused game would never run the macro
        starting = true; status = "Starting...";
        Later::run(CCDirector::get()->getRunningScene(), 0.4f, begin);
        return;
    }
    begin();
}

void State::stopPlayback() { if (playing) { playing = false; status = "Stopped"; } }

void State::announce(size_t ordinal, int realFrame) {
    if (ordinal >= windows.size()) return;
    if (announced.size() != windows.size()) resetAnnounced();
    if (announced[ordinal]) return;                  // every click is shown exactly once per attempt
    announced[ordinal] = 1;
    auto& w = windows[ordinal];
    if (!w.relevant()) return;                       // free / empty click: no counter, no circle, no sound
    bool sub = w.early + w.late + 1 < 2;
    double gap = std::min(w.gapEarly > 0 ? w.gapEarly : 1e9, w.gapLate > 0 ? w.gapLate : 1e9);
    playTierSound(w.tier);
    if (hud) hud->onClick(w.tier, w.frames, w.ms(macro.fps), sub, gap > 1e8 ? -1 : gap);
    if (cfg().rings) if (auto pl = PlayLayer::get()) {
        auto& in = macro.inputs[clickInput[ordinal]];
        spawnRing(pl, realFrame >= 0 ? realFrame : (int)in.frame, true, in.player2, &w, macro.fps);
    }
}

// A press the game really received (xdBot's playback or ours). The frame-based announcer can drift by a frame or lose a click
// (that was the "only the first click is shown" bug); this one matches the real press to the nearest analysed click of the
// same button / player instead, so every click that is really played is shown, with the frame it really happened on.
void State::onRealPress(int frame, int button, bool player2) {
    if (windows.empty() || clickInput.size() != windows.size()) return;
    if (announced.size() != windows.size()) resetAnnounced();
    size_t best = windows.size(); int bestD = 1 << 30;
    for (size_t k = 0; k < clickInput.size(); k++) {
        if (announced[k]) continue;
        auto& in = macro.inputs[clickInput[k]];
        if (in.button != button || in.player2 != player2) continue;
        int d = std::abs((int)in.frame - frame);
        if (d <= 6 && d < bestD) { best = k; bestD = d; }
        else if ((int)in.frame > frame + 6) break;
    }
    if (best < windows.size()) announce(best, frame);
}

// ---------------------------------------------------------------- input injection
// A click can be silently ignored by the game when it still believes the button is held (state left over from the previous
// attempt, from a checkpoint, or from the player's own finger on the screen). That is exactly how "the macro clicks here but
// the click does not happen" arises, and every later window measured after such a lost click is wrong.
// So: (1) every run starts from a clean "nothing held" state, (2) the player's real touches are dropped while XFC drives
// the level, (3) a press that meets a still-held button is preceded by a release, so it always registers.
namespace {
void clearHeld(GJBaseGameLayer* gl) {
    if (!gl) return;
    gl->m_queuedButtons.clear();
    for (PlayerObject* p : {gl->m_player1, gl->m_player2}) {
        if (!p) continue;
        for (int b = 1; b <= 3; b++) p->m_holdingButtons[b] = false;
    }
}

void injectInput(GJBaseGameLayer* gl, const Input& in) {
    if (!gl) return;
    PlayerObject* p = in.player2 ? gl->m_player2 : gl->m_player1;
    bool tracked = p && in.button >= 1 && in.button <= 3;
    if (in.down && tracked && p->m_holdingButtons[in.button]) gl->handleButton(false, in.button, !in.player2);
    gl->handleButton(in.down, in.button, !in.player2);
    if (in.down && tracked && in.button == 1 && !p->m_holdingButtons[in.button]) {
        // the press was swallowed: do it once more (release first so the game accepts it) and log it
        log::warn("XFC: click at frame {} was ignored by the game, injecting it again", in.frame);
        gl->handleButton(false, in.button, !in.player2);
        gl->handleButton(true, in.button, !in.player2);
    }
}
// Injects ONE frame-group of due inputs per physics step. If a step was ever missed, a press and its release are not
// squeezed into the same step (that would cancel the click): the hold length is kept.
template <class F> void injectDue(const std::vector<Input>& run, size_t& next, long f, F&& each) {
    // like xdBot: EVERY input that is due is applied now (a release and the next press 1 frame apart both land on time)
    while (next < run.size() && (long)run[next].frame <= f) { each(run[next]); next++; }
}
// xdBot "Frame Fixes": positions forced on given frames (same rule as xdBot: a zero coordinate means "not recorded")
void applyFixes(GJBaseGameLayer* gl, const std::vector<Fix>& fx, size_t& nf, long f) {
    while (nf < fx.size() && f >= (long)fx[nf].frame) {
        auto& x = fx[nf];
        if (gl->m_player1 && x.p1x != 0.f && x.p1y != 0.f) gl->m_player1->setPosition({x.p1x, x.p1y});
        if (gl->m_gameState.m_isDualMode && gl->m_player2 && x.p2x != 0.f && x.p2y != 0.f) gl->m_player2->setPosition({x.p2x, x.p2y});
        nf++;
    }
}
}

// ---------------------------------------------------------------- hooks

class $modify(XFCBase, GJBaseGameLayer) {
    // TPS control - same technique as xdBot's TPS bypass (hooks update + getModifiedDelta)
    void update(float dt) {
        auto& s = State::get();
        // while the analyser drives the level, ONLY its own steps may advance the physics (otherwise the game's real-time
        // loop would run extra steps in between and the frame numbers / checkpoints would not match the macro)
        if (s.simulating && !s.stepping) { auto pl = PlayLayer::get(); if (pl && this == (GJBaseGameLayer*)pl) return; }
        double tps = activeTps();
        if (tps == 240.0 || s.simulating || !PlayLayer::get()) return GJBaseGameLayer::update(dt);
        float newDt = (float)(1.0 / tps);
        float realDt = dt + m_fields->leftOver;
        if (realDt > dt && newDt < dt) realDt = dt;
        auto t0 = std::chrono::high_resolution_clock::now();
        int mult = static_cast<int>(realDt / newDt);
        for (int i = 0; i < mult; ++i) {
            GJBaseGameLayer::update(newDt);
            if (std::chrono::high_resolution_clock::now() - t0 > std::chrono::duration<double, std::milli>(16.666f)) { mult = i + 1; break; }
        }
        m_fields->leftOver += dt - newDt * mult;
    }

    float getModifiedDelta(float dt) {
        double tps = activeTps();
        if (tps == 240.0 || !PlayLayer::get()) return GJBaseGameLayer::getModifiedDelta(dt);
        float newDt = (float)(1.0 / tps);
        if (0 < m_resumeTimer) { m_resumeTimer--; dt = 0.0; }
        float warp = m_gameState.m_timeWarp <= 1.0 ? m_gameState.m_timeWarp : 1.0f;
        double sum = dt + m_extraDelta;
        float steps = std::round(sum / (warp * newDt));
        double used = steps * warp * newDt;
        m_extraDelta = sum - used;
        return used;
    }

    struct Fields { float leftOver = 0.f; };

    void processQueuedButtons() {
        auto& s = State::get();
        if ((s.playing || s.simulating) && PlayLayer::get() && this == (GJBaseGameLayer*)PlayLayer::get()) m_queuedButtons.clear();   // the macro is the only input
        GJBaseGameLayer::processQueuedButtons();
    }

    // Inputs are injected AFTER the original processCommands and compared with the frame read AFTER it - exactly what xdBot's
    // handlePlaying does. (Before: injected before the call with the pre-step frame, i.e. one physics step later than xdBot:
    // "clicks late", every window shifted, and the re-simulation did not reproduce the recorded run.)
    void processCommands(float dt) {
        auto& s = State::get();
        auto pl = PlayLayer::get();
        bool mine = pl && this == (GJBaseGameLayer*)pl;
        int before = mine ? currentFrame(this) : 0;
        GJBaseGameLayer::processCommands(dt);
        if (!mine) return;
        int f = currentFrame(this);
        if (s.simulating) {
            long fs = s.hiMode ? s.hiStep + (long)(f - before) : (long)f;
            injectDue(s.run, s.next, fs, [&](const Input& in) { injectInput(this, in); });
            if (cfg().fixes) applyFixes(this, s.runFix, s.nextFix, fs);
            return;
        }
        if (s.playing) {
            if (m_player1 && m_player1->m_isDead) return;
            injectDue(s.run, s.next, f, [&](const Input& in) { injectInput(this, in); });
            if (cfg().fixes) applyFixes(this, s.runFix, s.nextFix, f);
            if (s.next >= s.run.size() && f > (int)s.run.back().frame + 240) s.playing = false;
        } else if (cfgFast().linkXd && cfg().xdLoaded && !s.windows.empty()) {
            f = std::max(0, f - cfg().xdOff);          // xdBot works with (frame - its Frame Offset setting)
            // xdBot (or you) drives the inputs: XFC follows the frame counter; real presses (handleButton below) announce too
            if (f < s.lastFrame || s.lastFrame < 0) {
                s.nextClick = 0; s.nextInput = 0; s.resetAnnounced(); if (s.hud) s.hud->resetCounts(); clearRings();
                while (s.nextClick < s.clickInput.size() && (int)s.macro.inputs[s.clickInput[s.nextClick]].frame < f) s.nextClick++;
            }
            while (s.nextClick < s.clickInput.size() && (int)s.macro.inputs[s.clickInput[s.nextClick]].frame <= f) {
                s.announce(s.nextClick);
                s.nextClick++;
            }
            s.lastFrame = f;
        }
    }

    // Live capture + real-press announcer. Runs after the original (xdBot's own hook has already done its work).
    void handleButton(bool down, int button, bool isPlayer1) {
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
        auto& s = State::get();
        auto pl = PlayLayer::get();
        if (!pl || this != (GJBaseGameLayer*)pl || s.simulating) return;
        int f = std::max(0, currentFrame(this) - (cfg().xdLoaded && cfg().linkXd ? cfg().xdOff : 0));
        bool p2 = !isPlayer1;
        if (s.playing) return;                                           // our own injection: already announced by frame
        if (cfgFast().capture) {
            if (!s.cap.empty() && f < s.cap.back().frame) s.cap.clear();   // a new attempt started
            Input in; in.frame = (uint32_t)std::max(0, f); in.button = button; in.down = down; in.player2 = p2;
            if (s.cap.size() < 200000) s.cap.push_back(in);
        }
        if (down && cfg().linkXd && !s.windows.empty()) s.onRealPress(f, button, p2);
    }
};

class $modify(XFCPlay, PlayLayer) {
    static void onModify(auto& self) {
        // our destroyPlayer must see the hazard BEFORE any noclip mod swallows the call, otherwise the analyser would
        // never notice a hazard touch while a noclip mod is on. Outside the analysis the original (and the chain) still runs.
        (void)self.setHookPriority("PlayLayer::destroyPlayer", Priority::First);
    }
    bool init(GJGameLevel* lvl, bool replay, bool dontCreate) {
        if (!PlayLayer::init(lvl, replay, dontCreate)) return false;
        auto& s = State::get();
        auto hud = Hud::create();
        if (this->m_uiLayer) this->m_uiLayer->addChild(hud, 9999); else this->addChild(hud, 9999);
        s.hud = hud; s.lastFrame = -1;
        cfg().refresh();
        applyFps();
        hud->setVisible(optB("show-hud"));
        return true;
    }
    void loadFromCheckpoint(CheckpointObject* c) {
        PlayLayer::loadFromCheckpoint(c);
        if (c) m_gameState.m_currentProgress = c->m_gameState.m_currentProgress;   // frame always matches the checkpoint
        auto& s = State::get();
        if (s.playing && !s.simulating) {
            s.next = 0; while (s.next < s.run.size() && (int)s.run[s.next].frame <= m_gameState.m_currentProgress) s.next++;
            s.nextFix = 0; while (s.nextFix < s.runFix.size() && (int)s.runFix[s.nextFix].frame <= m_gameState.m_currentProgress) s.nextFix++;
        }
    }
    void levelComplete() {
        auto& s = State::get();
        if (s.simulating) { s.simDone = true; return; }                            // analysis reached the end: no end screen
        if (s.playing) { s.playing = false; s.status = "Macro finished"; }
        if (cfg().capture && !s.playing && s.hasCapture() && (s.windows.empty() || s.liveMacro)) s.commitCapture(false);
        PlayLayer::levelComplete();
    }
    void resetLevel() {
        PlayLayer::resetLevel();
        auto& s = State::get();
        if (s.playing || s.simulating) clearHeld(this);        // a respawn never keeps a button "held" from the previous attempt
        clearRings();
        if (!s.simulating) { s.next = 0; s.nextFix = 0; s.nextClick = 0; s.nextInput = 0; s.lastFrame = -1; s.resetAnnounced(); if (s.hud) s.hud->resetCounts(); }   // a new attempt replays the macro from its first input
    }
    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        auto& s = State::get();
        if (s.hud && !s.simulating) s.hud->setFrame(currentFrame(this), dt);
    }
    void onQuit() {
        auto& s = State::get();
        s.hud = nullptr; s.playing = false; s.starting = false; s.pending = 0; s.playAfter = false;
        s.simulating = false; s.hiMode = false; s.hiMul = 1; s.simDied = false; s.simDone = false; s.baseRecording = false;
        if (s.phase == Phase::Recording || s.phase == Phase::Scanning) s.phase = Phase::Idle;
        clearRings(); stopTierSounds();
        PlayLayer::onQuit();
    }

    void destroyPlayer(PlayerObject* p, GameObject* hazard) {
        auto& s = State::get();
        if (!s.simulating) {
            if (s.playing) {
                // The macro died while XFC plays it: a desync. The old code restarted it for ever (the endless loop). Now it
                // is retried only as often as "Retries after a death" allows, then it stops with the frame it died on.
                s.deaths++;
                if (s.deaths > (int)cfg().retries) {
                    s.playing = false;
                    s.status = fmt::format("Macro died at frame {} - stopped (desync). Check the level / TPS / xdBot Accuracy", currentFrame(this));
                    if (s.hud) s.hud->setStatus("XFC: " + s.status, {255, 90, 100}, 10.f);
                }
            }
            PlayLayer::destroyPlayer(p, hazard); return;
        }
        // the first frames after a (re)spawn can report a stale contact with a spike at the spawn point: not a real death
        if (currentFrame(this) <= 2) return;
        // noclip support: hazards the RECORDED run touched are never a death (a noclip macro touches many). Phase 1 of the
        // analysis collects them; afterwards only a hazard the recorded run did NOT touch can end a moved-click run.
        uint64_t key = ((uint64_t)(uintptr_t)hazard << 1) | (p && p == m_player2 ? 1u : 0u);
        if (s.baseHazards.count(key)) return;
        if (s.baseRecording) {
            s.baseHazards.insert(key); s.baseContacts++;
            if (s.baseFirstFrame < 0) { s.baseFirstFrame = currentFrame(this); s.simHazard = hazard ? (int)hazard->m_objectID : -1; s.simDieX = p ? p->getPositionX() : 0; s.simDieY = p ? p->getPositionY() : 0; }
            return;
        }
        if (s.simDied) return;
        s.simDied = true;
        s.simDeathFrac = 0; s.simGap = 0;
        s.simHazard = hazard ? (int)hazard->m_objectID : -1;
        if (p) { s.simDieX = p->getPositionX(); s.simDieY = p->getPositionY(); }
        // distance still left / overshoot: depth inside the hazard vs. distance travelled per physics step
        if (p && hazard) {
            auto a = p->GameObject::getObjectRect(), b = hazard->getObjectRect();
            double ox = std::min(a.getMaxX(), b.getMaxX()) - std::max(a.getMinX(), b.getMinX());
            double oy = std::min(a.getMaxY(), b.getMaxY()) - std::max(a.getMinY(), b.getMinY());
            double pen = std::max(0.0, std::min(ox, oy));
            double step = std::max(0.01, (double)std::abs(p->getPositionX() - s.simPrevX));
            s.simGap = pen;
            s.simDeathFrac = std::clamp(1.0 - pen / step, 0.0, 1.0);
        }
        // original not called: no death effect / respawn - the analyser restores a checkpoint instead.
        // Works for either player, so dual mode and every gamemode go through the real game physics.
    }
};

// ---------------------------------------------------------------- analyser

namespace {

struct Ckpt { int frame; CheckpointObject* obj; size_t next, nextFix; };   // next / nextFix: how many inputs / fixes were already applied when it was taken

struct GDBackend : Backend {
    State& s; PlayLayer* pl; int maxShift, horizon;
    std::vector<Ckpt> ckpts;
    double frac[2] = {0, 0}, gap[2] = {0, 0};
    GDBackend(State& st, PlayLayer* p, int ms, int hz) : s(st), pl(p), maxShift(ms), horizon(hz) {}

    struct StepScope { State& st; StepScope(State& x) : st(x) { st.stepping = true; } ~StepScope() { st.stepping = false; } };

    bool stepOne() {
        if (s.simDone) return true;                          // level finished inside the simulation: nothing left to step
        StepScope scope(s);
        int f0 = currentFrame(pl);
        s.simPrevX = pl->m_player1->getPositionX();
        for (int tries = 0; tries < 400; tries++) {          // the game swallows the first updates after a restart
            pl->m_extraDelta = 0;
            pl->update((float)(1.0 / macroTps()) + 1e-6f);
            if (currentFrame(pl) > f0 || s.simDied || s.simDone) return true;
        }
        return false;
    }

    // After loading a checkpoint the game still remembers which buttons the PREVIOUS (failed) run was holding, and a
    // checkpoint stores no button state. Put the held-state back to exactly what the macro has at that frame - written
    // straight into the players so no extra click is generated - and drop commands queued by the old run.
    void syncHeld(size_t applied) {
        pl->m_queuedButtons.clear();
        for (PlayerObject* p : {pl->m_player1, pl->m_player2}) {
            if (!p) continue;
            for (int b = 1; b <= 3; b++) p->m_holdingButtons[b] = false;
        }
        for (auto& h : heldAt(applied)) {                    // h.second = player2 flag
            PlayerObject* p = h.second ? pl->m_player2 : pl->m_player1;
            if (p) p->m_holdingButtons[h.first] = true;
        }
    }

    std::vector<std::pair<int, bool>> heldAt(size_t applied) { // (button, player2) held after the first `applied` inputs of the recorded macro
        std::vector<std::pair<int, bool>> held;
        for (size_t i = 0; i < applied && i < s.macro.inputs.size(); i++) {
            auto& in = s.macro.inputs[i];
            auto it = std::find_if(held.begin(), held.end(), [&](auto& h) { return h.first == in.button && h.second == in.player2; });
            if (in.down && it == held.end()) held.push_back({in.button, in.player2});
            if (!in.down && it != held.end()) held.erase(it);
        }
        return held;
    }

    // spam: a click may only move strictly between the previous release and its own release
    bool allowed(size_t click, int shift) override {
        size_t ii = s.clickInput[click]; auto& me = s.macro.inputs[ii];
        long lo = -1, hi = 1L << 30;
        for (size_t j = ii; j-- > 0;) { auto& o = s.macro.inputs[j]; if (o.button == me.button && o.player2 == me.player2) { lo = o.frame; break; } }
        for (size_t j = ii + 1; j < s.macro.inputs.size(); j++) { auto& o = s.macro.inputs[j]; if (o.button == me.button && o.player2 == me.player2) { hi = o.frame; break; } }
        long t = (long)me.frame + shift;
        return t > lo && t < hi && t >= 0;
    }

    // ---- cooperative time slicing: the analysis must NEVER block the main thread (that was the "Not responding" freeze).
    // A query that does not finish inside the slice stays alive between frames; analyzeClick is simply run again and
    // answers every finished query from `memo`. While `yielded` is set every answer is a dummy and the result is dropped.
    using Key = std::tuple<int, size_t, long, int>;
    struct QRes { bool ok; double frac, gap; };
    std::map<Key, QRes> memo;
    bool active = false; Key activeKey{}; int qEnd = 0; long qEndHi = 0;
    bool yielded = false;
    std::chrono::steady_clock::time_point deadline{};
    bool timeUp() const { return std::chrono::steady_clock::now() >= deadline; }
    void edge(int shift, const QRes& r) { if (!r.ok && shift != 0) { frac[shift < 0 ? 0 : 1] = r.frac; gap[shift < 0 ? 0 : 1] = r.gap; } }

    const Ckpt* pickCkpt(int startMin) { const Ckpt* ck = nullptr; for (auto& c : ckpts) { if (c.frame <= startMin) ck = &c; else break; } return ck; }

    bool beginSurvive(size_t click, int shift) {
        size_t ii = s.clickInput[click];
        int cf = (int)s.macro.inputs[ii].frame;
        int target = std::max(0, cf + shift);
        const Ckpt* ck = pickCkpt(std::max(0, cf - maxShift - 2));
        if (!ck) return false;                                  // before the first checkpoint: nothing to judge
        s.run = s.macro.inputs;
        s.run[ii].frame = (uint32_t)target;
        std::stable_sort(s.run.begin(), s.run.end(), [](auto& a, auto& b) { return a.frame < b.frame; });
        pl->loadFromCheckpoint(ck->obj);
        syncHeld(ck->next);
        s.next = ck->next;                                      // the moved click is always later than the checkpoint, so the first ck->next inputs are identical
        s.runFix = s.macro.fixes; s.nextFix = ck->nextFix;
        s.simDied = false; s.simDone = false; s.simDeathFrac = 0; s.simGap = 0;
        qEnd = cf + horizon;
        return true;
    }

    bool survives(size_t click, int shift) override {
        if (yielded) return false;
        Key key{0, click, (long)shift, 0};
        if (auto it = memo.find(key); it != memo.end()) { edge(shift, it->second); return it->second.ok; }
        if (!active || activeKey != key) {
            if (!beginSurvive(click, shift)) { memo[key] = {true, 0, 0}; return true; }
            active = true; activeKey = key;
        }
        while (currentFrame(pl) < qEnd && !s.simDied && !s.simDone) {
            if (timeUp()) { yielded = true; return false; }
            if (!stepOne()) { s.simDied = true; s.simDeathFrac = 0; }
        }
        QRes r{!s.simDied, s.simDeathFrac, s.simGap};
        active = false; memo[key] = r; edge(shift, r);
        return r.ok;
    }
    // ---- sub-frame: same checkpoint, but physics at 240*M TPS so the click can sit at 1/M-frame positions
    bool stepHi(int M) {
        StepScope scope(s);
        s.simPrevX = pl->m_player1->getPositionX();
        pl->m_extraDelta = 0;
        pl->update((float)(1.0 / (macroTps() * M)) + 1e-8f);
        s.hiStep++;
        return true;
    }
    bool beginHi(size_t click, long off, int M) {
        size_t ii = s.clickInput[click]; int cf = (int)s.macro.inputs[ii].frame;
        const Ckpt* ck = pickCkpt(std::max(0, cf - 2));
        if (!ck) return false;
        s.run = s.macro.inputs;
        for (auto& r : s.run) r.frame *= M;
        s.run[ii].frame = (uint32_t)std::max<long>(0, (long)cf * M + off);
        std::stable_sort(s.run.begin(), s.run.end(), [](auto& a, auto& b) { return a.frame < b.frame; });
        s.hiMode = true; s.hiMul = M; s.hiStep = (long)ck->frame * M;
        pl->loadFromCheckpoint(ck->obj);
        syncHeld(ck->next);
        s.next = ck->next;
        s.runFix = s.macro.fixes; for (auto& x : s.runFix) x.frame *= (uint32_t)M;
        s.nextFix = ck->nextFix;
        s.simDied = false; s.simDone = false; s.simDeathFrac = 0; s.simGap = 0;
        qEndHi = (long)(cf + std::min(horizon, 16)) * M;
        return true;
    }
    bool hiSurvives(size_t click, long off, int M, double& deathFrac) {
        deathFrac = 0;
        if (yielded) return false;
        Key key{1, click, off, M};
        if (auto it = memo.find(key); it != memo.end()) { deathFrac = it->second.frac; return it->second.ok; }
        if (!active || activeKey != key) {
            if (!beginHi(click, off, M)) { memo[key] = {true, 0, 0}; return true; }
            active = true; activeKey = key;
        }
        while (s.hiStep < qEndHi && !s.simDied && !s.simDone) {
            if (timeUp()) { yielded = true; return false; }
            stepHi(M);
        }
        s.hiMode = false; s.hiMul = 1;
        QRes r{!s.simDied, s.simDeathFrac, 0};
        active = false; memo[key] = r; deathFrac = r.frac;
        return r.ok;
    }
    bool refineSub(size_t click, double& fe, double& fl) override {
        const int M = 16; double d = 0;
        if (!hiSurvives(click, 0, M, d)) return false;               // high-TPS base run must itself survive
        auto side = [&](int dir) -> double {
            if (!allowed(click, dir)) return 0.0;
            if (hiSurvives(click, (long)dir * M, M, d)) return 1.0;  // survives a full extra frame at high TPS
            long lo = 0, hi = M; double last = d;
            while (hi - lo > 1) {
                long mid = (lo + hi) / 2;
                if (hiSurvives(click, (long)dir * mid, M, d)) lo = mid; else { hi = mid; last = d; }
            }
            return (lo + last) / M;                                  // last = survivable part of the final failing 1/M step
        };
        fe = side(-1); fl = side(+1);
        return true;
    }
    double edgeFraction(size_t, int dir) override { return frac[dir < 0 ? 0 : 1]; }
    double edgeGap(size_t, int dir) override { return gap[dir < 0 ? 0 : 1]; }
};

struct Driver : CCNode {
    State& s; PlayLayer* pl; std::unique_ptr<GDBackend> be;
    size_t clickIdx = 0; int maxShift; bool recording = true;
    float settle = 0.f;                       // seconds the level is left alone after a (re)start, so nothing stale can interfere
    int restarts = 0;                         // automatic restarts after a death in the very first frames
    int stage = 0;                            // 0 = first pause, 1 = running
    Ref<CCNode> hidden;                       // object layer hidden during the analysis (the re-simulation is not shown)
    void unhide() { if (hidden) { hidden->setVisible(true); hidden = nullptr; } }
    std::string noclipNote;                   // set when the recorded run touched hazards (noclip macro)

    static Driver* create(PlayLayer* p) { auto r = new Driver(p); r->autorelease(); return r; }
    ~Driver() override {                      // level closed in the middle of an analysis: never leave the game in "simulating" mode
        unhide();
        if (be) { for (auto& c : be->ckpts) c.obj->release(); be->ckpts.clear(); }
        if (s.simulating) { s.simulating = false; s.baseRecording = false; s.hiMode = false; s.hiMul = 1; s.simDied = false; if (s.phase == Phase::Recording || s.phase == Phase::Scanning) s.phase = Phase::Idle; }
    }
    Driver(PlayLayer* p) : s(State::get()), pl(p) { maxShift = (int)optI("max-shift"); }

    void startLater(float) { this->unschedule(schedule_selector(Driver::startLater)); begin(); }
    int tickCount = 0;
    // Watchdog: the analysis can never hang or repeat for ever. A click that does not finish inside kClickBudget seconds is
    // skipped (marked "free", it simply gets no counter); a recording phase whose frame counter does not move for kStall
    // seconds ends with an error instead of looping.
    static constexpr double kClickBudget = 10.0, kStall = 12.0, kTotalBudget = 480.0;   // per click / frozen frame counter / whole phase 2 (8 min)
    std::chrono::steady_clock::time_point phase2Start{}; bool phase2Started = false;
    std::chrono::steady_clock::time_point clickStart = std::chrono::steady_clock::now(), frameMoved = std::chrono::steady_clock::now();
    int lastSeenFrame = -1; size_t lastClickSeen = (size_t)-1;

    void begin() {
        s.starting = false;
        be = std::make_unique<GDBackend>(s, pl, maxShift, (int)optI("horizon"));
        s.clickInput.clear(); s.windows.clear(); s.summary = {};
        for (size_t i = 0; i < s.macro.inputs.size(); i++) if (s.macro.inputs[i].down) s.clickInput.push_back(i);
        s.run = s.macro.inputs; s.next = 0; s.runFix = s.macro.fixes; s.nextFix = 0;
        cfg().refresh();
        s.baseHazards.clear(); s.baseContacts = 0; s.baseFirstFrame = -1; s.baseRecording = cfg().noclip;
        s.simulating = true; s.simDied = false; s.simDone = false; s.simHazard = -1;
        // 1) mute the real game, 2) let any pending respawn / resume of the live run fire and die out, 3) restart cleanly
        restartLevel(pl);
        if (pl->m_objectLayer) { hidden = pl->m_objectLayer; hidden->setVisible(false); }
        settle = 1.2f; restarts = 0; stage = 0;
        s.phase = Phase::Recording; s.status = "Preparing the level...";
        if (s.hud) s.hud->setStatus("XFC: " + s.status, {140, 220, 255});
        this->schedule(schedule_selector(Driver::tick), 0.f);
    }

    void cleanRestart(float wait) {
        restartLevel(pl);
        s.simDied = false; s.simDone = false; s.simDeathFrac = 0; s.simGap = 0; s.simHazard = -1;
        s.next = 0; s.run = s.macro.inputs; s.runFix = s.macro.fixes; s.nextFix = 0;
        s.baseHazards.clear(); s.baseContacts = 0; s.baseFirstFrame = -1;
        for (auto& c : be->ckpts) c.obj->release();
        be->ckpts.clear();
        settle = wait;
    }

    std::string deathText(int f) const {
        std::string where = fmt::format("frame {} (object {}, x {:.0f} y {:.0f})", f, s.simHazard, s.simDieX, s.simDieY);
        if (f <= 3) return "The level would not start cleanly (" + where + ") - close the level, open it again and press the button once more";
        return "The macro dies at " + where + " in XFC's re-simulation - wrong level / different game version / wrong macro TPS (noclip macros: enable 'Noclip macro support' in the settings)";
    }

    void finish(Phase p, const std::string& msg) {
        s.simulating = false; s.baseRecording = false; s.phase = p; s.status = msg;
        for (auto& c : be->ckpts) c.obj->release();
        be->ckpts.clear();
        this->unschedule(schedule_selector(Driver::tick));
        if (p == Phase::Done) { s.summary = summarize(s.windows); s.buildInputClick(); s.resetAnnounced(); s.saveCache(); }
        else { s.windows.clear(); s.clickInput.clear(); s.inputClick.clear(); }
        s.hiMode = false; s.hiMul = 1;
        unhide();
        restartLevel(pl);
        if (s.hud) s.hud->setStatus("XFC: " + msg, p == Phase::Done ? ccColor3B{90, 255, 130} : ccColor3B{255, 90, 100}, p == Phase::Done ? 4.f : 12.f);
        this->removeFromParent();
        if (p == Phase::Done && s.playAfter) { s.playAfter = false; s.startPlayback(); }
        else if (p != Phase::Done && s.playAfter) { s.playAfter = false; s.startPlayback(); }   // analysis failed: still play the macro
    }

    void tick(float dt) {
        if (settle > 0.f) {                                        // waiting: nothing is stepped, the level just sits at its start
            settle -= dt;
            if (settle > 0.f) return;
            if (stage == 0) { stage = 1; cleanRestart(0.25f); return; }   // after the first pause: one clean restart + a short quiet moment
            s.status = "Phase 1/2: recording checkpoints...";
        }
        if (s.hud && (++tickCount % 6) == 0)
            s.hud->setStatus(fmt::format("XFC analysing {:.0f}%  -  {} {}/{}", s.progress * 100.f, recording ? "recording" : "measuring click", (int)clickIdx + 1, (int)s.clickInput.size()), {140, 220, 255});
        auto t0 = std::chrono::steady_clock::now();
        while (std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds(8)) {      // small slice: the game keeps its frame rate while analysing
            if (recording) {
                int f = currentFrame(pl);
                if (f != lastSeenFrame) { lastSeenFrame = f; frameMoved = std::chrono::steady_clock::now(); }
                else if (std::chrono::duration<double>(std::chrono::steady_clock::now() - frameMoved).count() > kStall)
                    return finish(Phase::Failed, fmt::format("The level stopped advancing at frame {} - close the level, open it again and retry", f));
                if (f % 120 == 0 && (be->ckpts.empty() || be->ckpts.back().frame != f)) {
                    auto c = pl->createCheckpoint(); c->retain(); be->ckpts.push_back({f, c, s.next, s.nextFix});
                }
                if (!be->stepOne()) return finish(Phase::Failed, "Step desync - physics must run at 240 TPS; retry");
                if (s.simDied && f <= 3 && restarts < 5) { restarts++; cleanRestart(0.3f); return; }   // died while the level was still starting: try again
                if (s.simDied) return finish(Phase::Failed, deathText(f));
                s.progress = 0.5f * f / std::max<int>(1, s.macro.inputs.back().frame);
                if (s.simDone || f >= (int)s.macro.inputs.back().frame) {
                    recording = false; s.simDone = false; s.baseRecording = false;
                    s.status = "Phase 2/2: measuring click windows...";
                    if (s.baseContacts > 0) {
                        noclipNote = fmt::format("noclip macro: {} hazard touches of the recorded run ignored", (int)s.baseHazards.size());
                        log::info("XFC: {} (first at frame {}, object {}, x {:.0f} y {:.0f})", noclipNote, s.baseFirstFrame, s.simHazard, s.simDieX, s.simDieY);
                        s.status += "  (" + noclipNote + ")";
                    }
                    break;
                }
            } else {
                if (clickIdx >= s.clickInput.size()) return finish(Phase::Done, fmt::format("Done - {} clicks analysed", s.windows.size()) + (noclipNote.empty() ? std::string() : "  [" + noclipNote + "]"));
                be->deadline = t0 + std::chrono::milliseconds(8);
                if (!phase2Started) { phase2Started = true; phase2Start = std::chrono::steady_clock::now(); }
                if (std::chrono::duration<double>(std::chrono::steady_clock::now() - phase2Start).count() > kTotalBudget) {
                    // never run for 20 minutes: the clicks that were not reached get a neutral window and the analysis ends
                    size_t left = s.clickInput.size() - clickIdx;
                    for (size_t k = clickIdx; k < s.clickInput.size(); k++) { Window sk; sk.capped = true; sk.early = sk.late = maxShift; sk.frames = 31.0; sk.tier = tierFor(31.0); s.windows.push_back(sk); }
                    be->active = false; be->yielded = false; be->memo.clear(); s.hiMode = false; s.hiMul = 1;
                    clickIdx = s.clickInput.size();
                    noclipNote = fmt::format("time limit: {} clicks not measured", (int)left);
                    return finish(Phase::Done, fmt::format("Done (partial) - {} clicks analysed, {} skipped: the level is too heavy - turn off Show Hitboxes / Trajectory mods and retry", (int)(s.windows.size() - left), (int)left));
                }
                if (lastClickSeen != clickIdx) { lastClickSeen = clickIdx; clickStart = std::chrono::steady_clock::now(); }
                if (std::chrono::duration<double>(std::chrono::steady_clock::now() - clickStart).count() > kClickBudget) {
                    log::warn("XFC: click {} skipped (took longer than {} s)", (int)clickIdx + 1, (int)kClickBudget);
                    Window skip; skip.capped = true; skip.early = skip.late = maxShift; skip.frames = 31.0; skip.tier = tierFor(31.0);
                    be->active = false; be->yielded = false; be->memo.clear(); s.hiMode = false; s.hiMul = 1;
                    s.windows.push_back(skip); clickIdx++;
                    s.progress = 0.5f + 0.5f * clickIdx / s.clickInput.size();
                    continue;
                }
                auto w = analyzeClick(*be, clickIdx, maxShift);
                if (be->yielded) { be->yielded = false; break; }      // slice over: continue next frame, nothing blocks
                s.windows.push_back(w); be->memo.clear();
                clickIdx++;
                s.progress = 0.5f + 0.5f * clickIdx / s.clickInput.size();
            }
        }
    }
};

} // namespace

void State::startAnalysis() {
    if (!ensureMacro()) { log::warn("XFC analyze rejected: no macro"); return; }
    auto pl = PlayLayer::get();
    if (!pl) {
        if (!enterLevel(1)) playAfter = false;
        return;
    }
    if (phase == Phase::Recording || phase == Phase::Scanning) return;
    { std::string why; if (!levelMatches(why)) { status = why; playAfter = false; return; } }
    stopPlayback();
    auto d = Driver::create(pl); pl->addChild(d);
    phase = Phase::Recording; progress = 0; status = "Starting analysis...";
    if (resumeIfPaused(pl)) {
        // analysis must run on a live level: close the pause menu (resume) first, then start a moment later
        starting = true;
        d->schedule(schedule_selector(Driver::startLater), 0.35f);
    } else d->begin();
}

} // namespace xfc
