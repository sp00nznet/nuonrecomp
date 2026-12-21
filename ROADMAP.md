# Roadmap

## Next

1. **Function discovery: table-called leaves.** `mperecomp funcs` follows
   control flow from the entry and from every `ld_s rz` prologue, resolving
   `jsr (rN)` through `mv_s` constants. Ballistic: 858 functions, about 92%
   of its code region. Leaf functions reached only through pointer tables
   are still missed; scan data for pointers into code. Overlay sections that
   share addresses are only walked for the first one.
2. **netlab recipe** running `score.py --min` on both titles so a decoder
   drop fails the run.
3. **Emitter**: one C function per routine, packets lowered in parallel
   (read all sources, then write all results), delay slots made explicit.
4. **Runtime**: MPE register file and control registers, local RAM/ROM, main
   bus memory, comm bus between MPEs, DMA, then video and audio. BIOS calls
   (`biostab`) high-level emulated.
5. **Overlays**: titles like Tempest 3000 link code for MPEs 1-3 into
   MPE-local addresses; each overlay recompiles as its own unit.
6. `--headless --record out.mp4`, as in the other recomp toolkits.

## Deferred

- A cycle-accurate model. Recompile first; tune timing where a game cares.

## Out of scope

- Signing or re-signing executables. The wrapper is only stripped.
- Shipping SDK files, disc data or generated code.
