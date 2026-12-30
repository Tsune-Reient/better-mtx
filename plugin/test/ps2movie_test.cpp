// Decodes a PS2 movie without the game: ps2movie_test <file.pss> [out.yuv [frames]] (raw 4:2:0, to compare with ffmpeg's;
// a name with .bgra gets the game's own 32-bit pictures instead).
#include <windows.h>

#include <fcntl.h>
#include <io.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "../src/mpeg2.h"
#include "../src/pss.h"
#include "../src/yuv_to_rgb.h"

int main(int argc, char** argv) {
    if (argc < 2) return 1;
    FILE* in = std::fopen(argv[1], "rb");
    if (!in) { std::puts("can't open the file"); return 1; }
    const bool pipe = argc > 2 && !std::strcmp(argv[2], "-");   // to standard output
    if (pipe) _setmode(_fileno(stdout), _O_BINARY);
    FILE* out = pipe ? stdout : argc > 2 ? std::fopen(argv[2], "wb") : nullptr;
    const int limit = argc > 3 ? std::atoi(argv[3]) : 0;
    const bool rgb = argc > 2 && std::strstr(argv[2], ".bgra");
    std::vector<uint8_t> pic;
    int frames = 0;
    size_t samples = 0;
    long long loud = 0;
    Mpeg2Video video([&](const Mpeg2Frame& f) {
        if (rgb && frames < limit) {
            const int h = 448, w = (int)f.y.size() / h;   // all the disc's movies are 640x448
            pic.resize((size_t)w * h * 4);
            YuvToBgrx(f.y.data(), f.u.data(), f.v.data(), w, h, pic.data(), w * 4);
            std::fwrite(pic.data(), 1, pic.size(), out);
        } else if (out && !rgb && (!limit || frames < limit)) {
            std::fwrite(f.y.data(), 1, f.y.size(), out);
            std::fwrite(f.u.data(), 1, f.u.size(), out);
            std::fwrite(f.v.data(), 1, f.v.size(), out);
        }
        ++frames;
    });
    PssReader reader;
    std::vector<uint8_t> chunk(256 * 1024);
    const auto t0 = std::chrono::steady_clock::now();
    bool ok = true;
    while (ok && (!limit || frames < limit)) {
        const size_t n = std::fread(chunk.data(), 1, chunk.size(), in);
        if (!n) break;
        ok = reader.Push(chunk.data(), n, [&](const uint8_t* p, size_t k) { return video.Push(p, k); },
                         [&](const int16_t* s, size_t k) { samples += k; for (size_t i = 0; i < k * 2; ++i) loud += std::abs(s[i]); });
    }
    if (ok && !limit) ok = video.Finish();
    const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::fprintf(stderr, "%s: %dx%d, %.3f fps, %d frames in %.2f s (%.2f ms each); sound %d Hz, %.2f s, average level %lld; %d damaged strips\n",
                ok ? "ok" : video.Error().c_str(), video.Width(), video.Height(), video.Fps(), frames, s, frames ? s * 1000 / frames : 0,
                reader.rate, reader.rate ? (double)samples / reader.rate : 0, samples ? loud / (long long)(samples * 2) : 0, video.Damaged());
    if (out) std::fclose(out);
    return ok ? 0 : 1;
}
