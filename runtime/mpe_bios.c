/* mpe_bios.c - high-level BIOS for recompiled programs.
 *
 * A program calls the BIOS through a jump table at $8000_0000 (8 bytes an
 * entry). The addresses and names below are interface facts, read from the
 * SDK's librombios.a with its own vmnm tool. A handler takes its arguments in
 * r0.. and returns in r0, like a C call. Entries without a handler log once
 * and return 0.
 */
#include "mpe_rt.h"
#include "../tools/mperecomp/image.h"
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
static void spin_yield(void) { Sleep(0); }
#else
#include <sched.h>
static void spin_yield(void) { sched_yield(); }
#endif
#ifndef _WIN32
#define _fseeki64 fseeko
#endif

static const struct { uint32_t addr; const char *name; } BIOS[] = {
    {0x80000000u, "CommSend"},
    {0x80000008u, "CommSendInfo"},
    {0x80000010u, "CommRecvInfo"},
    {0x80000018u, "CommRecvInfoQuery"},
    {0x80000020u, "CommSendRecv"},
    {0x80000028u, "CommSendRecvInfo"},
    {0x80000030u, "ControllerInitialize"},
    {0x80000038u, "ControllerExtendedInfo"},
    {0x80000040u, "TimeOfDay"},
    {0x80000048u, "DCacheSyncRegion"},
    {0x80000050u, "DCacheSync"},
    {0x80000058u, "DCacheInvalidateRegion"},
    {0x80000060u, "DCacheFlush"},
    {0x80000068u, "TimerInit"},
    {0x80000070u, "TimeElapsed"},
    {0x80000078u, "TimeToSleep"},
    {0x80000080u, "MPEAlloc"},
    {0x80000088u, "MPEAllocSpecific"},
    {0x80000090u, "MPEFree"},
    {0x80000098u, "MPEsAvailable"},
    {0x800000a0u, "IntSetVectorX"},
    {0x800000a8u, "IntGetVector"},
    {0x800000b0u, "VidSync"},
    {0x800000b8u, "VidSetup"},
    {0x800000c0u, "VidConfig"},
    {0x800000c8u, "VidQueryConfig"},
    {0x800000d0u, "VidChangeBase"},
    {0x800000d8u, "VidChangeScroll"},
    {0x800000e0u, "VidSetCLUTRange"},
    {0x800000e8u, "BiosInit"},
    {0x800000f0u, "BiosExit"},
    {0x800000f8u, "BiosReboot"},
    {0x80000100u, "BiosPoll"},
    {0x80000108u, "BiosPauseMsg"},
    {0x80000110u, "AudioQueryChannelMode"},
    {0x80000118u, "AudioSetChannelMode"},
    {0x80000120u, "AudioQuerySampleRates"},
    {0x80000128u, "AudioSetSampleRate"},
    {0x80000130u, "AudioReset"},
    {0x80000138u, "AudioMute"},
    {0x80000140u, "AudioSetDMABuffer"},
    {0x80000148u, "MemInit"},
    {0x80000150u, "MemAdd"},
    {0x80000158u, "MemAlloc"},
    {0x80000160u, "MemFree"},
    {0x80000168u, "MemLocalScratch"},
    {0x80000170u, "MemLoadCoffX"},
    {0x80000178u, "DownloadCoff"},
    {0x80000180u, "StreamLoadCoff"},
    {0x80000188u, "DMALinear"},
    {0x80000190u, "DMABiLinear"},
    {0x80000198u, "FileOpen"},
    {0x800001a0u, "FileClose"},
    {0x800001a8u, "FileRead"},
    {0x800001b0u, "FileWrite"},
    {0x800001b8u, "FileIoctl"},
    {0x800001c0u, "FileFstat"},
    {0x800001c8u, "FileStat"},
    {0x800001d0u, "FileIsatty"},
    {0x800001d8u, "FileLseek"},
    {0x800001e0u, "FileLink"},
    {0x800001e8u, "FileLstat"},
    {0x800001f0u, "FileUnlink"},
    {0x800001f8u, "NetAccept"},
    {0x80000200u, "NetBind"},
    {0x80000208u, "NetConnect"},
    {0x80000210u, "NetGethostname"},
    {0x80000218u, "NetGetpeername"},
    {0x80000220u, "NetGetsockname"},
    {0x80000228u, "NetGetsockopt"},
    {0x80000230u, "NetListen"},
    {0x80000238u, "NetRecv"},
    {0x80000240u, "NetRecvfrom"},
    {0x80000248u, "NetRecvmsg"},
    {0x80000250u, "NetSend"},
    {0x80000258u, "NetSendmsg"},
    {0x80000260u, "NetSendto"},
    {0x80000268u, "NetSethostname"},
    {0x80000270u, "NetSetsockopt"},
    {0x80000278u, "NetShutdown"},
    {0x80000280u, "NetSocket"},
    {0x80000288u, "CommSendDirect"},
    {0x80000290u, "comm_recv"},
    {0x80000298u, "comm_query"},
    {0x800002a0u, "serial_delay"},
    {0x800002a8u, "serial_read"},
    {0x800002b0u, "serial_write"},
    {0x800002b8u, "serial_write_direct"},
    {0x800002c0u, "MediaOpen"},
    {0x800002c8u, "MediaClose"},
    {0x800002d0u, "MediaGetDevicesAvailable"},
    {0x800002d8u, "MediaGetInfo"},
    {0x800002e0u, "MediaGetStatus"},
    {0x800002e8u, "MediaRead"},
    {0x800002f0u, "MediaWrite"},
    {0x800002f8u, "MediaIoctl"},
    {0x80000300u, "spinwait"},
    {0x80000308u, "CacheConfigX"},
    {0x80000310u, "LoadGame"},
    {0x80000318u, "LoadPE"},
    {0x80000320u, "Dma_wait"},
    {0x80000328u, "Dma_do"},
    {0x80000330u, "PatchJumptable"},
    {0x80000338u, "BiosResume"},
    {0x80000340u, "MPEStop"},
    {0x80000348u, "MPERun"},
    {0x80000350u, "MPEWait"},
    {0x80000358u, "MPEReadRegister"},
    {0x80000360u, "MPEWriteRegister"},
    {0x80000368u, "SetParentalControl"},
    {0x80000370u, "GetParentalControl"},
    {0x80000378u, "BiosGetInfo"},
    {0x80000380u, "LoadTest"},
    {0x80000388u, "MPELoad"},
    {0x80000390u, "MPEAllocThread"},
    {0x80000398u, "MediaInitMPE"},
    {0x800003a0u, "MediaShutdownMPE"},
    {0x800003a8u, "SecureForPE"},
    {0x800003b0u, "StartImageValid"},
    {0x800003b8u, "SetStartImage"},
    {0x800003c0u, "GetStartImage"},
    {0x800003c8u, "FindName"},
    {0x800003d0u, "DeviceDetect"},
    {0x800003d8u, "MPERunThread"},
    {0x800003e0u, "BiosIRMask"},
    {0x800003e8u, "ChangeDisk"},
    {0x800003f0u, "DiskGetTotalSlots"},
    {0x800003f8u, "pf_add_driver"},
    {0x80000400u, "SetDefaultColor"},
    {0x80000408u, "DisplayBootImage"},
    {0x80000410u, "serial_write_cmd"},
    {0x80000418u, "GetMemDevice"},
    {0x80000420u, "WriteMemDevSector"},
    {0x80000428u, "ReadMemDev"},
    {0x80000430u, "AttachFsDevice"},
    {0x80000438u, "DiskEject"},
    {0x80000440u, "DiskRetract"},
    {0x80000448u, "GetSystemSettingsBuffer"},
    {0x80000450u, "GetSystemSetting"},
    {0x80000458u, "SetSystemSetting"},
    {0x80000460u, "GetSystemSettingLength"},
    {0x80000468u, "LoadSystemSettings"},
    {0x80000470u, "StoreSystemSettings"},
    {0x80000478u, "mount"},
    {0x80000480u, "MPEStatus"},
    {0x80000488u, "kprintf"},
    {0x80000490u, "ControllerPollRate"},
    {0x80000498u, "VidSetOutputType"},
    {0x800004a0u, "LoadDefaultSystemSettings"},
    {0x800004a8u, "SetISRExitHook"},
    {0x800004b0u, "CompatibilityMode"},
};

typedef int (*bios_fn)(mpe_t *m);   /* returns r0 */

#define A(n) (m->g.r[n])

static FILE *disc;                     /* the disc image MediaRead reads from */
static uint64_t media_base[8];         /* per handle: byte offset of the opened file */
static uint32_t heap = 0x40800000u;    /* MemAlloc: upper half of SDRAM */

void mpe_bios_set_disc(FILE *f) { disc = f; }

static void put32(mpe_t *m, uint32_t a, uint32_t v) { if (a) mpe_wr32(m, a, v); }
static uint32_t get32(mpe_t *m, uint32_t a) { return mpe_rd32(m, &m->g, a); }

static int ok0(mpe_t *m) { (void)m; return 0; }
static int ok1(mpe_t *m) { (void)m; return 1; }

/* ponytail: the Presentation Engine interface ($8000_8000..) is not in any
 * public SDK file. Ballistic polls $8000_8148 until it returns non-zero;
 * returning 1 is a guess that lets it go on. Replace with real behaviour
 * once it is identified. */
static int pe_ready(mpe_t *m) { (void)m; return 1; }

/* ponytail: Ballistic plays its intro movie through the Presentation Engine:
 * $8000_8de8 starts playback of a sector range (r1 start, r2 end) and it then
 * polls $8000_8cc0 until that returns non-zero. With no MPEG decoder yet, the
 * movie "ends" at once. Inferred from the game's calls, not from a document. */
static int pe_movie_done(mpe_t *m) { (void)m; return 1; }

/* ControllerData *ControllerInitialize(void): a zeroed array in BIOS RAM */
static int controller_init(mpe_t *m) { (void)m; return 0x80000900; }

/* int MediaOpen(int device, const char *name, int mode, int *blocksize):
 * name is a file in the disc's NUON directory (Ballistic: NUON.DAT), and
 * MediaRead's block numbers count from its start. NULL or "" means the disc. */
static int media_open(mpe_t *m) {
    char name[64] = "NUON/";
    for (int i = 0; A(1) && i < 58; i++) if (!(name[5 + i] = (char)mpe_rd8(m, &m->g, A(1) + i))) break;
    uint64_t off = 0; uint32_t size;
    if (!disc || (name[5] && iso_find(disc, name, &off, &size))) {
        fprintf(stderr, "mpe: MediaOpen: no %s on the disc\n", name);
        return 0;
    }
    int h = 1;
    while (h < 8 && media_base[h]) h++;
    if (h == 8) return 0;
    media_base[h] = off ? off : 1;      /* nonzero marks the handle in use */
    put32(m, A(3), 2048);
    return h;
}

static int media_close(mpe_t *m) { if (A(0) < 8) media_base[A(0)] = 0; return 0; }

/* int MediaRead(int handle, int mode, long start, long count, void *buf, callback) */
static int media_read(mpe_t *m) {
    uint32_t h = A(0), mode = A(1), start = A(2), count = A(3), buf = A(4), cb = A(5);
    uint8_t *dst = mpe_host(m, buf, count * 2048);
    uint64_t base = h < 8 && media_base[h] > 1 ? media_base[h] : 0;
    if (!disc || !dst || _fseeki64(disc, (long long)(base + (uint64_t)start * 2048), SEEK_SET) ||
        fread(dst, 2048, count, disc) != count) {
        fprintf(stderr, "mpe: MediaRead of %u blocks at %u to %08x failed\n", count, start, buf);
        return -1;
    }
    if (cb) { m->g.r[0] = mode; m->g.r[1] = count - 1; mpe_call_ret(m, cb); }
    return 0;
}

/* void *MemLocalScratch(unsigned *size): local data RAM below the stack */
static int mem_local_scratch(mpe_t *m) { put32(m, A(0), 0x1000); return 0x20100000; }

/* struct BiosInfo *BiosGetInfo(void): major, minor, vm and oem revisions
 * (16 bits each), then info and date strings. Kept in the BIOS's own low
 * memory. ponytail: version 1.0, which no game's BIOS patch table names. */
static int bios_get_info(mpe_t *m) {
    const uint32_t at = 0x8000fe00u;
    static const char info[] = "nuonrecomp BIOS 1.0", date[] = "2026";
    put32(m, at, 0x00010000u); put32(m, at + 4, 0);
    put32(m, at + 8, at + 16); put32(m, at + 12, at + 48);
    for (unsigned i = 0; i < sizeof info; i += 4) put32(m, at + 16 + i, (uint32_t)info[i] << 24 | (uint32_t)(i + 1 < sizeof info ? info[i + 1] : 0) << 16 | (uint32_t)(i + 2 < sizeof info ? info[i + 2] : 0) << 8 | (i + 3 < sizeof info ? (uint8_t)info[i + 3] : 0));
    for (unsigned i = 0; i < sizeof date; i += 4) put32(m, at + 48 + i, (uint32_t)date[i] << 24 | (uint32_t)(i + 1 < sizeof date ? date[i + 1] : 0) << 16 | (uint32_t)(i + 2 < sizeof date ? date[i + 2] : 0) << 8 | (i + 3 < sizeof date ? (uint8_t)date[i + 3] : 0));
    return (int)at;
}

/* void *MemAlloc(unsigned long size, unsigned align, unsigned flags): bump allocator */
static int mem_alloc(mpe_t *m) {
    uint32_t align = A(1) ? A(1) : 16, a = (heap + align - 1) & ~(align - 1);
    if (a + A(0) > 0x40000000u + MPE_MAINBUS_SIZE) return 0;
    heap = a + A(0);
    return (int)a;
}

/* void DMALinear(long flags, void *base, void *intaddr): bits 16-22 scalars, bit 13 read */
static int dma_linear(mpe_t *m) {
    uint32_t n = (A(0) >> 16 & 0x7F) * 4;
    uint8_t *ext = mpe_host(m, A(1), n), *in = mpe_host(m, A(2), n);
    if (!ext || !in) { fprintf(stderr, "mpe: DMALinear %08x <-> %08x out of range\n", A(1), A(2)); return 0; }
    if (A(0) >> 13 & 1) memcpy(in, ext, n); else memcpy(ext, in, n);
    return 0;
}

/* void DMABiLinear(flags, base, xinfo, yinfo, mpeaddr): one pixel transfer */
static int dma_bilinear(mpe_t *m) {
    uint32_t c[5] = {A(0), A(1), A(2), A(3), A(4)};
    mpe_pixel_dma(m, c);
    return 0;
}

/* ---- video (bios.pdf section 10): where the main channel's bitmap is ---- */
/* int VidConfig(VidDisplay *display, VidChannel *main, VidChannel *osd, void *reserved):
 * VidChannel is dmaflags, base, dest x/y/w/h, src x/y/w/h, ... */
static int vid_config(mpe_t *m) {
    uint32_t c = A(1);
    if (c) mpe_video_channel(get32(m, c), get32(m, c + 4), get32(m, c + 24), get32(m, c + 28), get32(m, c + 32), get32(m, c + 36));
    return 1;
}
/* void VidSetup(void *base, long dmaflags, int width, int height, int vfilter) */
static int vid_setup(mpe_t *m) { mpe_video_channel(A(1), A(0), 0, 0, A(2), A(3)); return 0; }
/* int VidChangeBase(int which, long dmaflags, void *base): 0 is the main channel */
static int vid_change_base(mpe_t *m) {
    if (A(0) != 0) return 0;                  /* ponytail: no OSD channel */
    mpe_video_base(A(1), A(2));
    return 1;
}

/* long VidSync(int n): wait for n fields (0: one; -1, -2: no wait). The
 * video interrupt keeps running while we wait. */
static int vid_sync(mpe_t *m) {
    int32_t n = (int32_t)A(0);
    uint32_t until = mpe_fields + (n > 0 ? (uint32_t)n : n == 0 ? 1 : 0);
    while ((int32_t)(mpe_fields - until) < 0) { MPE_POLL(m); spin_yield(); }
    return (int)mpe_fields;
}

/* ---- interrupts (bios.pdf section 3): handlers for the level-1 sources,
 * run on MPE 3 at loop back-edges like any other interrupt ---- */
static uint32_t vectors[32];
static volatile int in_isr;

/* void *IntSetVector(int which, void *newvec): returns the old handler */
static int int_set_vector(mpe_t *m) {
    uint32_t w = A(0) & 31, old = vectors[w];
    vectors[w] = A(1);
    return (int)old;
}
static int int_get_vector(mpe_t *m) { return (int)vectors[A(0) & 31]; }

/* ---- MPE 0's MiniBIOS (bios.pdf section 7), as far as games need it.
 * Packets with comminfo $80-$ff are for the MiniBIOS and the audio code it
 * hosts. The audio library's messages, as Ballistic uses them: $c0 copies
 * code or data into MPE 0 (p0 dst, p1 src, p2 bytes); $af expects an $af
 * packet back; $a0 configures the audio buffer. ponytail: the audio code is
 * loaded but not run, so there is no sound and no $a0 refill requests. ---- */
static mpe_t *other(mpe_t *m, uint32_t id);
static struct { uint32_t p[4], info; } mini_q[16];
static int mini_n;

int mpe_minibios(mpe_t *from, const uint32_t p[4], uint32_t info) {
    switch (info) {
    case 0xc0: {
        mpe_t *z = other(from, 0);
        uint8_t *src = mpe_host(from, p[1], p[2]), *dst = z ? mpe_host(z, p[0], p[2]) : NULL;
        if (src && dst) { memcpy(dst, src, p[2]); mpe_note_load(z, p[0], p[2], p[1]); }
        return 0;
    }
    case 0xaf:
        if (mini_n < 16) { memcpy(mini_q[mini_n].p, p, 16); mini_q[mini_n++].info = 0xaf; }
        return 0;
    }
    static int logged;
    if (logged++ < 8) fprintf(stderr, "mpe: MiniBIOS packet %02x ignored: %08x %08x %08x %08x\n", info, p[0], p[1], p[2], p[3]);
    return 0;
}

/* run the handlers installed for one interrupt, with the registers saved */
static int run_isr(mpe_t *m, uint32_t h, const uint32_t *args, int nargs) {
    mpe_regs_t g = m->g;
    uint32_t jump = m->jump;
    in_isr = 1;
    m->jump = 0;
    for (int i = 0; i < nargs; i++) m->g.r[i] = args[i];
    mpe_call_ret(m, h);
    int r = (int)m->g.r[0];
    in_isr = 0;
    m->g = g; m->jump = jump;
    return r;
}

void mpe_bios_irq(mpe_t *m) {
    if (in_isr) return;
    static const int order[] = {31, 29};      /* video, then timer 0 */
    for (int k = 0; k < 2; k++) {
        int b = order[k];
        if (!(m->ctl[0xd0 / 4] & 1u << b)) continue;
        m->ctl[0xd0 / 4] &= ~(1u << b);       /* the BIOS clears its own sources */
        if (vectors[b]) run_isr(m, vectors[b], NULL, 0);
    }
    if (!m->recv_full && mini_n) {            /* a MiniBIOS reply */
        memcpy(m->recv, mini_q[0].p, 16);
        m->recv_src = 0; m->recv_info = mini_q[0].info; m->recv_full = 1; m->recv_offered = 0;
        memmove(mini_q, mini_q + 1, --mini_n * sizeof mini_q[0]);
    }
    /* kIntrCommRecv: CommHandler(id, comminfo, 0, 0, p0, p1, p2, p3); -1
     * means it took the packet, else it stays for CommRecvInfo */
    if (m->recv_full && !m->recv_offered && vectors[4]) {
        uint32_t a[8] = {m->recv_src, m->recv_info, 0, 0, m->recv[0], m->recv[1], m->recv[2], m->recv[3]};
        m->recv_offered = 1;
        if (run_isr(m, vectors[4], a, 8) == -1) m->recv_full = 0;
    }
}

/* int VidQueryConfig(VidDisplay *d): NTSC 720x480 */
static int vid_query_config(mpe_t *m) {
    if (A(0)) { put32(m, A(0), 720); put32(m, A(0) + 4, 480); }
    return 1;
}

/* unsigned long TimeElapsed(long *secs, long *usecs): milliseconds since start */
static int time_elapsed(mpe_t *m) {
    uint32_t ms = (uint32_t)((uint64_t)clock() * 1000 / CLOCKS_PER_SEC);
    put32(m, A(0), ms / 1000); put32(m, A(1), ms % 1000 * 1000);
    return (int)ms;
}

/* ---- MPEs and the comm bus (bios.pdf sections 5, 6) ---- */
static mpe_t *other(mpe_t *m, uint32_t id) {
    if (id >= MPE_COUNT) return NULL;
    if (!mpe_all[id]) {                   /* first use: give it local memory */
        mpe_t *t = calloc(1, sizeof *t);
        if (!t || mpe_init(t, (int)id)) return NULL;
    }
    (void)m;
    return mpe_all[id];
}

static int mpe_alloc_specific(mpe_t *m) { return other(m, A(0)) ? (int)A(0) : -1; }

/* void MPELoad(int mpe, void *mpeaddr, void *linkaddr, long size) */
static int mpe_load_(mpe_t *m) {
    mpe_t *t = other(m, A(0));
    uint8_t *src = mpe_host(m, A(2), A(3)), *dst = t ? mpe_host(t, A(1), A(3)) : NULL;
    if (!src || !dst) { fprintf(stderr, "mpe: MPELoad(%u, %08x, %08x, %x) out of range\n", A(0), A(1), A(2), A(3)); return 0; }
    memcpy(dst, src, A(3));
    mpe_note_load(t, A(1), A(3), A(2));
    return 0;
}

static int mpe_write_register(mpe_t *m) { mpe_t *t = other(m, A(0)); if (t) mpe_wr32(t, A(1), A(2)); return 0; }
static int mpe_read_register(mpe_t *m) { mpe_t *t = other(m, A(0)); return t ? (int)mpe_rd32(t, &t->g, A(1)) : 0; }
static int mpe_run(mpe_t *m) { return other(m, A(0)) ? mpe_start((int)A(0), A(1)) : -1; }

/* void CommSendDirect(long p0, long p1, long p2, long p3, int target, int info) */
static int comm_send_direct(mpe_t *m) {
    uint32_t p[4] = {A(0), A(1), A(2), A(3)};
    mpe_comm_send(m, (int)A(4), p, A(5));
    return (int)A(0);
}

/* void CommSend(int target, long *packet), CommSendInfo(int target, int info, long *packet) */
static int comm_send_mem(mpe_t *m, uint32_t target, uint32_t info, uint32_t pkt) {
    uint32_t p[4];
    for (int i = 0; i < 4; i++) p[i] = mpe_rd32(m, &m->g, pkt + 4 * i);
    mpe_comm_send(m, (int)target, p, info);
    return 0;
}
static int comm_send(mpe_t *m) { return comm_send_mem(m, A(0), 0, A(1)); }
static int comm_send_info(mpe_t *m) { return comm_send_mem(m, A(0), A(1), A(2)); }

/* wait for a packet; 0 if none and !wait */
static int comm_take(mpe_t *m, int wait, uint32_t p[4], uint32_t *src, uint32_t *info) {
    for (long spins = 0; !m->recv_full; spins++) {
        if (!wait) return 0;
        if (spins == 2000000 && getenv("MPE_DEBUG"))
            for (int i = 0; i < MPE_COUNT; i++)
                if (mpe_all[i]) fprintf(stderr, "mpe: MPE %d waits for a packet; MPE %d: calls %llu rsp %d running %d full %d intctl %x r8-r11 %x %x %x %x\n",
                                        m->id, i, (unsigned long long)mpe_all[i]->calls, mpe_all[i]->rsp, mpe_all[i]->running,
                                        mpe_all[i]->recv_full, mpe_all[i]->ctl[0xf0 / 4], mpe_all[i]->g.r[8], mpe_all[i]->g.r[9],
                                        mpe_all[i]->g.r[10], mpe_all[i]->g.r[11]),
                    fprintf(stderr, "     loads: %08x<-%08x+%x %08x<-%08x+%x %08x<-%08x+%x\n",
                            mpe_all[i]->loads[0].vaddr, mpe_all[i]->loads[0].src, mpe_all[i]->loads[0].size,
                            mpe_all[i]->loads[1].vaddr, mpe_all[i]->loads[1].src, mpe_all[i]->loads[1].size,
                            mpe_all[i]->loads[2].vaddr, mpe_all[i]->loads[2].src, mpe_all[i]->loads[2].size);
        MPE_POLL(m);
        spin_yield();
    }
    for (int i = 0; i < 4; i++) p[i] = mpe_rd32(m, &m->g, 0x20500810u + 4 * i);   /* frees the buffer */
    *src = m->recv_src; *info = m->recv_info;
    return 1;
}

/* comm_recv (assembly interface): packet in v0, sender in r4, info in r5 */
static int comm_recv(mpe_t *m) {
    uint32_t p[4], src, info;
    comm_take(m, 1, p, &src, &info);
    m->g.r[1] = p[1]; m->g.r[2] = p[2]; m->g.r[3] = p[3]; m->g.r[4] = src; m->g.r[5] = info;
    return (int)p[0];
}

/* int CommRecvInfo(int *info, long *packet), CommRecvInfoQuery: -1 if none */
static int comm_recv_info_(mpe_t *m, int wait) {
    uint32_t p[4], src, info, ip = A(0), pp = A(1);
    if (!comm_take(m, wait, p, &src, &info)) return -1;
    put32(m, ip, info);
    for (int i = 0; i < 4; i++) put32(m, pp + 4 * i, p[i]);
    return (int)src;
}
static int comm_recv_info(mpe_t *m) { return comm_recv_info_(m, 1); }
static int comm_recv_info_query(mpe_t *m) { return comm_recv_info_(m, 0); }
static int comm_query(mpe_t *m) { return m->recv_full ? 0 : -1; }

/* MiniBIOS jump table (bios.pdf 7.1): packets in v0, sender/target in r4,
 * comminfo in r5 */
static int mini_recv_query(mpe_t *m) {
    if (!m->recv_full) { m->g.r[4] = 0xFFFFFFFFu; return (int)m->g.r[0]; }
    return comm_recv(m);
}
static int mini_send(mpe_t *m) {
    uint32_t p[4] = {A(0), A(1), A(2), A(3)};
    mpe_comm_send(m, (int)A(4), p, A(5));
    return (int)A(0);
}

static const struct { uint32_t addr; bios_fn fn; } HANDLERS[] = {
    {0x80000000u, comm_send},
    {0x80000008u, comm_send_info},
    {0x80000010u, comm_recv_info},
    {0x80000018u, comm_recv_info_query},
    {0x80000088u, mpe_alloc_specific},
    {0x800000a0u, int_set_vector},    /* IntSetVectorX */
    {0x800000a8u, int_get_vector},
    {0x80000288u, comm_send_direct},
    {0x80000290u, comm_recv},
    {0x80000298u, comm_query},
    {0x80000378u, bios_get_info},
    {MPE_MINI_VEC - 8, comm_recv},    /* MINIcommrecv */
    {MPE_MINI_VEC - 12, mini_recv_query},
    {MPE_MINI_VEC - 16, mini_send},
    {0x80000340u, ok0},               /* MPEStop: ponytail, a running host thread cannot be stopped */
    {0x80000348u, mpe_run},
    {0x80000358u, mpe_read_register},
    {0x80000360u, mpe_write_register},
    {0x80000388u, mpe_load_},
    {0x80000030u, controller_init},   /* ControllerInitialize */
    {0x80000048u, ok0},               /* DCacheSyncRegion */
    {0x80000050u, ok0},               /* DCacheSync */
    {0x80000058u, ok0},               /* DCacheInvalidateRegion */
    {0x80000060u, ok0},               /* DCacheFlush */
    {0x80000070u, time_elapsed},      /* TimeElapsed */
    {0x800000b0u, vid_sync},          /* VidSync */
    {0x800000b8u, vid_setup},
    {0x800000c0u, vid_config},
    {0x800000d0u, vid_change_base},
    {0x80000190u, dma_bilinear},
    {0x800000c8u, vid_query_config},  /* VidQueryConfig */
    {0x80000158u, mem_alloc},         /* MemAlloc */
    {0x80000168u, mem_local_scratch}, /* MemLocalScratch */
    {0x80000188u, dma_linear},        /* DMALinear */
    {0x800002c0u, media_open},        /* MediaOpen */
    {0x800002c8u, media_close},       /* MediaClose */
    {0x800002e8u, media_read},        /* MediaRead */
    {0x800002f8u, ok0},               /* MediaIoctl */
    {0x80000300u, ok0},               /* spinwait */
    {0x80000318u, ok0},               /* LoadPE */
    {0x800003a0u, ok0},               /* MediaShutdownMPE */
    {0x800003a8u, ok0},               /* SecureForPE */
    {0x80008148u, pe_ready},          /* Presentation Engine: ready poll (guess) */
    {0x80008cc0u, pe_movie_done},     /* Presentation Engine: movie finished poll (inferred) */
    {0x80008ca0u, pe_movie_done},     /* Presentation Engine: player stopped poll (inferred) */
};

static const char *bios_name(uint32_t a) {
    for (unsigned i = 0; i < sizeof BIOS / sizeof BIOS[0]; i++) if (BIOS[i].addr == a) return BIOS[i].name;
    return a - 0x80008000u < 0x8000u ? "PresentationEngine?" : "?";
}

void mpe_bios(mpe_t *m, uint32_t a) {
    for (unsigned i = 0; i < sizeof HANDLERS / sizeof HANDLERS[0]; i++)
        if (HANDLERS[i].addr == a) {
            static int trace = -1;
            if (trace < 0) trace = getenv("MPE_TRACE") != NULL;
            if (trace) fprintf(stderr, "mpe: %s(%08x, %08x, %08x, %08x, %08x, %08x)", bios_name(a),
                               m->g.r[0], m->g.r[1], m->g.r[2], m->g.r[3], m->g.r[4], m->g.r[5]);
            m->g.r[0] = (uint32_t)HANDLERS[i].fn(m);
            if (trace) fprintf(stderr, " = %08x\n", m->g.r[0]);
            return;
        }
    static uint32_t seen[128]; static int n;
    int known = 0;
    for (int i = 0; i < n; i++) known |= seen[i] == a;
    if (!known) {
        if (n < 128) seen[n++] = a;
        fprintf(stderr, "mpe: BIOS %s (0x%08x) not implemented (r0-r4 %08x %08x %08x %08x %08x, from %08x)\n",
                bios_name(a), a, m->g.r[0], m->g.r[1], m->g.r[2], m->g.r[3], m->g.r[4], m->g.rz);
    }
    m->g.r[0] = 0;
}
