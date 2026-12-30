// Frame pacing and frame-time statistics.
//
// The game's frame limiter (0x56BBC0, called once per main loop pass at 0x422B0C; also tail-jumped from 0x57257A) keeps 60 frames a second with
// QueryPerformanceCounter: the frame's scheduled start is [0x735490] (64-bit ticks; only the limiter and its set-up
// 0x56BF1D use it), the frame length [0x735488] (= frequency / 60). Early: it works out the time left in whole
// milliseconds (truncated) and calls Sleep(ms) at 0x56BC75. Late by a frame or more: no wait; after 4 late frames
// in a row it steps game time by the frames missed. Then the schedule moves on by the frames stepped.
//
// The game presents with vsync. Measured 2026-12-19 on the user's PC (Ryzen 5 7520U, Radeon 610M, 60 Hz screen),
// counting refreshes on screen (below), not CPU frame times:
//  * The game's Sleep(ms) wait ends up to a millisecond early or (timer resolution, truncation) late; with vsync
//    the frame then lands a refresh late now and then. Waiting precisely to the schedule instead: a high-resolution
//    waitable timer for all but the last 0.25 ms, then a short spin (precise_wait.h).
//  * Vsync on in every mode, as present interval ONE (display.cpp). Off, the limiter alone paced evenly but a
//    borderless window tore (Windows shows a window covering the screen directly) and the game's own DEFAULT
//    looked torn in exclusive fullscreen (user). With ONE, Present holds the game to 60 fps by itself (tested with
//    no limiter wait: 60.0 fps in borderless and fullscreen).
//  * Result in the menu demo: borderless 0 stutters in 50 s, fullscreen 0-1 per 10 s. Timing the limiter by
//    Present's return (moving the schedule when Present had waited for a refresh) gave nothing more (fullscreen
//    0-2) and was dropped.
//  * Left: hitches of 50-400 ms when the game loads (menus, demo, streams): the game's own work, not the pacing.
//// Statistics every 10 s while the game is active: fps, frame times, frames over 18 / 34 ms, and where the time
// went: the game's own work, Present (GPU and waiting for the refresh), the limiter's wait, Better MTX's own
// per-frame work (by section) and sound calls waiting for the speaker mixer. A frame over 50 ms is logged on its
// own (5 per 10 s at most).
#include "perf.h"

#include <windows.h>
#include <timeapi.h>
#include <dwmapi.h>
#pragma comment(lib, "dwmapi.lib")
#include <intrin.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>

#include "camera.h"
#include "config.h"
#include "discord.h"
#include "lighting.h"
#include "log.h"
#include "net_riders.h"
#include "photo_engine.h"
#include "photo_mode.h"
#include "precise_wait.h"
#include "terrain.h"
#include "test.h"
#include "vignette.h"

namespace {

int64_t g_freq = 1;
bool g_limiterOn = false;
int g_steps = 1;                     // 1/60 s steps the last picture took ([Display] FrameRate; 1 at 60)
bool g_canFollow = false;

std::atomic<DWORD> g_gameThread{0};
// per frame (game thread)
int64_t g_own[kPerfSections] = {}, g_audioFrame = 0, g_limitFrame = 0;
int64_t g_prevBegin = 0, g_prevPresent = 0, g_prevEnd = 0;
int64_t g_refresh = 0;               // one screen refresh in QPC ticks (0: unknown)

// Smoothness as seen on screen: the time between two Presents in whole refreshes. 1 = a new picture every refresh;
// 2-4 = the last picture stayed up for 1-3 extra refreshes (a visible stutter); 0 = two pictures in one refresh
// (one never shown). Longer gaps are hitches (loading), counted apart. With vsync Present returns on a refresh, so
// the rounding is exact; frames over 18 ms of CPU time alone also count jitter that never reaches the screen.
struct Window {
    int frames = 0, over18 = 0, over34 = 0;
    int stutters = 0, extraRefreshes = 0, doubled = 0, hitches = 0;
    int handLate = 0, handEarly = 0;     // hand-overs more than a quarter refresh late / early after the one before
    int64_t pump = 0, call = 0, callMax = 0;
    int64_t start = 0, sum = 0, worst = 0, present = 0, limit = 0, own = 0, audio = 0, ownMax = 0, audioMax = 0;
    int64_t secMax[kPerfSections] = {};
    int64_t lGame = 0, lPresent = 0, lLimit = 0;   // tests: the late frames
    std::vector<float> games;
    int64_t wGame = 0, wPresent = 0, wLimit = 0, wOwn = 0, wAudio = 0;   // the worst frame's parts
    int slowLogged = 0;
} g_w;

double Ms(int64_t t) { return t * 1000.0 / g_freq; }

ULONG TimerResolution100ns() {
    using Q_t = LONG(NTAPI*)(PULONG, PULONG, PULONG);
    static Q_t q = (Q_t)GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtQueryTimerResolution");
    ULONG mn = 0, mx = 0, cur = 0;
    if (q) q(&mn, &mx, &cur);
    return cur;
}

// In a window Present doesn't wait (display.cpp); the limiter's schedule is moved, by up to 0.1 ms a frame, to where the picture is handed
// over a third into a refresh: the furthest from the moment the compositor takes it, so a frame a few ms early or late is still on time.
bool g_follow = false;
int64_t g_vblank = 0;      // a refresh's start (QPC)
double g_phase = 0;        // how far off, smoothed, in refreshes
constexpr double kSlot = 0.69;   // the picture is handed over this far into the frame (of 1/60 s)
int64_t g_handed = 0, g_pump = 0, g_prevHanded = 0;
double g_cardWait = 0;      // ms Present itself took, smoothed over about a second
double g_work = 0;          // ms of the processor's own work, the same way
int g_phaseAge = 1000;
using DwmTiming_t = HRESULT(WINAPI*)(HWND, DWM_TIMING_INFO*);
DwmTiming_t DwmTiming() {
    static DwmTiming_t f = (DwmTiming_t)GetProcAddress(LoadLibraryA("dwmapi.dll"), "DwmGetCompositionTimingInfo");
    return f;
}
// What the player sees in a window is what the compositor draws, and that can miss refreshes of its own when the card is busy (user
// 2026-12-27: "windowed actually ran in 30-ish fps", with 60 pictures a second handed over). Counted by a thread that waits for each.
std::atomic<int> g_drawn{0}, g_missed{0};
DWORD WINAPI WatchCompositor(void*) {
    int64_t was = 0;
    for (;;) {
        if (!g_follow || !*(volatile uint8_t*)0x6D2A92 || FAILED(DwmFlush())) { was = 0; Sleep(100); continue; }
        const int64_t now = PerfNow();
        if (was && g_refresh) {
            const int n = (int)((now - was + g_refresh / 2) / g_refresh);
            ++g_drawn;
            if (n > 1) g_missed += std::min(n - 1, 10);
        }
        was = now;
    }
}
double g_aim = 0.33;
void Sweep() {
    static DWORD at = 0;
    static int step = -1, d0 = 0, m0 = 0;
    static bool settled = false;
    const DWORD t = GetTickCount(), from = g_test.t0 + (g_test.rideAt + 18) * 1000;
    if (t < from) return;
    if (!at) at = from;
    if (!settled && step >= 0 && t - at > 1500) { settled = true; d0 = g_drawn; m0 = g_missed; }
    if (step < 0 || t - at > (DWORD)g_test.sweep * 1000) {
        if (step >= 0) Log("sweep: handed over at %.2f of the refresh: Windows drew %d, missed %d", g_aim, g_drawn - d0, g_missed - m0);
        ++step; at = t; settled = false;
        g_aim = (step % 8) / 8.0;
    }
}
void FollowScreen(int64_t present) {
    if (!(g_follow || (g_canFollow && g_steps > 1)) || !g_refresh) return;
    if (g_test.on && g_test.phase >= 0) g_aim = g_test.phase;
    if (g_test.on && g_test.sweep) Sweep();
    if (++g_phaseAge > 60) {   // once a second: refreshes run on evenly
        g_phaseAge = 0;
        DWM_TIMING_INFO ti{};
        ti.cbSize = sizeof ti;
        if (!DwmTiming() || FAILED(DwmTiming()(nullptr, &ti)) || !ti.qpcRefreshPeriod) { g_vblank = 0; return; }
        g_vblank = (int64_t)ti.qpcVBlank;
        g_refresh = (int64_t)ti.qpcRefreshPeriod;
    }
    if (!g_vblank) return;
    double off = (double)((present - g_vblank) % g_refresh) / g_refresh - g_aim;
    off -= std::floor(off + 0.5);                 // -0.5 .. 0.5
    double d = off - g_phase;
    d -= std::floor(d + 0.5);
    g_phase += d * 0.05;
    g_phase -= std::floor(g_phase + 0.5);
}

volatile int64_t& Scheduled() { return *(volatile int64_t*)0x735490; }
int64_t Period() { return *(volatile int64_t*)0x735488; }

// ---- [Display] FrameRate ----
// User 2026-12-29: "lets also add a frame limiter between 24/30/60 so users can choose betwen making it look cinematic". The game counts time in
// 1/60 s steps and takes several at once when it runs late (its limiter's esi, averaged over four pictures for the step length [0x7353F0]): here it
// takes two each time for 30, and two and three in turns for 24, as films are shown on a 60 Hz screen. Physics goes on in 1/60 s steps of its own.
// Only while riding: menus, the pause menu and Photo Mode are easier to use at 60.
int CapChosen() {
    const int v = g_test.on && g_test.fps ? g_test.fps : g_cfg.frameRate;
    return v < 60 && InLevel() && !EngineGamePaused() && !NetMenuOpen() && !PhotoActive() ? v : 60;
}
int __cdecl CapSteps() {   // how many steps this picture takes, waited for; 0: the game's own limiter
    static bool three = false;
    static int was = 60;
    if (TestOld(kOldBurn)) for (const int64_t t = PerfNow(); PerfNow() - t < g_freq / 500;) {}
    const int cap = g_test.on && g_test.cost ? 60 : CapChosen();
    if (cap != was) { Log("frame rate: %d", cap); was = cap; }
    const int64_t period = Period();
    if (cap >= 60 || period <= 0) { g_steps = 1; return 0; }
    three = cap < 30 && !three;
    int n = three ? 3 : 2;
    const int64_t t0 = PerfNow();
    if (g_vblank) Scheduled() -= (int64_t)(std::clamp(g_phase * 0.4, -0.1, 0.1) * g_freq / 1000.0);
    const int64_t target = Scheduled() + n * period, rem = target - t0;
    if (rem > 4 * period) Scheduled() = t0 - n * period;   // (a schedule far ahead: never)
    else if (rem > 0) PreciseWaitUntil(target);
    else if (const int64_t gone = (t0 - Scheduled()) / period; gone > 8) Scheduled() = t0 - n * period;   // a stall: that time never was, as in the game's own
    else n = std::max(n, (int)gone);
    g_limitFrame += PerfNow() - t0;
    g_steps = n;
    return n;
}
__declspec(naked) void CapEntry() {   // instead of 0x56BBC0: its own beginning, or straight to where it moves on by esi steps
    __asm {
        call CapSteps
        test eax, eax
        jnz capped
        mov eax, 0x56BBC0
        jmp eax
    capped:
        sub esp, 0x10
        push ebx
        push ebp
        push esi
        push edi
        mov esi, eax
        mov ebp, dword ptr ds:[0x73548C]
        mov eax, 0x56BC81
        jmp eax
    }
}

// Replaces call [Sleep] at 0x56BC75; ms = the game's own (truncated) wait.
void __stdcall LimiterWait(DWORD ms) {
    if (g_test.on && (g_test.cost & 4) == 0 && g_test.cost) return;
    const int64_t t0 = PerfNow();
    const double most = g_test.on && g_test.sweep ? 0.6 : 0.1;
    if (g_follow && g_vblank) Scheduled() -= (int64_t)(std::clamp(g_phase * most * 4, -most, most) * g_freq / 1000.0);
    const int64_t period = Period(), target = Scheduled() + period, rem = target - t0;
    if (period <= 0 || rem > 2 * period) {
        Sleep(ms);
    } else if (rem > 0) {
        PreciseWaitUntil(target);
    }
    g_limitFrame += PerfNow() - t0;
}

// test option cpuab: the old way and the new one in turns, within one ride
struct Turn { int n = 0; double work = 0, own = 0, frame = 0, present = 0; std::vector<float> each; };
void OldAndNew(double work, double own, double frame, double present) {
    static Turn t[2];
    static DWORD at = 0, told = 0;
    static int skip = 0;
    if (!PlayerRiding()) return;
    const DWORD now = GetTickCount();
    if (!at) at = told = now;
    static bool old = false;
    if (now - at > (g_test.prof ? 300u : 1500u)) {   // (the card's time: in short turns, or the place decides)
        at = now; old = !old; g_test.old = old ? g_test.cpuAB : 0; if (g_test.offAB) g_test.off = old ? g_test.offAB : 0; skip = 10; }
    if (skip > 0) { --skip; return; }
    Turn& q = t[old ? 0 : 1];
    ++q.n; q.work += work; q.own += own; q.frame += frame; q.present += present; q.each.push_back((float)work);
    if (now - told < 12000 || !t[0].n || !t[1].n) return;
    told = now;
    for (int i = 0; i < 2; ++i) {
        std::vector<float> v = t[i].each;
        std::sort(v.begin(), v.end());
        const double n = t[i].n;
        Log("cpu test %s: %d frames, processor %.2f ms a frame (middle %.2f, a tenth over %.2f), of that Better MTX's passes %.2f, Present %.2f, frame %.2f ms", i ? "new" : "old", t[i].n, t[i].work / n, v[v.size() / 2], v[v.size() * 9 / 10], t[i].own / n, t[i].present / n, t[i].frame / n);
    }
}

void Report(int64_t now) {
    const Window& w = g_w;
    if (w.frames > 0) {
        const double secs = Ms(now - w.start) / 1000.0;
        const double n = w.frames;
        Log("frames (%.0f s): %.1f fps | on screen: %d stutters (%d extra refreshes), %d pictures never shown, %d hitches | "
            "frame time avg %.2f ms, worst %.1f ms, %d over 18 ms, %d over 34 ms | avg: "
            "present %.2f, limiter wait %.2f, Better MTX %.3f (max %.2f: ui %.2f, side fill %.2f, frame end %.2f [watchdog %.2f, F9 %.2f, world %.2f], speed blur %.2f, pad %.2f), "
            "sound lock wait %.3f (max %.2f) | Windows drew %d, missed %d | handed over: %d late, %d early, messages %.2f, Present itself %.2f (max %.1f), graphics card %.1f | worst: game %.1f, present %.1f, wait %.1f, Better MTX %.2f, sound %.2f | "
            "timer %.1f ms",
            secs, n / secs, w.stutters, w.extraRefreshes, w.doubled, w.hitches,
            Ms(w.sum) / n, Ms(w.worst), w.over18, w.over34, Ms(w.present) / n, Ms(w.limit) / n,
            Ms(w.own) / n, Ms(w.ownMax), Ms(w.secMax[kPerfUi]), Ms(w.secMax[kPerfSideFill]), Ms(w.secMax[kPerfFrameEnd]),
            Ms(w.secMax[kPerfWatchdog]), Ms(w.secMax[kPerfF9]), Ms(w.secMax[kPerfWorld]), Ms(w.secMax[kPerfBlur]), Ms(w.secMax[kPerfPad]), Ms(w.audio) / n, Ms(w.audioMax), g_drawn.exchange(0), g_missed.exchange(0), w.handLate, w.handEarly, Ms(w.pump) / n, Ms(w.call) / n, Ms(w.callMax), LightingGpuPeek(), Ms(w.wGame), Ms(w.wPresent), Ms(w.wLimit),
            Ms(w.wOwn), Ms(w.wAudio), TimerResolution100ns() / 10000.0);
    }
    if (g_test.on && g_w.games.size() > 20) {
        std::vector<float>& v = g_w.games;
        std::sort(v.begin(), v.end());
        const double k = std::max(g_w.over18, 1);
        Log("late test: the game's work a frame: middle %.1f ms, a tenth over %.1f, 2 %% over %.1f | the %d late frames on the average: game %.1f, present %.1f, wait %.1f", v[v.size() / 2], v[v.size() * 9 / 10], v[v.size() * 98 / 100], g_w.over18, Ms(g_w.lGame) / k, Ms(g_w.lPresent) / k, Ms(g_w.lLimit) / k);
    }
    if (g_test.on) { static double was = 0; static int64_t at = 0; if (at) Log("clock test: the game went on by %.2f s in %.2f s", CameraGameClock() - was, Ms(now - at) / 1000); was = CameraGameClock(); at = now; }
    g_w = Window{};
    g_w.start = now;
}

void Patch(uintptr_t site, uint8_t op, void* fn, size_t len) {
    uint8_t b[6] = {op, 0, 0, 0, 0, 0x90};
    int32_t rel = (int32_t)((uintptr_t)fn - (site + 5));
    std::memcpy(b + 1, &rel, 4);
    DWORD old;
    VirtualProtect((void*)site, len, PAGE_EXECUTE_READWRITE, &old);
    std::memcpy((void*)site, b, len);
    VirtualProtect((void*)site, len, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (void*)site, len);
}

}  // namespace

// The optional timing ASI may take over only our own limiter or the original game call.
// Keep the riding-only 24/30 choice here, including pause, photo mode and network menus.
extern "C" __declspec(dllexport) uintptr_t BetterMTXLimiter(int (__cdecl** choose)()) {
    *choose = CapChosen;
    return reinterpret_cast<uintptr_t>(&CapEntry);
}

int64_t PerfNow() {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}

// Only the game thread (the one that presents) counts: sound calls also come from the Bink and mixer threads.
void PerfAddOwn(int section, int64_t ticks) {
    if (GetCurrentThreadId() == g_gameThread.load(std::memory_order_relaxed)) g_own[section] += ticks;
}
void PerfAddAudioWait(int64_t ticks) {
    if (GetCurrentThreadId() == g_gameThread.load(std::memory_order_relaxed)) g_audioFrame += ticks;
}

void PerfSetDisplay(bool vsync, unsigned hz, bool exclusive) {
    // The exact refresh from the compositor (a "60 Hz" screen may run at 59.95 or 60.02), else the nominal rate.
    DWM_TIMING_INFO ti{};
    ti.cbSize = sizeof ti;
    if (DwmTiming() && SUCCEEDED(DwmTiming()(nullptr, &ti)) && ti.qpcRefreshPeriod > 0 && ti.qpcRefreshPeriod < (UINT64)g_freq / 20)
        g_refresh = (int64_t)ti.qpcRefreshPeriod;
    else g_refresh = hz ? g_freq / hz : 0;
    g_canFollow = g_limiterOn && hz >= 59 && hz <= 61;
    g_follow = g_canFollow && !vsync && !exclusive;
    g_phaseAge = 1000;
    static HANDLE watch = nullptr;
    if (g_follow && !watch) {
        watch = CreateThread(nullptr, 0, WatchCompositor, nullptr, 0, nullptr);
        if (watch) SetThreadPriority(watch, THREAD_PRIORITY_HIGHEST);
    }
    Log("frame pacing: %s, vsync %s (%s, screen %u Hz, refresh %.3f ms)", g_limiterOn ? "precise 60 fps wait" : "the game's own",
        vsync ? "on" : g_follow ? "by the compositor, in step with the screen" : "off", exclusive ? "exclusive fullscreen" : "window", hz, Ms(g_refresh));
}

void PerfPresent(int64_t begin, int64_t end) {
    g_gameThread.store(GetCurrentThreadId(), std::memory_order_relaxed);
    const bool active = *(volatile uint8_t*)0x6D2A92 != 0;   // the game runs (not paused in the background)
    if (!g_w.start) g_w.start = begin;
    FollowScreen(g_handed ? g_handed : end);
    int64_t own = 0;
    for (int64_t t : g_own) own += t;
    if (g_prevBegin && active) {
        Window& w = g_w;
        const int64_t frame = begin - g_prevBegin;
        const int64_t game = std::max<int64_t>(0, frame - g_prevPresent - g_limitFrame - own - g_audioFrame);
        ++w.frames;
        w.sum += frame;
        w.present += g_prevPresent;
        w.limit += g_limitFrame;
        w.own += own;
        w.audio += g_audioFrame;
        w.ownMax = std::max(w.ownMax, own);
        for (int s = 0; s < kPerfSections; ++s) w.secMax[s] = std::max(w.secMax[s], g_own[s]);
        w.audioMax = std::max(w.audioMax, g_audioFrame);
        const double more = (g_steps - 1) * 1000.0 / 60;   // (FrameRate)
        if (Ms(frame) > 18.0 + more) ++w.over18;
        if (Ms(frame) > 34.0 + more) ++w.over34;
        if (g_test.on && (g_test.cpuAB || g_test.offAB)) OldAndNew(Ms(game + own), Ms(own), Ms(frame), Ms(g_prevPresent));
        if (g_test.on) {
            w.games.push_back((float)Ms(game + own));
            if (Ms(frame) > 18.0) { w.lGame += game + own; w.lPresent += g_prevPresent; w.lLimit += g_limitFrame; }
        }
        if (frame > w.worst) {
            w.worst = frame;
            w.wGame = game; w.wPresent = g_prevPresent; w.wLimit = g_limitFrame; w.wOwn = own; w.wAudio = g_audioFrame;
        }
        w.pump += g_pump;
        g_work += (std::min(Ms(game + own), 50.0) - g_work) / 60;
        if (g_handed) {
            w.call += end - g_handed;
            w.callMax = std::max(w.callMax, end - g_handed);
            g_cardWait += (std::min(Ms(end - g_handed), 50.0) - g_cardWait) / 60;
            if (g_refresh && g_prevHanded) {
                const double d = (double)(g_handed - g_prevHanded) / g_refresh;
                w.handLate += d > g_steps + 0.25; w.handEarly += d < g_steps - 0.25;
            }
        }
        if (g_refresh && g_prevEnd) {
            int64_t r = (end - g_prevEnd + g_refresh / 2) / g_refresh;   // refreshes since the last Present
            if (g_canFollow) r = std::max<int64_t>(r - (g_steps - 1), 0);
            if (r == 0) ++w.doubled;
            else if (r >= 2 && r <= 4) { ++w.stutters; w.extraRefreshes += (int)r - 1; }
            else if (r > 4) ++w.hitches;
        }
        if (Ms(frame) > 50.0 && w.slowLogged < 5) {
            ++w.slowLogged;
            Log("slow frame: %.1f ms (game %.1f, present %.1f, limiter wait %.1f, Better MTX %.2f, sound lock wait %.2f)%s",
                Ms(frame), Ms(game), Ms(g_prevPresent), Ms(g_limitFrame), Ms(own), Ms(g_audioFrame),
                GameMenuOpen() ? " in a menu" : "");
        }
    }
    g_prevBegin = active ? begin : 0;
    g_prevEnd = active ? end : 0;
    g_prevHanded = active ? g_handed : 0;
    g_handed = g_pump = 0;
    g_prevPresent = end - begin;
    std::fill(std::begin(g_own), std::end(g_own), 0);
    g_audioFrame = g_limitFrame = 0;
    if (Ms(end - g_w.start) >= 10000.0) Report(end);
}

// User 2026-12-27: "it doesnt run at 60": 60.0 fps on the average, but 125-170 pictures in 10 s late and as many right after them. The
// pictures went out whenever they were done, on a card the desktop uses too. Now they wait for the same moment in every frame; what
// takes longer goes out at once and has two thirds of a refresh left before it would be seen late.
int64_t PerfHandOver() {
    if (g_test.on && (g_test.noSlot || g_test.cost)) return 0;
    if (g_steps > 1) {   // FrameRate: always as long after the picture's own beginning, or 24 and 30 would not look even; with vsync too
        const int64_t period = Period(), at = Scheduled() + (int64_t)(period * (1 + kSlot)), rem = at - PerfNow();
        return period > 0 && rem > 0 && rem < 2 * period ? at : 0;
    }
    if (!g_follow) return 0;
    const int64_t period = Period(), at = Scheduled() + (int64_t)(period * (g_test.on && g_test.slot > 0 ? g_test.slot : kSlot)), rem = at - PerfNow();
    return period > 0 && rem > 0 && rem < period ? at : 0;
}
// In a window Present waits for nothing but the card (display.cpp: interval IMMEDIATE, spare pictures): when it does wait, the card is behind,
// whatever the timers inside the frame say. They miss what Windows draws itself: on the user's PC 26 to 38 % of the card (a see-through
// terminal, desktop widgets), 2026-12-27: 54 fps in a window with "7 ms a frame" timed.
bool PerfCardFull() { return g_follow && g_cardWait > 3.0 && !PerfGameSlow(); }
// The game's own work alone takes longer than a frame has: eight riders in a race, 17 to 21 ms in the background tests of 2026-12-28, where the
// 60 fps guard took one effect after another away and not one of them made it faster.
bool PerfGameSlow() { return g_work > PerfFrameMs() - 0.17; }
double PerfFrameMs() { return g_steps < 2 ? 1000.0 / 60 : CapChosen() < 30 ? 1000.0 / 24 : 1000.0 / 30; }
void PerfHandedOver(int64_t t, int64_t pump) { g_handed = t; g_pump = pump; }

void InstallFrameLimiter() {
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    g_freq = f.QuadPart > 0 ? f.QuadPart : 1;
    if (!g_cfg.preciseFrameLimiter) { Log("frame limiter: the game's own (Sleep), [Display] PreciseFrameLimiter=0"); return; }
    // 0x56BC74: push eax; call dword ptr [0x6160B4] (Sleep)
    const uint8_t sleepCall[] = {0x50, 0xFF, 0x15, 0xB4, 0x60, 0x61, 0x00};
    if (std::memcmp((void*)0x56BC74, sleepCall, sizeof sleepCall)) {
        Log("frame limiter: unexpected bytes, left as it is");
        return;
    }
    HANDLE probe = CreateWaitableTimerExW(nullptr, nullptr, 0x00000002 /* HIGH_RESOLUTION */, TIMER_ALL_ACCESS);
    if (probe) CloseHandle(probe);
    else timeBeginPeriod(1);   // older Windows: 1 ms Sleep, then the spin
    Patch(0x56BC75, 0xE8, (void*)&LimiterWait, 6);
    g_limiterOn = true;
    const uint8_t limiterCall[] = {0xE8, 0xAF, 0x90, 0x14, 0x00};   // 0x422B0C: call 0x56BBC0
    if (std::memcmp((void*)0x422B0C, limiterCall, sizeof limiterCall)) Log("frame rate: another limiter owns the call, leaving it alone");
    else Patch(0x422B0C, 0xE8, (void*)&CapEntry, 5);
    Log("frame limiter: precise wait (%s)", probe ? "high-resolution timer" : "1 ms Sleep");
}
