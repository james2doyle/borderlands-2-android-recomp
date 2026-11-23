# game\ — extracted Borderlands 2 files (never committed)

This repository distributes **no game code or data**. Use your own copy of
*Borderlands 2* (Xbox 360), dumped from a disc/console you own.

The current development tree already contains a local `game.iso` at the repository
root and its extracted files in `game\`; no extraction is needed unless replacing
those inputs. For a fresh setup, extract the full contents of your ISO into this
directory so that this layout exists:

```
game\
  default.xex            (any capitalisation, e.g. Default.xex)
  nxeart
  WillowGame\
    CookedXenon\
    Movies\
```

ReXGlue reads `game\default.xex`; it does not read `game.iso` directly.

Tested Borderlands 2 build: Title ID `0x5454087C`, `default.xex` SHA-256
`0C30B8D4B842D5CC4ADCE35826129B9E1EFE1055A7DDCF28194511B45898AF16`.
`scripts/Play-Setup.ps1` (run by `build.bat`) compares against this build and
prints a non-fatal warning if your input differs.

Other versions, title updates, or regions may need different manifest and
`functions_gaps.toml` entries. Do not reuse historical Borderlands 1 function
addresses without revalidating them; run the gap scripts in `tools\gaps` (see the
playbook).

Everything in this folder except this README is ignored by Git and blocked by
`scripts\check-publish.ps1`. The root `game.iso` is also local-only and must not
be committed.
