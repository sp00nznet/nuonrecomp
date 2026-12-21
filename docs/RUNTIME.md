# Emitter and runtime

`mperecomp emit <program.cof> <outdir>` writes C for every function that
`mperecomp funcs` finds. `nuon_recomp(<target> <program.cof>)` in CMake runs
it at build time and links the result with `runtime/`. The generated C stays
in the build tree and is never committed.

## How a packet becomes C

- **Parallel reads.** Every instruction in a packet reads the registers as
  they were when the packet started. The emitter snapshots the register
  state (`MPE_SNAP`) and ops write the live state. A packet with only one
  instruction skips the copy (`MPE_SNAP1`).
- **Delay slots.** A taken `bra`/`jmp`/`jsr`/`rts` runs the next two packets
  first. The emitter copies them inline in front of the transfer, dropping
  any ECU instruction in them, because the hardware ignores those. On the
  untaken path they run as ordinary packets. The `,nop` forms have no slots.
- **Control flow.** Each function walks its own branches, so every branch is
  a local `goto`. A tail that two functions share is emitted in both. A call
  is a direct C call when the target is a known function; otherwise it goes
  through `mpe_call`, which searches the function table. Calls outside the
  program go to `mpe_bios`.
- **Instructions.** Each one becomes `op_<mnemonic>_<operand kinds>(m, o, ...)`,
  implemented in `runtime/mpe_ops.h` from the architecture manual's
  per-instruction tables (results and z/n/c/v/mv flags). A shape the runtime
  lacks compiles to a trap that fires only if that code runs. `shapes.txt`
  in the output lists every emitted shape and its count.

## Memory

| Range | What |
|---|---|
| `$2000_0000`-`$204F_FFFF` | MPE local memory |
| `$2050_0000`-`$2050_7FFF` | control registers: `cc`, `rz`, `rc0/1`, `rx..rv`, `sp`, `acshift`, `svshift` are register state, the rest plain storage |
| `$4000_0000`.. | main bus RAM (16 MB) |
| `$8000_0000`.. | system RAM (16 MB) |

## Not yet

- BIOS: calls into `$8000_0000`.. are logged and return.
- Other MPEs, comm bus, DMA, video, audio, interrupts.
- Load and multiply latency: results land at once. The manual's packing
  rules forbid code that could tell the difference.
