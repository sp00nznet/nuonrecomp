# NUON executable formats

Everything here was measured from disc images and from the public SDK2 tools
(`coffdump`, `vmnm`, `vmdisasm`) run as black boxes. No SDK source or headers
were read or used. All multi-byte fields are big-endian unless noted.

## Where the executable lives

| Medium | Path | Notes |
|---|---|---|
| Retail DVD (ISO9660) | `NUON/NUON.RUN` | Next to `nuon.dat` (game data) and `nuon.n16` |
| Homebrew CD (`NUON.CD`) | `nuon.run` entry in a NUONROM-DISK | Often a loader; the app is a second entry such as `cd_app.cof` |

`mperecomp info|extract` accept any of these, plus a bare `nuon.run` or `.cof`.

## Retail "Bles" wrapper

| Offset | Size | Field |
|---|---|---|
| 0x00 | 4 | `"Bles"` |
| 0x04 | 2 | version (1) |
| 0x40 | 16 | digest |
| 0x50 | 4 | offset of the COFF (0x470 on every disc measured) |
| 0x5C | 4 | 0x70 (start of the signature block) |
| 0x70 | 0x400 | signature block |
| 0x470 | ... | the COFF, **unencrypted** |

The wrapper is a signature only; the program itself is plain. `extract` drops
the wrapper. We never verify or produce signatures: there is no reason to.

## MPE COFF

File header (20 bytes): `magic=0x0120`, `nsects`, `timestamp`, `symptr`,
`nsyms`, `opthdr` (4), `flags` (0x4006 seen). The 4-byte optional header is
the entry point (0x80010000 on every title so far).

Section headers are **44 bytes**: name[8], paddr, vaddr, size, file offset,
reloc ptr, lineno ptr, **nreloc (u32), nlineno (u32)**, flags. File offsets
are relative to the start of the COFF.

Titles differ a lot: Ballistic is one 3.4 MB `sysram` section; Tempest 3000
has 66 sections, most of them overlays linked to MPE-local addresses
(`0x201xxxxx`, `0x203xxxxx`) for the other three MPEs.

## NUONROM-DISK (`NUON.CD`)

`"NUONROM-DISK"` + 4 zero bytes; u32 at 0x10 (8), u32 file count at 0x14;
from 0x20 a table of 32-byte entries: name[16], offset, size, type, pad.
