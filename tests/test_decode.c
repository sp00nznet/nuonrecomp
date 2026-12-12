/* test_decode - the MPE decoder on encodings measured with the SDK's
 * assembler (llama) and disassembler (vmdisasm) as black boxes. No game data. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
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

int main(void) {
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
