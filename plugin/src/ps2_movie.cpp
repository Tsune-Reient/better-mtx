// Plays the PS2 disc's movies in the game, without converting them.
//
// The game's movie player (0x423730) opens Movies\<name>.bik with BinkOpen (flags 0), makes a Width x Height X8R8G8B8
// texture, and then goes round: messages, BinkWait; when that is 0, BinkDoFrame, BinkCopyToBuffer into the locked texture,
// draw, BinkNextFrame. It is over when FrameNum (+0x0C) >= Frames (+0x08) - 1, or when a button is pressed; then BinkClose.
// While the game is not active it calls nothing at all. So if data\bettermtx-psp\movies has <name>.pss, BinkOpen returns
// a stand-in handle here and the other calls work on that: a thread reads and decodes ahead, the sound goes into a
// DirectSound buffer on the game's own device, and the sound's position is the clock for the picture. If the file can't be
// played, the .bik is.
#include "ps2_movie.h"

#include <windows.h>
#include <mmsystem.h>
#include <dsound.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "config.h"
#include "log.h"
#include "mpeg2.h"
#include "precise_wait.h"
#include "pss.h"
#include "yuv_to_rgb.h"

namespace {

IDirectSound* GameSound() { return *(IDirectSound**)0x79CC78; }

double Now() {
    static const double freq = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return (double)f.QuadPart; }();
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart / freq;
}

constexpr size_t kFramesAhead = 8;

struct Movie {
    uint32_t hdr[64] = {};   // what the game sees: +0 Width, +4 Height, +8 Frames, +0x0C FrameNum
    std::string name;

    // the thread's own (and Open's, before the thread starts)
    HANDLE file = INVALID_HANDLE_VALUE;
    PssReader reader;
    std::vector<uint8_t> chunk, es;   // es: video still to be decoded, from esAt on
    size_t esAt = 0;
    std::vector<int16_t> pcm;         // sound not yet in the buffer
    bool eof = false;
    double decodeTime = 0;
    Mpeg2Video video{[this](const Mpeg2Frame& f) {
        std::lock_guard<std::mutex> l(lock);
        frames.push_back(f);
        ++decoded;
    }};

    std::mutex lock;                  // frames, and the sound's position
    std::deque<Mpeg2Frame> frames;
    int decoded = 0;
    std::atomic<bool> done{false}, quit{false}, paused{true};
    std::atomic<DWORD> lastCall{0};
    std::thread worker;

    IDirectSoundBuffer* buf = nullptr;
    DWORD bufBytes = 0, lastPlay = 0;
    uint64_t written = 0, played = 0;   // bytes in total
    int rate = 0;

    // the game's thread
    Mpeg2Frame now;                   // the picture on show
    int next = 0;                     // number of the frame at the front of `frames`
    double clock = 0, clockAt = 0;
    uint64_t playedWas = 0;           // when the sound last moved on; if it stands still (its device is gone) the clock runs without it
    double movedAt = 0;
    bool soundLost = false;
    int shown = 0, dropped = 0, late = 0, uneven = 0;
    double offLow = 1, offHigh = -1, lastShown = 0;   // for the log: sound against clock, and when the last picture came
};

Movie* g_movie = nullptr;   // the game plays one at a time, all from its own thread
Movie* Find(void* h) { return h && h == g_movie ? g_movie : nullptr; }

// ---- reading and decoding ----------------------------------------------------------------------------------------------
void Read(Movie* m) {
    DWORD got = 0;
    if (!ReadFile(m->file, m->chunk.data(), (DWORD)m->chunk.size(), &got, nullptr) || !got) { m->eof = true; return; }
    m->reader.Push(m->chunk.data(), got,
                   [&](const uint8_t* p, size_t n) { m->es.insert(m->es.end(), p, p + n); return true; },
                   [&](const int16_t* s, size_t n) { m->pcm.insert(m->pcm.end(), s, s + n * 2); });
}

// One step of the work; false when there is nothing to do right now.
bool Step(Movie* m) {
    const bool wantSound = m->reader.soundOk && m->pcm.size() < (size_t)m->reader.rate * 2 && m->es.size() - m->esAt < 8 * 1024 * 1024;   // a second ahead (not the whole file, should its sound end early)
    if (!m->eof && (wantSound || m->esAt == m->es.size())) { Read(m); return true; }
    if (m->done) return false;
    {
        std::lock_guard<std::mutex> l(m->lock);
        if (m->frames.size() >= kFramesAhead) return false;
    }
    const double t0 = Now();
    const size_t n = std::min<size_t>(m->es.size() - m->esAt, 16 * 1024);
    bool ok = true;
    if (n) {
        ok = m->video.Push(m->es.data() + m->esAt, n);
        m->esAt += n;
        if (m->esAt > 1024 * 1024) { m->es.erase(m->es.begin(), m->es.begin() + m->esAt); m->esAt = 0; }
    } else {
        ok = m->video.Finish();
        m->done = true;
    }
    m->decodeTime += Now() - t0;
    if (!ok) {
        Log("ps2 movie: %s stops after %d frames: %s", m->name.c_str(), m->decoded, m->video.Error().c_str());
        m->done = true;
    }
    return true;
}

// Moves the played position on; with m->lock held.
void Position(Movie* m) {
    DWORD play = 0, wr = 0;
    if (FAILED(m->buf->GetCurrentPosition(&play, &wr))) return;
    m->played += (play + m->bufBytes - m->lastPlay) % m->bufBytes;
    m->lastPlay = play;
}

void FillSound(Movie* m) {
    if (!m->buf) return;
    std::lock_guard<std::mutex> l(m->lock);
    Position(m);
    if (m->played > m->written) m->written = (m->played + 3) / 4 * 4;   // ran dry: catch up
    const uint64_t ahead = m->written - m->played;
    const DWORD room = ahead + 4 < m->bufBytes ? (DWORD)(m->bufBytes - ahead - 4) & ~3u : 0;
    if (room < m->bufBytes / 50) return;
    void *p1, *p2;
    DWORD n1, n2;
    if (FAILED(m->buf->Lock((DWORD)(m->written % m->bufBytes), room, &p1, &n1, &p2, &n2, 0))) return;
    size_t used = 0;
    auto fill = [&](void* p, DWORD n) {
        const size_t take = std::min<size_t>(n / 2, m->pcm.size() - used);
        std::memcpy(p, m->pcm.data() + used, take * 2);
        std::memset((uint8_t*)p + take * 2, 0, n - take * 2);
        used += take;
    };
    fill(p1, n1);
    if (p2) fill(p2, n2);
    m->buf->Unlock(p1, n1, p2, n2);
    m->pcm.erase(m->pcm.begin(), m->pcm.begin() + used);
    m->written += room;
}

void Work(Movie* m) {
    while (!m->quit) {
        const bool busy = Step(m);
        FillSound(m);
        // the game has stopped asking (it is in the background): hold the sound, and with it the clock
        if (!m->paused) {
            std::lock_guard<std::mutex> l(m->lock);
            if ((int)(GetTickCount() - m->lastCall.load()) > 400) {
                m->paused = true;
                if (m->buf) m->buf->Stop();
            }
        }
        if (!busy) Sleep(4);
    }
}

// ---- opening and closing -----------------------------------------------------------------------------------------------
void Close(Movie* m) {
    m->quit = true;
    if (m->worker.joinable()) m->worker.join();
    if (m->buf) { m->buf->Stop(); m->buf->Release(); }
    if (m->file != INVALID_HANDLE_VALUE) CloseHandle(m->file);
    delete m;
}

Movie* OpenMovie(const std::string& path, const std::string& name) {
    auto* m = new Movie;
    m->name = name;
    m->file = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (m->file == INVALID_HANDLE_VALUE) { Close(m); return nullptr; }
    m->chunk.resize(128 * 1024);
    // the first pictures and a second of sound, here: this also tells whether the file can be played at all
    while (Step(m)) {}
    if (m->frames.empty()) {
        Log("ps2 movie: can't play %s: %s", name.c_str(), m->video.Error().empty() ? "no video in it" : m->video.Error().c_str());
        Close(m);
        return nullptr;
    }
    IDirectSound* ds = GameSound();
    if (m->reader.soundOk && ds) {
        m->rate = m->reader.rate;
        WAVEFORMATEX wf{};
        wf.wFormatTag = WAVE_FORMAT_PCM;
        wf.nChannels = 2;
        wf.nSamplesPerSec = (DWORD)m->rate;
        wf.wBitsPerSample = 16;
        wf.nBlockAlign = 4;
        wf.nAvgBytesPerSec = wf.nSamplesPerSec * 4;
        DSBUFFERDESC d{sizeof d};
        d.dwFlags = DSBCAPS_CTRLVOLUME | DSBCAPS_GETCURRENTPOSITION2 | DSBCAPS_GLOBALFOCUS;
        d.dwBufferBytes = m->bufBytes = wf.nAvgBytesPerSec;   // 1 s
        d.lpwfxFormat = &wf;
        const HRESULT hr = ds->CreateSoundBuffer(&d, &m->buf, nullptr);
        if (FAILED(hr)) { m->buf = nullptr; Log("ps2 movie: no sound buffer (%08lX), silent", (unsigned long)hr); }
    }
    FillSound(m);
    m->now = m->frames.front();
    m->hdr[0] = (uint32_t)m->video.Width();
    m->hdr[1] = (uint32_t)m->video.Height();
    m->hdr[2] = 0x7FFFFFFF;   // the length isn't known: NextFrame says when it is over
    m->hdr[3] = 1;
    m->lastCall = GetTickCount();
    m->worker = std::thread(Work, m);
    Log("ps2 movie: playing %s, %dx%d, %.2f fps, sound %d Hz", name.c_str(), m->video.Width(), m->video.Height(), m->video.Fps(), m->rate);
    return m;
}

// Seconds into the movie: real time, drawn to the sound's position only slowly. That one moves in steps, and pictures
// timed by it directly come unevenly.
double Clock(Movie* m) {
    const double t = Now();
    {
        std::lock_guard<std::mutex> l(m->lock);   // (or the thread, just then pausing, stops the sound after it was started again)
        m->lastCall = GetTickCount();
        if (m->paused) {
            if (m->buf) m->buf->Play(0, 0, DSBPLAY_LOOPING);
            m->paused = false;
            m->clockAt = m->movedAt = t;
        }
    }
    const double dt = t - m->clockAt;
    m->clock += dt;
    m->clockAt = t;
    if (m->buf && !m->soundLost) {
        double sound;
        {
            std::lock_guard<std::mutex> l(m->lock);
            Position(m);
            sound = (double)m->played / (m->rate * 4.0);
            if (m->played != m->playedWas) { m->playedWas = m->played; m->movedAt = t; }
        }
        if (t - m->movedAt > 0.5) {
            m->soundLost = true;
            Log("ps2 movie: the sound of %s stands still at %.1f s, on without it", m->name.c_str(), sound);
            return m->clock;
        }
        const double off = sound - m->clock;
        m->offLow = std::min(m->offLow, off);
        m->offHigh = std::max(m->offHigh, off);
        m->clock += std::fabs(off) > 0.15 ? off : off * std::min(dt * 0.5, 0.1);
    }
    return m->clock;
}

// ---- Bink hooks (the exe's import slots) -------------------------------------------------------------------------------
using Open_t = void*(__stdcall*)(const char*, DWORD);
using H_t = int(__stdcall*)(void*);
using HI_t = int(__stdcall*)(void*, int);
using HII_t = void(__stdcall*)(void*, int, int);
using Copy_t = int(__stdcall*)(void*, void*, int, DWORD, DWORD, DWORD, DWORD);
Open_t o_Open;
H_t o_Wait, o_DoFrame, o_NextFrame, o_Close;
HI_t o_Pause, o_VideoOnOff, o_SoundOnOff;
HII_t o_Volume, o_Pan;
Copy_t o_Copy;
std::string g_dir;

void* __stdcall H_Open(const char* name, DWORD flags) {
    const size_t n = name ? std::strlen(name) : 0;
    if (!flags && !g_movie && n > 4 && !_stricmp(name + n - 4, ".bik")) {
        const char* slash = std::max(std::strrchr(name, '\\'), std::strrchr(name, '/'));
        std::string base(slash ? slash + 1 : name);
        base.resize(base.size() - 4);
        const std::string path = g_dir + base + ".pss";
        if (GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES)
            if ((g_movie = OpenMovie(path, base)) != nullptr) return g_movie;
    }
    return o_Open(name, flags);
}
int __stdcall H_Wait(void* h) {   // 0: a frame is due
    Movie* m = Find(h);
    if (!m) return o_Wait(h);
    const double t = Clock(m);
    bool empty;
    {
        std::lock_guard<std::mutex> l(m->lock);
        empty = m->frames.empty();
    }
    if (empty ? m->done.load() : t * m->video.Fps() >= m->next) return 0;
    // Up to the frame's time, but back to the game for its messages and buttons every few ms. Not Sleep(1): Windows makes
    // that 15 ms while the window can't be seen.
    const double left = empty ? 0.001 : std::clamp(m->next / m->video.Fps() - t, 0.0, 0.004);
    LARGE_INTEGER now, freq;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    PreciseWaitUntil(now.QuadPart + (int64_t)(left * (double)freq.QuadPart));
    return 1;
}
int __stdcall H_DoFrame(void* h) {
    Movie* m = Find(h);
    if (!m) return o_DoFrame(h);
    const double due = m->clock * m->video.Fps();
    std::lock_guard<std::mutex> l(m->lock);
    if (m->frames.empty()) return 0;
    while (m->frames.size() > 1 && due >= m->next + 1) { m->frames.pop_front(); ++m->next; ++m->dropped; }
    if (due > m->next + 1) ++m->late;
    if (m->shown && std::fabs(m->clockAt - m->lastShown - 1 / m->video.Fps()) > 0.008) ++m->uneven;
    m->lastShown = m->clockAt;
    m->now = std::move(m->frames.front());
    m->frames.pop_front();
    ++m->next;
    ++m->shown;
    return 0;
}
int __stdcall H_Copy(void* h, void* dst, int pitch, DWORD height, DWORD x, DWORD y, DWORD flags) {
    Movie* m = Find(h);
    if (!m) return o_Copy(h, dst, pitch, height, x, y, flags);
    YuvToBgrx(m->now.y.data(), m->now.u.data(), m->now.v.data(), (int)m->hdr[0], (int)std::min<DWORD>(m->hdr[1], height), (uint8_t*)dst, pitch);
    return 0;
}
int __stdcall H_NextFrame(void* h) {
    Movie* m = Find(h);
    if (!m) return o_NextFrame(h);
    ++m->hdr[3];
    std::lock_guard<std::mutex> l(m->lock);
    if (m->done && m->frames.empty()) m->hdr[3] = m->hdr[2];
    return 0;
}
int __stdcall H_Pause(void* h, int on) { return Find(h) ? on : o_Pause(h, on); }   // the game never pauses a movie
int __stdcall H_VideoOnOff(void* h, int on) { return Find(h) ? on : o_VideoOnOff(h, on); }
int __stdcall H_SoundOnOff(void* h, int on) { return Find(h) ? on : o_SoundOnOff(h, on); }
void __stdcall H_Volume(void* h, int track, int vol) {   // Bink: 0..32768 (full), up to 65536
    Movie* m = Find(h);
    if (!m) return o_Volume(h, track, vol);
    const LONG db = vol <= 0 ? DSBVOLUME_MIN : (LONG)std::lround(2000.0 * std::log10(std::min(vol, 32768) / 32768.0));
    if (m->buf) m->buf->SetVolume(std::max<LONG>(db, DSBVOLUME_MIN));
}
void __stdcall H_Pan(void* h, int track, int pan) { if (!Find(h)) o_Pan(h, track, pan); }
int __stdcall H_Close(void* h) {
    Movie* m = Find(h);
    if (!m) return o_Close(h);
    Log("ps2 movie: %s closed at %.1f s: %d frames shown, %d left out, %d late, %d uneven, sound %+.0f to %+.0f ms off, %.2f ms to decode one, %d damaged strips", m->name.c_str(), m->clock,
        m->shown, m->dropped, m->late, m->uneven, m->offLow * 1000, m->offHigh * 1000, m->decoded ? m->decodeTime * 1000 / m->decoded : 0.0, m->video.Damaged());
    g_movie = nullptr;
    Close(m);
    return 0;
}

template <class T> void Slot(uintptr_t slot, T hook, T& orig) {
    DWORD old;
    VirtualProtect((void*)slot, 4, PAGE_READWRITE, &old);
    orig = *(T*)slot;
    *(T*)slot = hook;
    VirtualProtect((void*)slot, 4, old, &old);
}

}  // namespace

void InstallPs2Movies() {
    g_dir = g_cfg.installDir + "\\data\\bettermtx-psp\\movies\\";
    WIN32_FIND_DATAA fd;
    HANDLE f = FindFirstFileA((g_dir + "*.pss").c_str(), &fd);
    if (f == INVALID_HANDLE_VALUE) return;
    int count = 0;
    do ++count; while (FindNextFileA(f, &fd));
    FindClose(f);
    // Checked on a slot the console music leaves alone, as its hooks may already be on the others.
    HMODULE bink = GetModuleHandleA("binkw32.dll");
    if (!bink || *(void**)0x616280 != (void*)GetProcAddress(bink, "_BinkCopyToBuffer@28")) {
        Log("ps2 movie: unexpected exe (Bink imports not where expected), %d movies not used", count);
        return;
    }
    Slot(0x616290, &H_Open, o_Open);
    Slot(0x61629C, &H_Wait, o_Wait);
    Slot(0x616270, &H_DoFrame, o_DoFrame);
    Slot(0x616280, &H_Copy, o_Copy);
    Slot(0x6162A4, &H_NextFrame, o_NextFrame);
    Slot(0x61627C, &H_Pause, o_Pause);
    Slot(0x616284, &H_VideoOnOff, o_VideoOnOff);
    Slot(0x616294, &H_SoundOnOff, o_SoundOnOff);
    Slot(0x616298, &H_Volume, o_Volume);
    Slot(0x616278, &H_Pan, o_Pan);
    Slot(0x6162A0, &H_Close, o_Close);
    Log("ps2 movie: %d movies from the PS2 disc", count);
}
