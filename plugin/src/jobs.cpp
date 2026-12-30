// Helper threads (see jobs.h). They sleep between pictures; a piece is taken under a lock, which costs nothing beside the 20-60 microseconds of its work.
#include "jobs.h"

#include <windows.h>

#include <algorithm>
#include <atomic>

#include "log.h"
#include "test.h"

namespace {
SRWLOCK g_lock = SRWLOCK_INIT;
CONDITION_VARIABLE g_finished = CONDITION_VARIABLE_INIT;
HANDLE g_wake = nullptr;
int g_helpers = -1;
unsigned short g_x87 = 0;   // how the game's thread rounds (Direct3D sets it to single precision): the helpers do the same, or their results differ in the last digits
unsigned g_sse = 0;
// the work at hand
JobWork g_work = nullptr;
void* g_with = nullptr;
int g_n = 0, g_next = 0;
std::atomic<int> g_left{0};

bool Piece(int w) {
    AcquireSRWLockExclusive(&g_lock);
    const bool any = g_next < g_n;
    const int i = any ? g_next++ : 0;
    const JobWork work = g_work;
    void* const with = g_with;
    ReleaseSRWLockExclusive(&g_lock);
    if (!any) return false;   // (woken late: the others have done it)
    work(i, w, with);
    if (--g_left == 0 && w) {
        AcquireSRWLockExclusive(&g_lock);   // not between the game's look at g_left and its sleep
        ReleaseSRWLockExclusive(&g_lock);
        WakeConditionVariable(&g_finished);
    }
    return true;
}
DWORD WINAPI Helper(LPVOID w) {
    for (;;) {
        WaitForSingleObject(g_wake, INFINITE);
        if (!g_test.on || !g_test.jobsRound) {   // every time: the game's thread may have changed its own since
            const unsigned short x87 = g_x87;
            const unsigned sse = g_sse;
            __asm fldcw x87
            __asm ldmxcsr sse
        }
        while (Piece((int)(INT_PTR)w)) {}
    }
}
void Start() {
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    const int want = std::clamp((int)si.dwNumberOfProcessors / 2 - 1, 0, kJobThreads - 1);   // the game and the graphics driver keep theirs
    g_helpers = 0;
    g_wake = want ? CreateSemaphoreA(nullptr, 0, 1000, nullptr) : nullptr;
    if (g_wake) for (int i = 0; i < want; ++i) if (HANDLE t = CreateThread(nullptr, 256 * 1024, Helper, (LPVOID)(INT_PTR)(g_helpers + 1), 0, nullptr)) { CloseHandle(t); ++g_helpers; }
    Log("helpers: %d threads beside the game's, %u processors", g_helpers, si.dwNumberOfProcessors);
}
}  // namespace

void JobsRun(int n, JobWork work, void* with) {
    if (n <= 0) return;
    if (g_helpers < 0) Start();
    if (n == 1 || !g_helpers) { for (int i = 0; i < n; ++i) work(i, 0, with); return; }
    unsigned short x87 = 0;
    unsigned sse = 0;
    __asm fnstcw x87
    __asm stmxcsr sse
    if (g_test.on) if (static unsigned was = 0; was != ((unsigned)x87 << 16 | (sse & 0xFFC0))) { was = (unsigned)x87 << 16 | (sse & 0xFFC0); Log("helpers: the game's thread rounds %04X %04X", x87, sse & 0xFFC0); }
    AcquireSRWLockExclusive(&g_lock);
    g_x87 = x87; g_sse = sse & ~0x3Fu;   // (no old flags)
    g_work = work; g_with = with; g_n = n; g_next = 0; g_left = n;
    ReleaseSRWLockExclusive(&g_lock);
    ReleaseSemaphore(g_wake, std::min(g_helpers, n - 1), nullptr);
    while (Piece(0)) {}
    // the helpers' last pieces: seldom long
    for (int k = 0; k < 2000 && g_left; ++k) YieldProcessor();
    if (!g_left) return;
    AcquireSRWLockExclusive(&g_lock);
    while (g_left) SleepConditionVariableSRW(&g_finished, &g_lock, 5, 0);
    ReleaseSRWLockExclusive(&g_lock);
}
