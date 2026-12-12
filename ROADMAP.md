# Roadmap

## Next

1. **Decoder (`mperecomp dis`).** Finish measuring the encoding with the
   oracle (packet end for every group, operand fields, 48/64-bit forms, `dec`
   bit-fields), then write the decoder and a harness that scores it against
   the oracle: the full 16-bit space, then every packet in each title's code.
   The count goes in the README.
2. **Function discovery** on Ballistic's `sysram`: entry, `jsr` targets,
   delay-slot-aware control flow (two delay packets after every ECU op).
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
