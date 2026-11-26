# physics-pad

The plugin of "the pad" (working title): a free, open-source instrument that bends incoming MIDI with one dot and plays it with its own sounds. Public, GPL-3. Daniel is the product owner and does not read code; Claude owns the code, tests and docs.

**Decisions and specs live in Daniel's private repo `Breysel/unsquare`,** not here: `pad/PRODUCT.md` (what the pad does), `docs/specs/2026-11-26-pad-with-sounds.md` (the sound side: Surge, the sampler, the chain, the knobs, the build order), `pad/FROM-BRUMM.md` (the physics). Read them there first when the session has that repo. Nothing in this public repo names Daniel's plans beyond what ships.

**Status (26 Nov 2026):** the test plugin (build order step 1). It holds a whole Surge XT inside and the shared sampler, plays the 63 presets, runs three Surge effects after both engines, opens Surge's own editor in its own window, and passes MIDI through unchanged. The fit (the dot's physics) is not in yet.

## How it is built

- **Surge is a pinned submodule** (`libs/surge`), built with Surge's own CMake: `cmake/pad-hook.cmake` is included at the end of Surge's top-level `project()` and adds `cmake/pad.cmake` once Surge's tree is defined. The pad is one more target on Surge's build setup and JUCE fork, the way Surge XT Effects is, and compiles Surge XT's processor and editor into itself.
- **Surge's source is never edited in place.** `surge-patches/embed.patch` is the one change (Surge's data and user folders come from the pad); `scripts/build.sh` applies it. A new Surge pin means re-checking that patch.
- **`shared/sampler/` is a copy** from unsquare's `shared/sampler/`, where it is written and tested. It stays Daniel's own code: edit it there, copy it here, never take outside changes into it.
- **`sounds/` is built by `pad/sounds/ship.py` in unsquare** (presets.json, Surge's patches as a trimmed data folder, the slimmed samples, CREDITS.md). Don't edit it by hand. It ships inside the plugin bundle (`Contents/Resources/sounds`).
- Surge's parameters never reach the host; patches change only through Surge's own queued path. One Surge per pad, created once.

## Commands

```bash
git submodule update --init --recursive --depth 1   # Surge and its libraries
scripts/build.sh                                    # Release into build/: the plugin (VST3, AU on a Mac) and pad-tests
build/pad-tests                                     # the checks; add --gui where there is a display (Linux: under xvfb-run with a window manager such as openbox)
```

Linux needs `ninja-build libasound2-dev libxrandr-dev libxinerama-dev libxcursor-dev libfontconfig1-dev libfreetype-dev libx11-dev libxext-dev libgl1-mesa-dev libjack-jackd2-dev` (and `xvfb openbox` for the window checks); its build has no web view. The Mac build, the AU, pluginval, auval and the installer come from GitHub Actions (`.github/workflows/build.yml`); the newest installer is the release `test-plugin`.

## Git

Push to `main` directly. Commit at each working step; before pushing, `git pull --rebase origin main` and re-run the tests if anything came in.
