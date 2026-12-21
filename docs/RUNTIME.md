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
  a local `goto`. A `jmp` to an address that is not a function start is
  taken as a return through a saved `rz` (`ld_s rz,r8` .. `jmp (r8)`). A tail that two functions share is emitted in both. A call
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

## BIOS

A program calls the BIOS through a jump table at `$8000_0000`, 8 bytes an
entry, arguments in `r0`.., result in `r0`. The entry offsets come from the
symbol table of the SDK's `librombios.a` (read with `vmnm`, written into
`runtime/mpe_bios.c` by hand). `mpe_bios` runs a high-level handler where one
exists; any other entry is logged once by name with its arguments and
returns 0. `MPE_TRACE=1` logs every handled call and its result.

| Call | What the handler does |
|---|---|
| `ControllerInitialize` | returns a controller block in system RAM |
| `TimeElapsed`, `VidSync` | count fields |
| `VidQueryConfig`, `VidConfig` | report 720x480, accept the config |
| `MemAlloc`, `MemLocalScratch` | bump allocator; 4 KB scratch in dtram |
| `DMALinear` | copies between main bus and local memory |
| `MediaOpen/Read/Close` | open a file in the disc's `NUON` directory; block numbers count from its start |
| `$8000_8148`, `$8000_8cc0`, `$8000_8ca0` | Presentation Engine polls: "ready", "movie done", "player stopped". Not in the public SDK; inferred from Ballistic's calls. With no MPEG decoder the intro movie ends at once. |

The program runner takes the disc image or a bare `.cof`:
`ballistic "Ballistic (USA, Europe).iso"` finds `NUON/NUON.RUN`, recompiled
at build time from the same file, and keeps the image open for `MediaRead`.

## Not yet

- Other MPEs: `MPELoad`/`MPERun` start a helper program on MPE 1, which
  Ballistic then waits on over the comm bus.
- Comm bus, `DMABiLinear`, video output, audio, interrupts.
- Load and multiply latency: results land at once. The manual's packing
  rules forbid code that could tell the difference.
