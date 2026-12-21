/* mpe_video.c - the video output: shows the bitmap of the main channel.
 *
 * VidConfig, VidSetup and VidChangeBase (bios.pdf section 10) say where the
 * main channel's bitmap is; once per field the clock thread converts it from
 * YCrCb to RGB and shows it. Bitmaps are laid out as pixel DMA writes them
 * (mpe_rt.c): row by row, XSIZE*8 pixels a row.
 *
 *   MPE_HEADLESS=1   no window
 *   MPE_SHOT=f.bmp   write the frame to f.bmp at field MPE_SHOT_AT (default 600)
 *   MPE_PAD=600:2000,620:0   from field 600 hold buttons 0x2000 (Start), at 620 release
 *
 * The pad is also the keyboard while the window has focus (see KEYS).
 *
 * ponytail: main channel only (no OSD overlay), 16 and 32 bit pixels, no
 * scaling to dest_width; the window shows the source size, doubled.
 */
#include "mpe_rt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#endif

static volatile uint32_t ch_flags, ch_base, ch_x, ch_y, ch_w, ch_h;

void mpe_video_channel(uint32_t flags, uint32_t base, uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    ch_flags = flags; ch_base = base; ch_x = x; ch_y = y;
    if (w) ch_w = w;
    if (h) ch_h = h;
}
void mpe_video_base(uint32_t flags, uint32_t base) { ch_flags = flags; ch_base = base; }

static uint8_t clamp8(int v) { return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v); }

/* ITU-R 601: studio-range Y. Chroma is offset by 128: games finish a frame
 * with chroma normalisation on (see mpe_pixel.h). */
static uint32_t rgb(int y, int cr, int cb) {
    /* BT.601 gain, but black is Y = 0: Ballistic's own RGB -> YCrCb matrix
     * adds no 16, and its frames only match its render target this way */
    y *= 298; cr -= 128; cb -= 128;
    return (uint32_t)clamp8((y + 409 * cr + 128) >> 8) << 16 | (uint32_t)clamp8((y - 100 * cb - 208 * cr + 128) >> 8) << 8 |
           clamp8((y + 516 * cb + 128) >> 8);
}

/* the frame as 0x00RRGGBB, w*h; 0 if there is nothing to show */
static int frame(mpe_t *m, uint32_t *out, int *w, int *h) {
    uint32_t flags = ch_flags, width = (flags >> 16 & 0xFF) * 8, pp = flags >> 4 & 15;
    int bpp = pp == 2 || pp == 8 ? 2 : pp == 4 || pp == 5 ? 4 : pp == 6 ? 8 : 0;
    int p16 = pp == 2 || pp == 5 || pp == 8;  /* 16-bit pixels, then Z for 5 */
    *w = (int)(ch_w ? ch_w : width); *h = (int)(ch_h ? ch_h : 240);
    if (!ch_base || !bpp || *w > 1024 || *h > 1024) return 0;
    for (int y = 0; y < *h; y++) {
        const uint8_t *row = mpe_host(m, ch_base + ((ch_y + y) * width + ch_x) * bpp, *w * bpp);
        if (!row) return 0;
        for (int x = 0; x < *w; x++) {
            const uint8_t *p = row + x * bpp;
            if (p16) {
                unsigned v = p[0] << 8 | p[1];
                out[y * *w + x] = rgb((v >> 10 & 63) << 2 | 2, (v >> 5 & 31) << 3 | 4, (v & 31) << 3 | 4);   /* centre of each step */
            } else {
                out[y * *w + x] = rgb(p[0], p[1], p[2]);
            }
        }
    }
    return 1;
}

static void put_le(FILE *f, uint32_t v, int n) { for (int i = 0; i < n; i++) fputc(v >> 8 * i & 0xFF, f); }

static void write_bmp(const char *path, const uint32_t *px, int w, int h) {
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fputs("BM", f); put_le(f, 54 + w * h * 4, 4); put_le(f, 0, 4); put_le(f, 54, 4);
    put_le(f, 40, 4); put_le(f, w, 4); put_le(f, (uint32_t)-h, 4); put_le(f, 1, 2); put_le(f, 32, 2);
    put_le(f, 0, 4); put_le(f, w * h * 4, 4); put_le(f, 2835, 4); put_le(f, 2835, 4); put_le(f, 0, 4); put_le(f, 0, 4);
    fwrite(px, 4, (size_t)w * h, f);
    fclose(f);
    fprintf(stderr, "mpe: frame written to %s (%dx%d)\n", path, w, h);
}

#ifdef _WIN32
static HWND wnd;
static LRESULT CALLBACK wnd_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_CLOSE) ExitProcess(0);
    return DefWindowProcA(h, msg, wp, lp);
}
static void show(const uint32_t *px, int w, int h) {
    if (!wnd) {
        WNDCLASSA c = {0};
        c.lpfnWndProc = wnd_proc; c.hInstance = GetModuleHandleA(NULL); c.lpszClassName = "nuonrecomp";
        c.hCursor = LoadCursor(NULL, IDC_ARROW);
        RegisterClassA(&c);
        RECT r = {0, 0, w * 2, h * 2};
        AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
        wnd = CreateWindowA("nuonrecomp", "nuonrecomp", WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT,
                            r.right - r.left, r.bottom - r.top, NULL, NULL, c.hInstance, NULL);
    }
    BITMAPINFO bi = {0};
    bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    RECT cr; GetClientRect(wnd, &cr);
    HDC dc = GetDC(wnd);
    StretchDIBits(dc, 0, 0, cr.right, cr.bottom, 0, 0, w, h, px, &bi, DIB_RGB_COLORS, SRCCOPY);
    ReleaseDC(wnd, dc);
    MSG msg;
    while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageA(&msg); }
}
#else
static void show(const uint32_t *px, int w, int h) { (void)px; (void)w; (void)h; }   /* ponytail: no window off Windows yet */
#endif

/* once per field, on the clock thread */
/* Controller slot 1 (bios.pdf 11.2, 16 bytes a slot at the address
 * ControllerInitialize returns): word 0 status and properties, word 1 the
 * buttons in its high half.  Button bits are the SDK's CTRLR_BITNUM_*. */
#define PAD_ADDR 0x80000910u
static const struct { int vk; uint16_t bit; } KEYS[] = {
    {0x0D, 1 << 13}, {' ', 1 << 13},          /* Start: Enter, Space */
    {'X', 1 << 14}, {'Z', 1 << 3},            /* A, B */
    {0x27, 1 << 8}, {0x26, 1 << 9}, {0x25, 1 << 10}, {0x28, 1 << 11},   /* d-pad: arrows */
    {'D', 1 << 0}, {'W', 1 << 1}, {'A', 1 << 2}, {'S', 1 << 15},       /* C buttons */
    {'E', 1 << 4}, {'Q', 1 << 5}, {0x1B, 1 << 12},                       /* R, L, Nuon: Esc */
};
static void pad(mpe_t *m, uint32_t field) {
    static const char *script; static int init;
    static uint32_t held;
    if (!init) { init = 1; script = getenv("MPE_PAD"); }
    while (script && *script) {               /* "field:hex,..." in field order */
        char *e; unsigned long at = strtoul(script, &e, 10);
        if (at > field || *e != ':') break;
        held = (uint32_t)strtoul(e + 1, &e, 16);
        script = *e == ',' ? e + 1 : e;
    }
    uint32_t b = held;
#ifdef _WIN32
    if (wnd && GetForegroundWindow() == wnd)
        for (size_t i = 0; i < sizeof KEYS / sizeof *KEYS; i++)
            if (GetAsyncKeyState(KEYS[i].vk) & 0x8000) b |= KEYS[i].bit;
#endif
    mpe_wr32(m, PAD_ADDR, 0x4000000Fu);       /* status, STDBUTTONS|DPAD|SHOULDER|EXTBUTTONS */
    mpe_wr32(m, PAD_ADDR + 4, b << 16);
}

void mpe_video_field(mpe_t *m, uint32_t field) {
    pad(m, field);
    static uint32_t px[1024 * 1024];
    static int headless = -1, shot_at;
    static const char *shot;
    if (headless < 0) {
        headless = getenv("MPE_HEADLESS") != NULL;
        shot = getenv("MPE_SHOT");
        shot_at = getenv("MPE_SHOT_AT") ? atoi(getenv("MPE_SHOT_AT")) : 600;
    }
    if (!(field & 1)) return;                 /* a frame is two fields */
    int w, h;
    if (!frame(m, px, &w, &h)) return;
    if (shot && field >= (uint32_t)shot_at) {
        write_bmp(shot, px, w, h);
        if (getenv("MPE_SHOT_RAW")) {         /* the bitmap as stored, for working out its format */
            FILE *f = fopen(getenv("MPE_SHOT_RAW"), "wb");
            uint8_t *b = f ? mpe_host(m, ch_base, (ch_flags >> 16 & 0xFF) * 8 * 2 * 240) : NULL;
            if (b) fwrite(b, 1, (ch_flags >> 16 & 0xFF) * 8 * 2 * 240, f);
            if (f) fclose(f);
        }
        shot = NULL;
    }
    static const char *rec; static uint32_t rec_from, rec_to;
    if (!rec && getenv("MPE_RECORD")) {
        rec = getenv("MPE_RECORD");
        rec_from = getenv("MPE_RECORD_FROM") ? atoi(getenv("MPE_RECORD_FROM")) : 0;
        rec_to = getenv("MPE_RECORD_TO") ? atoi(getenv("MPE_RECORD_TO")) : 0xFFFFFFFFu;
    }
    if (rec && field >= rec_from && field <= rec_to) {
        char path[512];
        snprintf(path, sizeof path, "%s/%06u.bmp", rec, field);
        write_bmp(path, px, w, h);
    }
    if (!headless) show(px, w, h);
}
