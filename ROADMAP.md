# Roadmap

## Next

1. **Ballistic's colour pass.** The title screen renders correctly into the
   render target; the helper pass that writes the displayed framebuffer
   saturates. Trace MPE 1's pixel arithmetic against the manual.
2. **Input**: `ControllerInitialize` and the controller structure, then
   play past the title.
3. **netlab recipe** running `score.py --min` on both titles so a decoder
   drop fails the run.
4. **Audio**: run the MiniBIOS audio code on MPE 0, or answer its packets.
5. **Overlays**: titles like Tempest 3000 link code for MPEs 1-3 into
   MPE-local addresses; each overlay recompiles as its own unit. Overlay
   sections that share addresses are only walked for the first one.
6. `--headless --record out.mp4`, as in the other recomp toolkits.

## Deferred

- A cycle-accurate model. Recompile first; tune timing where a game cares.

## Out of scope

- Signing or re-signing executables. The wrapper is only stripped.
- Shipping SDK files, disc data or generated code.
