# Notice

The MIT licence in [LICENSE](LICENSE) covers this repository: the tools, the
runtime, the generated decoder table, the tests and the documentation.

- **The games** are their rights holders' and are not ours to license. No
  disc image, program, data or art is in this repository; `.gitignore`
  excludes them. Code recompiled from a game is a derivative work of that
  game: it carries the original's licence, not this one, and stays on the
  machine that made it.
- **The instruction encoding** (`tools/mperecomp/mpe_forms.inc`) was measured
  by feeding chosen bit patterns to the public NUON SDK2's disassembler and
  assembler, run as black boxes. No SDK source, headers or libraries are in
  this repository or were used to write it. BIOS interface facts come from
  the SDK's public PDF manuals, restated in our own words.
- **No copyleft code**: nothing from GPL emulators is used.
- The screenshots in `docs/screenshots/` show recompiled games running, for
  identification and commentary.
