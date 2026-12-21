# Contributing

Issues and pull requests are welcome.

## The one rule

**Nothing from a game, and nothing from the SDK, goes in the repository.** No
disc images, `nuon.run` or `.cof` files, no recompiled C, no disassembly of a
game, no SDK source or headers. Screenshots of a game running are fine.

## Where a fix belongs

Here, almost always: a missing instruction form, a BIOS call, a walker or
emitter bug is the same for every NUON title. A game repo holds only its
build options and notes; it moves its submodule once the fix lands.

## Before a pull request

1. Build and run the unit tests (no game data needed):
   ```
   cmake -S . -B build
   cmake --build build --config Release
   ctest --test-dir build -C Release
   ```
2. Rebuild every title you have and check it gets as far as before. With
   `MPE_PAD` and `MPE_RECORD` (see `docs/RUNTIME.md`) a run is scripted and
   its frames saved, so "as far as before" is a frame you can compare.
3. A change to the decoder: rescore with `tools/oracle/score.py --linear`
   (needs the public SDK2) and keep every title at 100%.
4. In the pull request, say what was missing, how it showed up, why it
   belongs in the toolkit, whether it is on by default, and how you checked.
