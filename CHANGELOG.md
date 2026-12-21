# Changelog

All notable changes to this project are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/).

## [Unreleased]

## [0.2.0] - 2026-12-20

### Added
- Release documents: NOTICE, CONTRIBUTING, CONTRIBUTORS; a games table,
  a hero GIF and screenshots in the README; a documentation index.
- Overlay sections become units on their own: a COFF code section linked
  to run somewhere other than where it is stored (`vaddr != paddr`) is MPE
  code the program copies out, so no `BLOBS` line is needed for it
  (Tempest 3000 has 23).
- A unit-wide fallback for helper units: a jump into the middle of another
  function runs `f_<unit>_any`, the whole unit in one function entered
  through a `switch`.
- `jmp (rN)` to one of the function's own labels (a switch through a table
  loaded at run time) stays in the function.
- MiniBIOS jump table below MPE 0's `intvec1` (`MINIcommrecv`,
  `MINIcommrecvquery`, `MINIcommsend`); comminfo `$80`-`$ff` stays with the
  MiniBIOS while user code runs on MPE 0.
- `BiosGetInfo`. `cmpwc`; `mul_sv`/`mul_p` with a scalar, control-register
  or vector multiplier and the `svshift` forms; `add_sv`/`sub_sv` with three
  operands; `sub_p`; `st_pz (rN)`; shifts and rotates by a register in
  `and`/`or`/`eor`/`ftst`/`bits`; `cmp #n,>>#m`; scalar and small-vector
  loads and stores through `(xy)`/`(uv)`.
- Space Invaders XL forms: `modulo rN`, a bare `dec`, `cmp rN,>>#n`,
  `mul_p` with a vector multiplier, `or`/`eor` with a register rotate.
- `mperecomp info` prints each section's paddr and flags. Traps always print
  the calls in progress, the loads and (with `MPE_TRACK_PC`) the last PC.
- `MPE_RECORD=dir` (with `MPE_RECORD_FROM`/`_TO`) writes every frame as a
  bitmap, for clips.
- `MPE_TRACK_PC`: build with it and unmapped accesses name the packet.
- Controller input: slot 1 of the BIOS controller array from the keyboard,
  or scripted per field with `MPE_PAD`.
- `--blobtab name:table:count:vaddr` (CMake `BLOBTABS`): one unit per entry
  of a (src, size) table in the program. Units are no longer capped at 33.
- `sub Si,>>#n,Sk`.
- `mperecomp dis`: table-driven MPE decoder (all instruction lengths, packet
  boundaries, 32-bit immediate prefix, RCU `dec` flags, packet-relative
  branches), printing in the SDK disassembler's layout.
- `tools/oracle`: `asm` (SDK assembler as oracle), `explore.py` (bit-flip
  form measurement), `gen_tables.py` (field inference, C table), `score.py`
  (conformance harness over every halfword of a title's code).
- `test_decode` unit test.
- `mperecomp funcs`: function discovery (control flow from the entry and
  from `ld_s rz` prologues, delay slots, `jsr (rN)` resolved through `mv_s`
  constants).

- `mperecomp emit` and `runtime/`: MPE code to C (packet snapshots for
  parallel reads, delay slots copied inline, local gotos, direct calls) and a
  runtime with memory, control registers, dispatch and 80 instruction
  shapes. CMake `nuon_recomp()` recompiles a program at build time.

- BIOS at a high level (`runtime/mpe_bios.c`): all 151 jump-table entries
  named, handlers for controller, timer, video query, memory, DMA and media
  calls, and three Presentation Engine polls. `MPE_TRACE=1` logs calls.
- The runner takes a disc image and reads `NUON/NUON.RUN` and the files
  `MediaOpen` names from it.
- `mperecomp funcs` finds entry points through jump tables (runs of code
  pointers next to walked code). Ballistic: 965 functions.
- `emit` decodes the 32-bit `ld_s`/`st_s` address field itself; the
  disassembler prints `??register` for local addresses it has no name for.

- All four MPEs. Code a game loads into another MPE (`MPELoad`, DMA) is
  recompiled as its own unit: `nuon_recomp(target cof BLOBS
  name:src:size:vaddr:entry ...)`. Each MPE runs on a host thread; calls go
  to the unit last loaded over the address, so overlays sharing an address
  work. A missing unit prints the `BLOBS` line to add.
- Comm bus (send, receive, `comminfo`, the level-triggered receive
  interrupt), interrupts (`intsrc`/`inten1`/`intctl`, level 1 and 2, `rti`),
  linear and pixel DMA between MPEs and SDRAM.
- BIOS: `MPEAlloc`/`MPELoad`/`MPERun`/`MPEStop`, register access, comm bus
  calls, `IntSetVector`/`IntGetVector` with a 60 Hz video and 200 Hz timer
  interrupt, a real `VidSync`, `DMABiLinear`, and the MiniBIOS packets on
  MPE 0 that load code (`$c0`) and answer `$af`.
- Video output (`runtime/mpe_video.c`): the main channel's bitmap in a
  window, `MPE_HEADLESS=1`, and `MPE_SHOT=f.bmp MPE_SHOT_AT=n` to write a
  frame.
- Pixel loads and stores (`runtime/mpe_pixel.h`), `dotp`, `mul_p`, small
  vector ops, `push`/`pop` of vectors, `range`, `addr Rn`, `ld_w` absolute.
- Discovery: callbacks passed to the BIOS, `switch` jump tables, and code
  after a `jsr` whose delay slot holds a branch.

### Fixed
- Zero fill between functions (it decodes as `add r0,r0`) is padding: the
  function that follows starts after it, so a handler reached only through
  a pointer is found at its real entry (Space Invaders XL's comm handler).
- Sections load at their paddr (where an overlay is stored), not their vaddr.
- A load into the middle of an earlier one keeps that one's tail; only
  instruction-RAM loads are tracked, so data loads no longer evict code.
- A call into an address another unit overlays dispatches at run time, and a
  resident's entry points seed overlays that carry the same code there.
- A return through several levels (a handler that pops its dispatcher's
  `rz`) unwinds to that caller instead of calling the address.
- Code after a function's last `rts` that only a pointer reaches is found.
- DMA to another MPE starts that MPE's memory on first use.
- One register snapshot per generated function: a copy per packet block let
  MSVC frames grow past the stack.
- Display colour: black is Y = 0 (no studio offset) and 16-bit pixels
  expand to the centre of each step. Ballistic's frames had a green cast;
  they now match its RGB render target.
- Absolute `ld_w` addresses and the 8-byte `st_s #imm,addr` form, both of
  which the disassembler prints as `??register`, are decoded from the
  instruction bits (layouts measured with llama).
- Pixel loads sign-extend chroma only when chnorm is set (arch.pdf, pixel
  data types); before, red and blue above half went negative and Ballistic's
  balls were all green.
- 4-bit (type 1) pixel loads read the low nibble for odd pixels.
- Pixel DMA writes of types 5 and 6 honour the ZZZ Z compare.
- Hex shift operands such as `>>#$0e` (used by `dotp`) were parsed as decimal 0, which overflowed Ballistic's colour pass.
- A branch in the delay slots of a taken `jsr` ended the walk; a taken
  branch ignores branches in its slots (arch.pdf), so the return point is
  now walked.
- Small-vector shifts: the disassembler prints `>>#16/24/32/30` as
  `#0/8/16/14`.
- Signed chroma loaded from a pixel was not sign-extended.
- `asl #n` shifted the wrong way: the disassembler prints the shift count
  negated (`asl #4` prints as `asl #$fffffffc`).
- `mpe_host` accepted any request longer than a region (unsigned underflow).
- Control-register operands: fields that print a name, `??register`, `rN`
  or `vN` are now one enumerated field. Tempest 3000 decodes at 100%.
- `score.py` scores each section from its own file; overlays sharing an
  address were being compared against the wrong bytes.

## [0.1.0] - 2026-12-12

### Added
- `mperecomp info` / `extract`: ISO9660, NUONROM-DISK, Bles-wrapped and bare
  MPE COFF executables.
- `tools/oracle`: black-box encoding probe against the SDK's `vmdisasm`, with
  a full 16-bit leading-halfword sweep.
- `test_image`: container fixtures built in memory, no game data.
- docs: FORMATS.md, ENCODING.md.
