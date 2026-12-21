# Roadmap

## Next

1. **Decoder: control-register operands.** `ld_s`/`st_s`/`ld_sv`/... take a
   control-register address field that prints as a name (`odmactl`,
   `commrecv`) or `??register`. The generator handles it only where a seed
   used that register, which is why Tempest 3000 sits at 86% while Ballistic
   is at 100%. Fix: enumerate name fields in full (up to 16 bits) and key
   forms without the head byte. Then a Tempest seeding round, and a netlab
   recipe that runs `score.py --min` so a drop fails the run.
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
