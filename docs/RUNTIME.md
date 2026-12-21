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

## MPEs, comm bus, interrupts

The program runs on MPE 3. Code it loads into another MPE is recompiled
ahead of time as its own unit, named on the CMake line:

    nuon_recomp(ballistic ballistic.cof BLOBS
        mpe1:80364360:424:20300000:203003b0     # name:src:size:vaddr:entry, hex
        ov6:80365cb8:4a4:20300400:20300400 ...
        BLOBTABS rast:8029a288:300:20300da8)    # name:table:count:vaddr, hex

`src` is where the bytes sit in the program, `vaddr` where they run. Every
load (`MPELoad`, linear DMA) is recorded per MPE; a call goes to the unit
whose bytes were loaded last over the target, so overlays that share an
address each get their own code. If no unit matches, the runner stops and
prints the `BLOBS` entry to add. A target one unit calls in another (an
overlay calling the resident loop) becomes a function of the unit that
holds it; overlays at the same address never seed each other.
`BLOBTABS` reads a table of `count` (src, size) pairs from the program and
makes one unit per distinct `src`, all loaded and entered at `vaddr`
(Ballistic keeps 170 rasteriser variants that way).
A COFF code section whose `vaddr` differs from its `paddr` is such a blob
already: the section is stored at `paddr` and the program copies it out, so
each becomes a unit without a `BLOBS` line. Where units overlap at different
addresses (a resident whose tail is overlay space), a call into the shared
part dispatches at run time, and the resident's entries seed each overlay
that holds the same bytes there. A jump into the middle of a helper unit's
function, which C cannot enter, runs `f_<unit>_any`: the whole unit as one
function behind a `switch`.

Each MPE is a host thread. A shadow return stack (`MPE_ENTER`/`MPE_LEAVE`)
lets `rts` and `jmp` return through C; any other jump goes to a trampoline.
Interrupts are taken at loop back-edges (`MPE_POLL`): the comm receive
interrupt is level-triggered off the full buffer, as on hardware. On MPE 3
the BIOS owns interrupts: a clock thread raises video (60 Hz) and timer 0
(200 Hz), and handlers set with `IntSetVector` run from there, comm
handlers getting `(id, comminfo, 0, 0, p0..p3)`. Packets to MPE 0 while no
code runs there go to a small MiniBIOS: `$c0` copies code or data into MPE
0, `$af` is answered. User code on MPE 0 finds the MiniBIOS jump table
below its `intvec1` (`MINIcommrecv` at -8, `-query` at -12, `-send` at -16);
packets with comminfo `$80`-`$ff` stay with the MiniBIOS.

## DMA and video

DMA runs at once. Pixel DMA (flags, base, X, Y, MPE address) stores a
bitmap in SDRAM row by row, XSIZE*8 pixels a row; only DMA and the video
output read bitmaps, so the hardware's own layout does not matter. Types
2, 3, 4, 5, 6 and 8 (32-bit in the MPE, 16-bit in SDRAM) are done; with
ZZZ = 7 (pixel only) the MPE side holds the pixels alone. `VidConfig`,
`VidSetup` and `VidChangeBase` name the bitmap the window shows.

| Variable | Effect |
|---|---|
| `MPE_HEADLESS=1` | no window |
| `MPE_SHOT=f.bmp`, `MPE_SHOT_AT=n` | write the frame at field n (default 600) |
| `MPE_RECORD=dir`, `MPE_RECORD_FROM=n`, `MPE_RECORD_TO=n` | every frame in that field range as `dir/NNNNNN.bmp` |
| `MPE_PAD=600:2000,630:0` | from field 600 hold buttons `2000` (hex), from 630 none |
| `MPE_TRACE=1` | log BIOS calls |
| `MPE_DEBUG=1` | other MPEs' calls, where MPE 3 is every 2 s, state at a trap |

## Input

`ControllerInitialize` returns the BIOS controller array (bios.pdf 11.2, 16
bytes a slot); each field the runtime fills slot 1: status set, buttons from
the keyboard while the window has focus, or from `MPE_PAD`.

| Key | Button |
|---|---|
| Enter, Space | Start |
| X, Z | A, B |
| arrows | d-pad |
| W A S D | C up, left, down, right |
| Q, E | L, R shoulder |
| Esc | Nuon |

Button bits (`MPE_PAD`): A 4000, B 0008, Start 2000, Nuon 1000, d-pad right
0100, up 0200, left 0400, down 0800, C right 0001, up 0002, left 0004, down
8000, R 0010, L 0020.

## Not yet

- Tempest 3000 runs its intro and attract mode, but the frame is covered in
  green stripes (a display or pixel-format mismatch).
- Space Invaders XL's menu drops a letter or two per frame ("OPTIO S");
  the in-game font is fine.
- Ballistic draws copies of a glass-sphere sprite, in one horizontal band,
  that are never erased (also over the How to Play panel).
- Audio (the MiniBIOS audio code is loaded, not run), chained and backward pixel DMA, the OSD channel.
- Load and multiply latency: results land at once. The manual's packing
  rules forbid code that could tell the difference.
