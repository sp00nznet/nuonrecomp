/* test_decode - the MPE decoder on encodings measured with the SDK's
 * assembler (llama) and disassembler (vmdisasm) as black boxes. No game data. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "flow.h"
#include "emit.h"
#include <stdlib.h>
#include "mpe_decode.h"

static int fails;

static void check(const char *hex, const char *want, int want_len, int want_ends) {
    uint8_t b[8];
    size_t n = strlen(hex) / 2;
    for (size_t i = 0; i < n; i++) sscanf(hex + 2 * i, "%2hhx", &b[i]);
    mpe_insn_t in;
    char text[128] = "(no decode)";
    int ok = mpe_decode(b, n, 0x80010000, 0x80010000, &in) == 0;
    if (ok) mpe_format(&in, text, sizeof text);
    if (!ok || strcmp(text, want) || in.len != want_len || in.ends != want_ends) {
        printf("FAIL %s: got \"%s\" len %d ends %d, want \"%s\" len %d ends %d\n",
               hex, text, ok ? in.len : 0, ok ? in.ends : 0, want, want_len, want_ends);
        fails++;
    }
}

/* Assembled by the SDK's llama at vaddr 0:
 *   mv_s #$40,r2 / jsr (r2),nop / cmp #0,r0 / bra ne,skip,nop / rts nop
 *   skip: rts nop   ...nops...   $40: ld_s $20100c00,r1 / rts nop
 * Discovery must resolve the call through r2 and follow the branch. */
static void check_flow(void) {
    static uint8_t code[4 + 0x46];
    const uint8_t prog[] = {0x94,0x40,0xb6,0x02, 0x92,0x22,0xbf,0x00, 0x20,0x00,
                            0x90,0x03,0xb8,0x00, 0xf2,0x31, 0xf2,0x31};
    for (int i = 4; i < (int)sizeof code; i += 2) code[i] = 0x81;     /* nop, ends */
    memcpy(code + 4, prog, sizeof prog);
    memcpy(code + 4 + 0x40, "\x94\x01\xb2\x58\xf2\x31", 6);
    nuon_image_t img = {0};
    img.nsects = 1; img.coff = code; img.coff_size = sizeof code; img.entry = 0;
    img.sect[0].vaddr = 0; img.sect[0].size = 0x46; img.sect[0].file_off = 4; img.sect[0].flags = 0x20;
    mpe_flow_t f;
    mpe_flow(&img, 0, &f);
    if (f.nfuncs != 2 || f.funcs[0] != 0 || f.funcs[1] != 0x40 || f.code_bytes != 24 || f.indirect) {
        printf("FAIL flow: %d funcs, %u code bytes, %d indirect\n", f.nfuncs, f.code_bytes, f.indirect);
        fails++;
    }
    /* the emitter dispatches the register call and turns the branch into a goto */
    char *buf = NULL; long n = 0;
    FILE *c = NULL;
    if (mpe_emit(&(mpe_unit_in_t){"program", "", img, f}, 1, ".", 1) == 0 && (c = fopen("code_000.c", "rb"))) {
        fseek(c, 0, SEEK_END); n = ftell(c); fseek(c, 0, SEEK_SET);
        buf = calloc(n + 1, 1);
        if (fread(buf, 1, n, c) != (size_t)n) n = 0;
        fclose(c);
    }
    if (!buf || !strstr(buf, "mpe_call(m, t_);") || !strstr(buf, "if (MPE_COND_ne(o))") || !strstr(buf, "goto L_00000010;") ||
        !strstr(buf, "op_ld_s_kr(m, o, 0x20100c00u, 1);")) {
        printf("FAIL emit: generated code is missing the call, condition, branch or local address\n");
        fails++;
    }
    free(buf);
    mpe_flow_free(&f);
}

int main(void) {
    check_flow();
    check("9400b28a", "ld_s odmactl,r0", 4, 1);         /* control-register field */
    check("9400b288", "ld_s r16,r0", 4, 1);             /* same field reaching the register file */
    check("0000", "add r0,r0", 2, 1);                   /* 16-bit ALU: always ends */
    check("0022", "add r1,r2", 2, 1);
    check("40c5", "mul r5,r6", 2, 0);                   /* 0x4000 group: bit 15 = end */
    check("c083", "mul r3,r4", 2, 1);
    check("4801", "ld_s (r0),r1", 2, 0);
    check("8100", "nop", 2, 1);                         /* nop: bit 8 = end */
    check("8000", "nop", 2, 0);
    check("9a01b000", "add r16,r1,r0", 4, 1);           /* 32-bit: 2nd halfword 0xB... ends */
    check("9a01a000", "add r16,r1,r0", 4, 0);
    check("9780b28f", "ld_s commctl,r0", 4, 1);
    check("8800040220a0", "cmp #$00008045,r0", 6, 1);   /* 32-bit prefix + 16-bit ALU */
    check("7403", "addr r0,rx\n\tdec rc0\n\tdec rc1", 2, 0);   /* RCU decrement flags */
    if (fails) { printf("test_decode: %d failures\n", fails); return 1; }
    printf("test_decode: all checks passed\n");
    return 0;
}
