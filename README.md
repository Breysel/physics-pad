# physics pad (working title)

A free instrument plugin (VST3 and AU) that bends whatever MIDI you play with one dot, from exactly as played to in key, on the beat and freer, and plays it with its own sounds. Work in progress: today this repository builds the test plugin, which holds Surge XT's engine and editor and a small sampler, with 63 presets.

## Built on

- **[Surge XT](https://surge-synthesizer.github.io/)** by the Surge Synth Team (GPL-3): the synth engine, its effects and its editor, pinned in `libs/surge`. This project is not made or endorsed by the Surge Synth Team.
- **JUCE** under its open-source licence, through Surge's JUCE fork.
- The sounds and their licences: `sounds/CREDITS.md`.

## Building

```bash
git submodule update --init --recursive --depth 1
scripts/build.sh
build/pad-tests
```

## Licence

GPL-3, see `LICENSE`.
