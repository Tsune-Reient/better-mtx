// The maps' file (see map_cache.h): records one after the other, each a texture's key, its map's numbers and all its levels, packed.
//  * Added to at the end only. A record cut short (the PC went off) or damaged ends the file there; it goes on from the last good one.
//  * Packed with Windows' own compression (cabinet.dll, Windows 8 and later; without it, no file). Each channel by itself and as the difference to
//    the pixel before, which packs better.
//  * At kMost bytes nothing more is added, and the next start begins a new file.
#include "map_cache.h"

#include <windows.h>

#include <cstring>
#include <unordered_map>
#include <vector>

#include "log.h"
#include "names.h"
#include "surface_maps.h"

namespace {

constexpr uint32_t kMagic = 0x504D4D42, kVersion = 1;   // "BMMP"; the version goes up whenever surface_maps.h makes other maps
constexpr uint64_t kMost = 600ull << 20;
struct Head { uint32_t magic, version; uint32_t stats, spare; };
struct Record { uint32_t magic; uint32_t packed; uint64_t key; uint32_t check; uint16_t w, h; uint32_t cut; SurfaceStats stats; };
struct Where { uint64_t at; Record r; };

std::string g_file;
HANDLE g_h = INVALID_HANDLE_VALUE;
bool g_tried = false;
uint64_t g_end = 0;
std::unordered_map<uint64_t, Where> g_known;
volatile long g_found = 0, g_made = 0;

// cabinet.dll's compression
using Create_t = BOOL(WINAPI*)(DWORD, void*, HANDLE*);
using Pack_t = BOOL(WINAPI*)(HANDLE, const void*, SIZE_T, void*, SIZE_T, SIZE_T*);
HANDLE g_pack = nullptr, g_unpack = nullptr;
Pack_t g_compress = nullptr, g_decompress = nullptr;
bool Packer() {
    HMODULE m = LoadLibraryExA("cabinet.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!m) return false;
    const auto cc = (Create_t)GetProcAddress(m, "CreateCompressor"), cd = (Create_t)GetProcAddress(m, "CreateDecompressor");
    g_compress = (Pack_t)GetProcAddress(m, "Compress");
    g_decompress = (Pack_t)GetProcAddress(m, "Decompress");
    constexpr DWORD kXpressHuff = 4;
    return cc && cd && g_compress && g_decompress && cc(kXpressHuff, nullptr, &g_pack) && cd(kXpressHuff, nullptr, &g_unpack);
}
bool ReadAt(uint64_t at, void* to, uint32_t n) {
    LARGE_INTEGER p;
    p.QuadPart = (LONGLONG)at;
    DWORD got = 0;
    return SetFilePointerEx(g_h, p, nullptr, FILE_BEGIN) && ReadFile(g_h, to, n, &got, nullptr) && got == n;
}
bool WriteAt(uint64_t at, const void* from, uint32_t n) {
    LARGE_INTEGER p;
    p.QuadPart = (LONGLONG)at;
    DWORD put = 0;
    return SetFilePointerEx(g_h, p, nullptr, FILE_BEGIN) && WriteFile(g_h, from, n, &put, nullptr) && put == n;
}
uint64_t Hash(const uint8_t* p, size_t n, uint64_t h) {
    for (; n >= 8; p += 8, n -= 8) { uint64_t v; std::memcpy(&v, p, 8); h = (h ^ v) * 0x9E3779B97F4A7C15ull; h ^= h >> 32; }
    for (; n; ++p, --n) h = (h ^ *p) * 0x100000001B3ull;
    return h ^ (h >> 29);
}
size_t Pixels(int w, int h) {
    size_t n = 0;
    for (;; w = std::max(w / 2, 1), h = std::max(h / 2, 1)) { n += (size_t)w * h; if (w == 1 && h == 1) return n; }
}
bool Open() {
    if (g_tried) return g_h != INVALID_HANDLE_VALUE;
    g_tried = true;
    if (g_file.empty() || !Packer()) { Log("surface detail: the maps aren't kept on the disk (needs Windows 8 or later)"); return false; }
    g_h = CreateFileA(g_file.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (g_h == INVALID_HANDLE_VALUE) { Log("surface detail: %s can't be opened (error %lu), maps are made anew", g_file.c_str(), GetLastError()); return false; }
    LARGE_INTEGER size{};
    GetFileSizeEx(g_h, &size);
    Head h{};
    const Head want{kMagic, kVersion, (uint32_t)sizeof(Record), 0};
    if ((uint64_t)size.QuadPart < sizeof h || (uint64_t)size.QuadPart > kMost || !ReadAt(0, &h, sizeof h) || std::memcmp(&h, &want, sizeof h)) {   // new, another version's, or full
        SetFilePointer(g_h, 0, nullptr, FILE_BEGIN);
        SetEndOfFile(g_h);
        g_end = sizeof want;
        if (!WriteAt(0, &want, sizeof want)) { CloseHandle(g_h); g_h = INVALID_HANDLE_VALUE; return false; }
        return true;
    }
    uint64_t at = sizeof h;
    Record r;
    while (at + sizeof r <= (uint64_t)size.QuadPart && ReadAt(at, &r, sizeof r)) {
        if (r.magic != kMagic || !r.w || !r.h || r.w > 2048 || r.h > 2048 || r.packed > (64u << 20) || at + sizeof r + r.packed > (uint64_t)size.QuadPart) break;
        g_known[r.key] = {at + sizeof r, r};
        at += sizeof r + r.packed;
    }
    g_end = at;
    Log("surface detail: %d maps on the disk, %.0f MB", (int)g_known.size(), at / 1048576.0);
    return true;
}

}  // namespace

void MapCacheFolder(const std::string& folder) { g_file = folder + "\\" BMTX_FILE "-maps.cache"; }

uint64_t MapCacheKey(const void* raw, size_t bytes, int w, int h, int format) {
    const int what[4] = {w, h, format, (int)bytes};
    return Hash((const uint8_t*)raw, bytes, Hash((const uint8_t*)what, sizeof what, 0xCBF29CE484222325ull));
}

bool MapCacheGet(uint64_t key, SurfaceMap& out) {
    if (!Open()) return false;
    const auto it = g_known.find(key);
    if (it == g_known.end()) return false;
    const Record& r = it->second.r;
    std::vector<uint8_t> in(r.packed);
    const size_t n = Pixels(r.w, r.h);
    std::vector<uint8_t> flat(n * 4);
    SIZE_T got = 0;
    if (!ReadAt(it->second.at, in.data(), r.packed) || (uint32_t)Hash(in.data(), in.size(), key) != r.check ||
        !g_decompress(g_unpack, in.data(), in.size(), flat.data(), flat.size(), &got) || got != flat.size()) {
        static bool told = false;
        if (!told) Log("surface detail: a damaged map on the disk, made anew");
        told = true;
        g_known.erase(it);
        return false;
    }
    std::vector<uint32_t> px(n, 0);
    for (int c = 0; c < 4; ++c) {
        uint8_t v = 0;
        const uint8_t* p = &flat[n * c];
        for (size_t i = 0; i < n; ++i) { v = (uint8_t)(v + p[i]); px[i] |= (uint32_t)v << (c * 8); }
    }
    out = {};
    out.w = r.w; out.h = r.h; out.cut = r.cut != 0; out.stats = r.stats;
    int w = r.w, h = r.h;
    for (const uint32_t* p = px.data();; w = std::max(w / 2, 1), h = std::max(h / 2, 1)) {
        out.levels.emplace_back(p, p + (size_t)w * h);
        p += (size_t)w * h;
        if (w == 1 && h == 1) break;
    }
    InterlockedIncrement(&g_found);
    return true;
}

void MapCachePut(uint64_t key, const SurfaceMap& m) {
    InterlockedIncrement(&g_made);
    if (m.levels.empty() || !Open() || g_end > kMost) return;
    const size_t n = Pixels(m.w, m.h);
    std::vector<uint8_t> flat(n * 4), packed(n * 4 + 4096);
    for (int c = 0; c < 4; ++c) {
        uint8_t was = 0;
        size_t i = n * c;
        for (const auto& l : m.levels) for (uint32_t p : l) { if (i >= n * (c + 1)) return; const uint8_t v = (uint8_t)(p >> (c * 8)); flat[i++] = (uint8_t)(v - was); was = v; }
        if (i != n * (c + 1)) return;
    }
    SIZE_T size = 0;
    if (!g_compress(g_pack, flat.data(), flat.size(), packed.data(), packed.size(), &size)) return;
    Record r{};
    r.magic = kMagic; r.packed = (uint32_t)size; r.key = key; r.check = (uint32_t)Hash(packed.data(), size, key);
    r.w = (uint16_t)m.w; r.h = (uint16_t)m.h; r.cut = m.cut; r.stats = m.stats;
    // the map first, then its record: a file that ends in between has no record for it
    if (!WriteAt(g_end + sizeof r, packed.data(), (uint32_t)size) || !WriteAt(g_end, &r, sizeof r)) return;
    g_known[key] = {g_end + sizeof r, r};
    g_end += sizeof r + size;
}

void MapCacheCounts(int& found, int& made, double& mb) { found = g_found; made = g_made; mb = g_end / 1048576.0; }
