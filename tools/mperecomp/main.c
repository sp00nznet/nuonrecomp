/* mperecomp - NUON (VM Labs MPE) static-recompiler driver.
 *
 * Subcommands:
 *   info    <disc.iso | NUON.CD | nuon.run | app.cof>   describe the executable
 *   extract <disc.iso | NUON.CD | nuon.run> <out.cof>    write the bare MPE COFF
 *   dis     <file> [addr] [bytes] [--each]              disassemble, in the SDK
 *                                                       disassembler's layout;
 *                                                       --each: the packet at every
 *                                                       halfword (conformance corpus)
 *
 * The C emitter (emit) follows; see ROADMAP.md.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "image.h"
#include "mpe_decode.h"
#include "flow.h"
#include "emit.h"

#define MPE_EMIT_FILES 16      /* nuon_recomp() in CMakeLists.txt lists the same count */

static uint8_t *read_range(FILE *f, uint64_t off, size_t n) {
    uint8_t *b = malloc(n ? n : 1);
    if (b && (_fseeki64(f, (long long)off, SEEK_SET) || fread(b, 1, n, f) != n)) { free(b); b = NULL; }
    return b;
}

/* Load the executable from any supported container: ISO -> NUON/NUON.RUN,
 * NUONROM-DISK -> nuon.run entry, else the file itself. */
static uint8_t *load_exe(const char *path, size_t *len, const char **from) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    uint64_t off = 0; uint32_t sz32;
    uint8_t *buf = NULL;
    if (iso_find(f, "NUON/NUON.RUN", &off, &sz32) == 0) {
        *from = "ISO9660 NUON/NUON.RUN"; *len = sz32;
        buf = read_range(f, off, sz32);
    } else {
        _fseeki64(f, 0, SEEK_END);
        long long n = _ftelli64(f);
        buf = read_range(f, 0, (size_t)n);
        *len = (size_t)n; *from = "file";
        uint32_t o, s;
        if (buf && nuoncd_find(buf, *len, "nuon.run", &o, &s) == 0) {
            memmove(buf, buf + o, s); *len = s; *from = "NUONROM-DISK nuon.run";
        }
    }
    fclose(f);
    return buf;
}

static int usage(void) {
    fprintf(stderr, "usage: mperecomp info <disc.iso|NUON.CD|nuon.run|app.cof>\n"
                    "       mperecomp extract <disc.iso|NUON.CD|nuon.run> <out.cof>\n"
                    "       mperecomp dis <file> [addr] [bytes] [--each]\n"
                    "       mperecomp funcs <file> [--list]\n"
                    "       mperecomp emit <file> <outdir>\n");
    return 2;
}

int main(int argc, char **argv) {
    if (argc < 3) return usage();
    size_t len; const char *from;
    uint8_t *buf = load_exe(argv[2], &len, &from);
    if (!buf) { fprintf(stderr, "mperecomp: cannot read %s\n", argv[2]); return 1; }
    nuon_image_t img; char err[128];
    if (nuon_parse(buf, len, &img, err, sizeof err)) { fprintf(stderr, "mperecomp: %s: %s\n", argv[2], err); return 1; }

    if (strcmp(argv[1], "info") == 0) {
        printf("source      : %s\n", from);
        printf("wrapper     : %s", img.wrapped ? "Bles (retail, signed)" : "none");
        if (img.wrapped) printf(", %u bytes", img.wrap_size);
        printf("\nCOFF        : %zu bytes, flags 0x%04x\nentry       : 0x%08x\n", img.coff_size, img.flags, img.entry);
        printf("sections    :\n");
        for (int i = 0; i < img.nsects; i++)
            printf("  %-8s vaddr 0x%08x size 0x%08x%s\n", img.sect[i].name, img.sect[i].vaddr,
                   img.sect[i].size, img.sect[i].file_off ? "" : " (no file data)");
        return 0;
    }
    if (strcmp(argv[1], "extract") == 0 && argc >= 4) {
        FILE *o = fopen(argv[3], "wb");
        if (!o || fwrite(img.coff, 1, img.coff_size, o) != img.coff_size) { fprintf(stderr, "mperecomp: cannot write %s\n", argv[3]); return 1; }
        fclose(o);
        printf("wrote %s (%zu bytes, entry 0x%08x)\n", argv[3], img.coff_size, img.entry);
        return 0;
    }
    if (strcmp(argv[1], "funcs") == 0) {
        mpe_flow_t f;
        mpe_flow(&img, img.entry, &f);
        if (argc >= 4 && strcmp(argv[3], "--list") == 0)
            for (int i = 0; i < f.nfuncs; i++) printf("%08x\n", f.funcs[i]);
        printf("%d functions, %u of %u bytes reached as code (%.1f%%), %d unresolved indirect, %d calls outside the image\n",
               f.nfuncs, f.code_bytes, f.sect_bytes, 100.0 * f.code_bytes / (f.sect_bytes ? f.sect_bytes : 1), f.indirect, f.outside);
        mpe_flow_free(&f);
        return 0;
    }
    if (strcmp(argv[1], "emit") == 0 && argc >= 4) {
        mpe_flow_t f;
        mpe_flow(&img, img.entry, &f);
        int r = mpe_emit(&img, &f, argv[3], MPE_EMIT_FILES);
        mpe_flow_free(&f);
        return r ? 1 : 0;
    }
    if (strcmp(argv[1], "dis") == 0) {
        uint32_t addr = argc >= 4 ? (uint32_t)strtoul(argv[3], NULL, 0) : img.entry;
        uint32_t want = argc >= 5 ? (uint32_t)strtoul(argv[4], NULL, 0) : 0x100;
        const coff_sect_t *sec = NULL;
        for (int i = 0; i < img.nsects; i++)
            if (img.sect[i].file_off && addr >= img.sect[i].vaddr && addr - img.sect[i].vaddr < img.sect[i].size) sec = &img.sect[i];
        if (!sec) { fprintf(stderr, "mperecomp: 0x%08x is not in a section with data\n", addr); return 1; }
        const uint8_t *base = img.coff + sec->file_off;
        uint32_t end = sec->vaddr + sec->size, stop = addr + want < end ? addr + want : end;
        int start_of_packet = 1, each = argc >= 6 && strcmp(argv[5], "--each") == 0;
        uint32_t pkt = addr;
        char text[128];
        if (each) {                 /* one packet from every halfword */
            for (uint32_t a = addr; a < stop; a += 2) {
                uint32_t at = a;
                do {
                    mpe_insn_t in;
                    if (mpe_decode(base + (at - sec->vaddr), end - at, at, a, &in)) {
                        if (at == a) printf("%08x\t.dc.w\n", a);   /* else: the SDK just ends the packet */
                        break;
                    }
                    mpe_format(&in, text, sizeof text);
                    if (getenv("MPE_DEBUG")) printf("; form %d end %d\n", (int)(in.form - mpe_forms), in.ends);
                    if (at == a) printf("%08x\t%s\n", a, text); else printf("\t%s\n", text);
                    at += in.len;
                    if (in.ends) break;
                } while (at < end && at - a < 32);
            }
            return 0;
        }
        while (addr < stop) {
            mpe_insn_t in;
            if (start_of_packet) pkt = addr;
            if (mpe_decode(base + (addr - sec->vaddr), end - addr, addr, pkt, &in)) {
                printf("%08x\t.dc.w $%02x%02x\n", addr, base[addr - sec->vaddr], base[addr - sec->vaddr + 1]);
                addr += 2; start_of_packet = 1;
                continue;
            }
            mpe_format(&in, text, sizeof text);
            if (getenv("MPE_DEBUG")) printf("; form %d end %d\n", (int)(in.form - mpe_forms), in.ends);
            if (start_of_packet) printf("%08x\t%s\n", addr, text); else printf("\t%s\n", text);
            addr += in.len;
            start_of_packet = in.ends;
        }
        return 0;
    }
    return usage();
}
