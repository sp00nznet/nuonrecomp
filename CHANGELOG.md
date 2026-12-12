# Changelog

## [Unreleased]

### Added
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

### Fixed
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
