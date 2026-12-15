{summary}

## Changes

{changes}

## Tested before publishing

{tested}

## Install

- Linux x86-64, glibc 2.31 or newer (Debian 11, Ubuntu 20.04, SteamOS and later): `chmod +x` the AppImage and run it.
  The game it builds lives in `~/.local/share/mtf-recomp`. There is no Windows or ARM package yet.
- A Vulkan 1.3 GPU and about 15 GB free (5 GB when the RomFS is used where it is instead of copied). Open **Game
  files**, point it at your own dump of Mario Tennis Fever (the folder with `exefs/` and `romfs/`, or the one above
  your dump tool's `base/` and `updates/`; the base game and update 327680 are known) and press **Set up**. Nothing of
  the game ships here: the setup builds it on your machine from your dump, and downloads NVIDIA's `nvdisasm` and
  `ptxas` (pinned by sha256, 84 MB) to describe the shader encoding.
- Every package carries a build attestation: `gh attestation verify <file> --repo
  AngeloAscheri/mario-tennis-fever-recomp` shows it was built by this repository's GitHub Actions.

## Updating

The start screen offers a newer release (**Update to vX**) and installs it, then sets up again only what changed. By
hand: run the new AppImage, then press **Set up** again (the steps already done are skipped).

## Known issues

- Early work: the game boots and reaches its tutorial court at 60 fps, but many scenes are incomplete or drawn wrong
  (see the open issues).
- About 280 shader programs the engine makes while it runs are not prepared ahead: the draws that use them are missing.
- No shader warm-up yet: the first time a scene draws, its pipelines compile, and some of its draws are missing for a
  moment.
{known}

## Reporting a problem

Open an issue and attach the logs: `logs/mkw.log` (the game), `logs/launcher.log` (the start screen) and
`logs/setup.log` (the setup's tools), in `~/.local/share/mtf-recomp`.
