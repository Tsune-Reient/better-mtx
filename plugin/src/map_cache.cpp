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
#include "upscale.h"

namespace {

constexpr uint32_t kMagic = 0x504D4D42, kVersion = 2, kBigVersion = 1;   // "BMMP"; the version goes up whenever surface_maps.h makes other maps
constexpr uint64_t kMost = 600ull << 20;
struct Head { uint32_t magic, version; uint32_t stats, spare; };
struct Record { uint32_t magic; uint32_t packed; uint64_t key; uint32_t check; uint16_t w, h; uint32_t cut; SurfaceStats stats; };
struct Where { uint64_t at; Record r; };

struct Store {
    const char* what; uint32_t version;
    std::string file;
    HANDLE h = INVALID_HANDLE_VALUE;
    bool tried = false;
    uint64_t end = 0;
    std::unordered_map<uint64_t, Where> known;
    volatile long found = 0, made = 0;
};
Store g_maps{"maps", kVersion}, g_bigs{"sharper textures", kBigVersion};

// cabinet.dll's compression
using Create_t = BOOL(WINAPI*)(DWORD, void*, HANDLE*);
using Pack_t = BOOL(WINAPI*)(HANDLE, const void*, SIZE_T, void*, SIZE_T, SIZE_T*);
HANDLE g_pack = nullptr, g_unpack = nullptr;
Pack_t g_compress = nullptr, g_decompress = nullptr;
bool Packer() {
    if (g_pack && g_unpack) return true;
    HMODULE m = LoadLibraryExA("cabinet.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!m) return false;
    const auto cc = (Create_t)GetProcAddress(m, "CreateCompressor"), cd = (Create_t)GetProcAddress(m, "CreateDecompressor");
    g_compress = (Pack_t)GetProcAddress(m, "Compress");
    g_decompress = (Pack_t)GetProcAddress(m, "Decompress");
    constexpr DWORD kXpressHuff = 4;
    return cc && cd && g_compress && g_decompress && cc(kXpressHuff, nullptr, &g_pack) && cd(kXpressHuff, nullptr, &g_unpack);
}
bool ReadAt(HANDLE g_h, uint64_t at, void* to, uint32_t n) {
    LARGE_INTEGER p;
    p.QuadPart = (LONGLONG)at;
    DWORD got = 0;
    return SetFilePointerEx(g_h, p, nullptr, FILE_BEGIN) && ReadFile(g_h, to, n, &got, nullptr) && got == n;
}
bool WriteAt(HANDLE g_h, uint64_t at, const void* from, uint32_t n) {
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
bool Open(Store& s) {
    HANDLE& g_h = s.h;
    if (s.tried) return g_h != INVALID_HANDLE_VALUE;
    s.tried = true;
    const std::string& g_file = s.file;
    if (g_file.empty() || !Packer()) { Log("surface detail: the %s aren't kept on the disk (needs Windows 8 or later)", s.what); return false; }
    g_h = CreateFileA(g_file.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (g_h == INVALID_HANDLE_VALUE) { Log("surface detail: %s can't be opened (error %lu), made anew each time", g_file.c_str(), GetLastError()); return false; }
    LARGE_INTEGER size{};
    GetFileSizeEx(g_h, &size);
    Head h{};
    const Head want{kMagic, s.version, (uint32_t)sizeof(Record), 0};
    if ((uint64_t)size.QuadPart < sizeof h || (uint64_t)size.QuadPart > kMost || !ReadAt(g_h, 0, &h, sizeof h) || std::memcmp(&h, &want, sizeof h)) {   // new, another version's, or full
        SetFilePointer(g_h, 0, nullptr, FILE_BEGIN);
        SetEndOfFile(g_h);
        s.end = sizeof want;
        if (!WriteAt(g_h, 0, &want, sizeof want)) { CloseHandle(g_h); g_h = INVALID_HANDLE_VALUE; return false; }
        return true;
    }
    uint64_t at = sizeof h;
    Record r;
    while (at + sizeof r <= (uint64_t)size.QuadPart && ReadAt(g_h, at, &r, sizeof r)) {
        if (r.magic != kMagic || !r.w || !r.h || r.w > 2048 || r.h > 2048 || r.packed > (64u << 20) || at + sizeof r + r.packed > (uint64_t)size.QuadPart) break;
        s.known[r.key] = {at + sizeof r, r};
        at += sizeof r + r.packed;
    }
    s.end = at;
    Log("surface detail: %d %s on the disk, %.0f MB", (int)s.known.size(), s.what, at / 1048576.0);
    return true;
}

// a record's bytes, unpacked
bool Load(Store& s, uint64_t key, Record& r, std::vector<uint8_t>& flat, size_t (*size)(const Record&)) {
    if (!Open(s)) return false;
    const auto it = s.known.find(key);
    if (it == s.known.end()) return false;
    r = it->second.r;
    std::vector<uint8_t> in(r.packed);
    flat.resize(size(r));
    SIZE_T got = 0;
    if (!flat.empty() && ReadAt(s.h, it->second.at, in.data(), r.packed) && (uint32_t)Hash(in.data(), in.size(), key) == r.check &&
        g_decompress(g_unpack, in.data(), in.size(), flat.data(), flat.size(), &got) && got == flat.size()) return true;
    static bool told = false;
    if (!told) Log("surface detail: something damaged among the %s on the disk, made anew", s.what);
    told = true;
    s.known.erase(it);
    return false;
}
void Save(Store& s, uint64_t key, Record r, const std::vector<uint8_t>& flat) {
    std::vector<uint8_t> packed(flat.size() + 4096);
    SIZE_T size = 0;
    if (!g_compress(g_pack, flat.data(), flat.size(), packed.data(), packed.size(), &size)) return;
    r.magic = kMagic; r.packed = (uint32_t)size; r.key = key; r.check = (uint32_t)Hash(packed.data(), size, key);
    // the bytes first, then their record: a file that ends in between has no record for them
    if (!WriteAt(s.h, s.end + sizeof r, packed.data(), (uint32_t)size) || !WriteAt(s.h, s.end, &r, sizeof r)) return;
    s.known[key] = {s.end + sizeof r, r};
    s.end += sizeof r + size;
}
size_t MapSize(const Record& r) { return Pixels(r.w, r.h) * 4; }
// a sharper texture's record: cut holds whether it has alpha and how many sizes
size_t LevelSize(int w, int h, bool alpha) { return (size_t)((w + 3) / 4) * ((h + 3) / 4) * (alpha ? 16 : 8); }
size_t BigSize(const Record& r) {
    size_t n = 0;
    const uint32_t levels = r.cut >> 8;
    if (levels > 12) return 0;
    for (uint32_t i = 0; i < levels; ++i) n += LevelSize(std::max(r.w >> i, 1), std::max(r.h >> i, 1), r.cut & 1);
    return n;
}

}  // namespace

void MapCacheFolder(const std::string& folder) { g_maps.file = folder + "\\" BMTX_FILE "-maps.cache"; g_bigs.file = folder + "\\" BMTX_FILE "-textures.cache"; }

uint64_t MapCacheKey(const void* raw, size_t bytes, int w, int h, int format) {
    const int what[4] = {w, h, format, (int)bytes};
    return Hash((const uint8_t*)raw, bytes, Hash((const uint8_t*)what, sizeof what, 0xCBF29CE484222325ull));
}

bool MapCacheGet(uint64_t key, SurfaceMap& out) {
    Record r;
    std::vector<uint8_t> flat;
    if (!Load(g_maps, key, r, flat, &MapSize)) return false;
    const size_t n = Pixels(r.w, r.h);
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
    InterlockedIncrement(&g_maps.found);
    return true;
}

void MapCachePut(uint64_t key, const SurfaceMap& m) {
    InterlockedIncrement(&g_maps.made);
    if (m.levels.empty() || !Open(g_maps) || g_maps.end > kMost) return;
    const size_t n = Pixels(m.w, m.h);
    std::vector<uint8_t> flat(n * 4);
    for (int c = 0; c < 4; ++c) {
        uint8_t was = 0;
        size_t i = n * c;
        for (const auto& l : m.levels) for (uint32_t p : l) { if (i >= n * (c + 1)) return; const uint8_t v = (uint8_t)(p >> (c * 8)); flat[i++] = (uint8_t)(v - was); was = v; }
        if (i != n * (c + 1)) return;
    }
    Record r{};
    r.w = (uint16_t)m.w; r.h = (uint16_t)m.h; r.cut = m.cut; r.stats = m.stats;
    Save(g_maps, key, r, flat);
}

bool BigCacheGet(uint64_t key, BigTexture& out) {
    Record r;
    std::vector<uint8_t> flat;
    if (!Load(g_bigs, key, r, flat, &BigSize)) return false;
    out = {};
    out.w = r.w; out.h = r.h; out.alpha = r.cut & 1;
    const uint8_t* p = flat.data();
    for (uint32_t i = 0; i < r.cut >> 8; ++i) { const size_t n = LevelSize(std::max(r.w >> i, 1), std::max(r.h >> i, 1), out.alpha); out.levels.emplace_back(p, p + n); p += n; }
    InterlockedIncrement(&g_bigs.found);
    return true;
}

void BigCachePut(uint64_t key, const BigTexture& t) {
    InterlockedIncrement(&g_bigs.made);
    if (t.levels.empty() || !Open(g_bigs) || g_bigs.end > kMost) return;
    Record r{};
    r.w = (uint16_t)t.w; r.h = (uint16_t)t.h; r.cut = (t.alpha ? 1u : 0u) | (uint32_t)t.levels.size() << 8;
    std::vector<uint8_t> flat;
    for (const auto& l : t.levels) flat.insert(flat.end(), l.begin(), l.end());
    if (flat.size() == BigSize(r)) Save(g_bigs, key, r, flat);
}

void MapCacheCounts(int& found, int& made, double& mb) { found = g_maps.found; made = g_maps.made; mb = g_maps.end / 1048576.0; }
void BigCacheCounts(int& found, int& made, double& mb) { found = g_bigs.found; made = g_bigs.made; mb = g_bigs.end / 1048576.0; }
