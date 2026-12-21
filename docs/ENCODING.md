# MPE instruction encoding (measured)

The NUON architecture manual describes what each instruction does, not how it
is encoded. We measure the encoding with the public SDK's own tools run as
black boxes, and generate the decoder's table from those measurements:

- `vmdisasm.exe` (disassembler): we write chosen bit patterns into a COFF and
  read back what it prints.
- `llama.exe` (assembler): we assemble known instructions and packets and read
  the bytes from its listing.

No SDK source or headers are read or used. The generated table
(`tools/mperecomp/mpe_forms.inc`) holds only opcode masks, field bit positions
and value maps; it contains nothing from any game.

## Pipeline

```
seeds ──► explore.py ──► forms.json ──► gen_tables.py ──► mpe_forms.inc
  ▲        (flip every bit of each        (field maps,        │
  │         seed, follow new shapes)       PC-relative test)  ▼
  └──────────── score.py --seeds ◄────── mperecomp dis --each vs vmdisasm
```

1. **Seeds**: `oracle.py asm` assembles one example of every instruction
   shape, plus one encoding per shape from the full 16-bit sweep.
2. **explore.py** flips every bit of each seed. A bit whose flip keeps the
   printed shape (mnemonic plus operand kinds, with names and numbers as holes)
   is an operand bit, and otherwise an opcode bit. New shapes found this way
   are explored too. A form is keyed by shape, length and head byte.
3. **gen_tables.py** assigns each operand bit to the operand it changes, then
   maps fields to values: fields up to 10 bits are enumerated in full, and
   wider ones are fitted as linear maps (sign extension and scaling are linear
   mod 2^32) and checked on 32 random values. Moving the probe in memory tells
   which operands are PC-relative. Identical layouts are merged.
4. **score.py** is the conformance harness: it decodes the packet starting at
   *every halfword* of a title's code sections with both tools and counts
   exact matches. Misses become seeds for the next round.

Lengths are measured with marker halfwords: `0xC000|i` decodes as
`mul ri,r0`, which ends its packet, so the first marker printed after the
instruction gives its length. The length is the *shortest* prefix of a probe
that decodes with the marker straight after it. A longer probe can hold
several instructions, and a prefix instruction can swallow a marker whole.

## Packets

An MPE executes *packets* of 1-5 instructions, one per unit (ECU, MEM, RCU,
ALU, MUL), from 16 to 128 bits. Instructions are halfword aligned and
big-endian. Branch targets are relative to the address of the **packet**, not
of the instruction (both the manual and the oracle say so).

## Lengths and packet end

| Head | Length | Closes its packet |
|---|---|---|
| `0x0000-0x3FFF` | 16 | always (ALU short forms come last) |
| `0x4000-0x7FFF` | 16 | never |
| `0xC000-0xFFFF` | 16 | always (same forms as `0x4000-0x7FFF`; bit 15 is the flag) |
| `0x8000-0x83FF` | 16 | bit 8 (`nop`, `breakpoint`) |
| `0x84xx-0x87xx` | - | invalid |
| `0x88xx-0x8Fxx` | 32-bit prefix + next instruction | decided by the instruction after the prefix |
| `0x90xx-0x9Fxx` | 32 | when the second halfword's top nibble is `0xB` |
| `0xA000-0xBFFF` | - | only valid as a second halfword |

The `0x88`-`0x8F` prefix extends the immediate of the instruction that follows
it into a full 32-bit value (`mv_s #$8029bf94,r31` is `8c01 4dfc dff4`).

## RCU decrement flags

`dec rc0` and `dec rc1` are not instructions of their own. Any RCU instruction
(head `0x74`-`0x7B`, ignoring bit 15, alone or after a prefix) carries them as
flags: bit 1 is `dec rc0` and bit 0 is `dec rc1`. The SDK prints them as extra
lines after the instruction, and so do we.

## Control-register operands

`ld_s`/`st_s`/`ld_sv`/... take a 13-bit control-register address (bits 0-7
and 21-25 of the 32-bit form). It prints as a name (`odmactl`, `inten1`),
as `??register`, or, where the address reaches the register file, as `rN`
or `vN`. The generator treats a bare `rN`/`vN` operand as a name when
grouping forms, so all of those values stay in one enumerated field.

## Known gaps

- The SDK sometimes prints a `dec rcN` line without its leading tab. score.py
  accepts both.

Current scores are in the README.
