# nuonrecomp

**A static-recompilation toolkit for NUON games (VM Labs, 2000-2002).**

NUON is a DVD-player-with-a-game-console-inside: one chip with four VLIW
*Media Processing Elements* (MPEs), each issuing packets of up to five
instructions per clock. Eight retail games shipped. `nuonrecomp` aims to turn
their MPE code into native C the way [lynxrecomp](https://github.com/sp00nznet/lynxrecomp),
[snesrecomp](https://github.com/sp00nznet/snesrecomp), [ps3recomp](https://github.com/sp00nznet/ps3recomp)
and [xboxrecomp](https://github.com/sp00nznet/xboxrecomp) do for theirs, and
follows their shared house style: one toolkit repo, one repo per game that
pulls the toolkit in as a submodule.

- [`ballistic-nuon-recomp`](https://github.com/sp00nznet/ballistic-nuon-recomp)
  — *Ballistic* (2000), the first title.

> **No game data here, and no generated code.** Discs, `nuon.run` files and
> anything recompiled from them stay on your machine in gitignored folders.
> Bring your own disc image.

## Status

**v0.1.0, pre-alpha.** What works today:

- **Containers.** `mperecomp` reads the executable straight out of a retail
  disc image (ISO9660 `NUON/NUON.RUN`), a homebrew `NUON.CD`, a bare
  `nuon.run` or a `.cof`; strips the retail "Bles" signature wrapper (the
  program inside is not encrypted); lists the MPE COFF sections; writes the
  bare COFF. ([docs/FORMATS.md](docs/FORMATS.md))
- **Encoding oracle.** `tools/oracle` measures the MPE instruction encoding by
  feeding chosen bit patterns to the SDK's own disassembler as a black box. The
  first sweep of all 65,536 leading halfwords is in
  [docs/ENCODING.md](docs/ENCODING.md).

Not yet: our own MPE decoder, the C emitter, the runtime (four MPEs, comm bus,
DMA, video/audio, BIOS calls). See [ROADMAP.md](ROADMAP.md).

| Title | `info` / `extract` | Decode | Recompile | Runs |
|---|---|---|---|---|
| Ballistic | yes | - | - | - |
| Tempest 3000 | yes (66 sections) | - | - | - |
| Homebrew `NUON.CD` (Breakout) | yes | - | - | - |

Conformance: `test_image` 1/1 passing (container fixtures). The decoder
harness (our decode vs the oracle over the full halfword space and each
title's code) lands with the decoder.

## Getting Started

The toolkit is used from a game repo; for a one-click install start at
[ballistic-nuon-recomp](https://github.com/sp00nznet/ballistic-nuon-recomp)'s
`Setup.cmd`. To build the toolkit by itself:

1. Install CMake 3.16+ and a C11 compiler (Visual Studio 2022 Build Tools,
   clang or gcc). Ninja is optional.
2. ```
   git clone https://github.com/sp00nznet/nuonrecomp
   cd nuonrecomp
   cmake -S . -B build
   cmake --build build --config Release
   ctest --test-dir build -C Release
   ```
   Expected: `100% tests passed, 0 tests failed out of 1`.
3. Point it at your own disc image:
   ```
   build/mperecomp info "Ballistic (USA, Europe).iso"
   ```
   ```
   source      : ISO9660 NUON/NUON.RUN
   wrapper     : Bles (retail, signed), 1136 bytes
   COFF        : 3561394 bytes, flags 0x4006
   entry       : 0x80010000
   sections    :
     sysram   vaddr 0x80010000 size 0x00365660
     comm     vaddr 0x80000000 size 0x00000000 (no file data)
   ```

## Usage

```
mperecomp info    <disc.iso | NUON.CD | nuon.run | app.cof>
mperecomp extract <disc.iso | NUON.CD | nuon.run> work/app.cof
```

The oracle needs the public NUON SDK2 (not included; `vmlabs/bin` holds
`vmdisasm.exe`):

```
set NUON_SDK=C:\path\to\vmlabs\bin
py -I tools/oracle/oracle.py dis 9780b28f8100
py -I tools/oracle/oracle.py sweep16 work/sweep16.json
```

## Building from source

See Getting Started step 2. A game repo builds this via `add_subdirectory`.

## License

MIT, see [LICENSE](LICENSE). Formats and encodings were measured from disc
images and from SDK tools run as black boxes; no SDK source, headers or
copyleft emulator code were used.
