// Testattrappe der NDI-Laufzeit (nur für lokale Tests unter Linux):
//   g++ -shared -fPIC tests/ndi-attrappe/fake.cpp -o /tmp/fakendi/libndi.so.6 && LD_LIBRARY_PATH=/tmp/fakendi "AVC Studio" …
// Protokolliert gesendete Bilder (/tmp/fakendi/sent.ppm) und liefert als Quelle „TESTRECHNER (Kamera 1)“ einen Farbverlauf.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#include <ctime>
struct Source { const char* name; const char* url; };
struct VideoFrame { int xres, yres; uint32_t fourCC; int rateN, rateD; float aspect; int formatType; int64_t timecode; uint8_t* data; int stride; const char* metadata; int64_t timestamp; };
static int sent = 0;
static Source src[1] = { { "TESTRECHNER (Kamera 1)", nullptr } };
static std::vector<uint8_t> img;
extern "C" {
bool NDIlib_initialize() { return true; }
void* NDIlib_send_create (const void*) { return (void*) 1; }
void NDIlib_send_destroy (void*) {}
void NDIlib_send_send_video_v2 (void*, const VideoFrame* f)
{
    if (++sent % 100 == 0)
    {
        FILE* o = fopen ("/tmp/fakendi/sent.ppm", "wb");
        fprintf (o, "P6 %d %d 255\n", f->xres, f->yres);
        for (int i = 0; i < f->xres * f->yres; ++i) fwrite (f->data + i * 4, 1, 3, o);
        fclose (o);
        fprintf (stderr, "NDI-Attrappe: Bild %dx%d fourcc=%08x stride=%d\n", f->xres, f->yres, f->fourCC, f->stride);
    }
}
void* NDIlib_find_create_v2 (const void*) { return (void*) 1; }
void NDIlib_find_destroy (void*) {}
bool NDIlib_find_wait_for_sources (void*, uint32_t) { return true; }
const Source* NDIlib_find_get_current_sources (void*, uint32_t* n) { *n = 1; return src; }
void* NDIlib_recv_create_v3 (const void*) { return (void*) 1; }
void NDIlib_recv_destroy (void*) {}
int NDIlib_recv_capture_v2 (void*, VideoFrame* f, void*, void*, uint32_t)
{
    img.assign (640 * 360 * 4, 0);
    for (int y = 0; y < 360; ++y) for (int x = 0; x < 640; ++x) { auto* p = &img[(y * 640 + x) * 4]; p[0] = 255; p[1] = (uint8_t) (y * 255 / 360); p[2] = 0; p[3] = 255; }
    memset (f, 0, sizeof *f); f->xres = 640; f->yres = 360; f->fourCC = 'R' | 'G' << 8 | 'B' << 16 | 'A' << 24; f->data = img.data(); f->stride = 640 * 4;
    struct timespec t { 0, 33000000 }; nanosleep (&t, nullptr);
    return 1;
}
void NDIlib_recv_free_video_v2 (void*, const VideoFrame*) {}
}
