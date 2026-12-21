# Roadmap

## Next

1. **Other MPEs.** Ballistic loads 0x424 bytes from `$8036_4360` into MPE
   1's iram (`MPELoad`), starts it (`MPERun`) and waits for it on the comm
   bus (`CommSendDirect`, `CommRecv`). Recompile such blobs as their own
   unit (same as overlays below), run each MPE as its own `mpe_t`, and
   carry comm-bus packets between them.
2. **Video**: `VidSetup`/`VidChangeBase`/`DMABiLinear` to a window, then the
   first frame.
3. **netlab recipe** running `score.py --min` on both titles so a decoder
   drop fails the run.
4. **Runtime**: interrupts, audio.
5. **Overlays**: titles like Tempest 3000 link code for MPEs 1-3 into
   MPE-local addresses; each overlay recompiles as its own unit. Overlay
   sections that share addresses are only walked for the first one.
6. `--headless --record out.mp4`, as in the other recomp toolkits.

## Deferred

- A cycle-accurate model. Recompile first; tune timing where a game cares.

## Out of scope

- Signing or re-signing executables. The wrapper is only stripped.
- Shipping SDK files, disc data or generated code.
