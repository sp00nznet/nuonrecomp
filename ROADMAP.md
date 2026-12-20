# Roadmap

## Next

1. **Ballistic's sphere sprites**: copies in one band that are never
   erased.
2. **`DeviceDetect`, `BiosPoll`** and the audio calls, now that play reaches
   them.
3. **netlab recipe** running `score.py --min` on both titles so a decoder
   drop fails the run.
4. **Audio**: run the MiniBIOS audio code on MPE 0, or answer its packets.
5. **Tempest 3000's display**: past the title, the frame is covered in
   stripes of undrawn (green) buffer.
6. **Space Invaders XL's menu font**: a letter or two drops out per frame.
7. **The other titles**: Freefall 3050 A.D., Iron Soldier 3, Merlin Racing,
   The Next Tetris.
8. `--headless --record out.mp4`, as in the other recomp toolkits.

## Deferred

- A cycle-accurate model. Recompile first; tune timing where a game cares.

## Out of scope

- Signing or re-signing executables. The wrapper is only stripped.
- Shipping SDK files, disc data or generated code.
