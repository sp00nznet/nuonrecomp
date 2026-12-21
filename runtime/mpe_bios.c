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
static uint32_t fields;                /* VidSync's field counter */
static uint32_t heap = 0x40800000u;    /* MemAlloc: upper half of SDRAM */

void mpe_bios_set_disc(FILE *f) { disc = f; }

static void put32(mpe_t *m, uint32_t a, uint32_t v) { if (a) mpe_wr32(m, a, v); }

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
    if (cb) { m->g.r[0] = mode; m->g.r[1] = count - 1; mpe_call(m, cb); }
    return 0;
}

/* void *MemLocalScratch(unsigned *size): local data RAM below the stack */
static int mem_local_scratch(mpe_t *m) { put32(m, A(0), 0x1000); return 0x20100000; }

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

/* long VidSync(int n) */
static int vid_sync(mpe_t *m) {
    if ((int32_t)A(0) != -1) fields += (int32_t)A(0) > 0 ? A(0) : 1;
    return (int)fields;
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

static const struct { uint32_t addr; bios_fn fn; } HANDLERS[] = {
    {0x80000030u, controller_init},   /* ControllerInitialize */
    {0x80000048u, ok0},               /* DCacheSyncRegion */
    {0x80000050u, ok0},               /* DCacheSync */
    {0x80000058u, ok0},               /* DCacheInvalidateRegion */
    {0x80000060u, ok0},               /* DCacheFlush */
    {0x80000070u, time_elapsed},      /* TimeElapsed */
    {0x800000b0u, vid_sync},          /* VidSync */
    {0x800000c0u, ok1},               /* VidConfig (no display yet) */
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
