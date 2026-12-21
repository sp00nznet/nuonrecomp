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

## [0.1.0] - 2026-12-12

### Added
- `mperecomp info` / `extract`: ISO9660, NUONROM-DISK, Bles-wrapped and bare
  MPE COFF executables.
- `tools/oracle`: black-box encoding probe against the SDK's `vmdisasm`, with
  a full 16-bit leading-halfword sweep.
- `test_image`: container fixtures built in memory, no game data.
- docs: FORMATS.md, ENCODING.md.
