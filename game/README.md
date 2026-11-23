# game/ — extracted Borderlands 2 files (never committed)

This repository distributes **no game code or data**. Use your own copy of
*Borderlands 2* (Xbox 360), dumped from a disc/console you own.

For a fresh setup, extract the full contents of your ISO into this directory so
that this layout exists:

```
game/
  default.xex            (any capitalisation, e.g. Default.xex)
  nxeart
  WillowGame/
    CookedXenon/
    Movies/
```

ReXGlue reads `game/default.xex`; it does not read `game.iso` directly.

Tested Borderlands 2 build: Title ID `0x5454087C`, `default.xex` SHA-256
`0C30B8D4B842D5CC4ADCE35826129B9E1EFE1055A7DDCF28194511B45898AF16`.
`android/codegen_goty.sh` verifies this XEX identity via `tools/xex_info.py`
before running codegen.

Everything in this folder except this README is ignored by Git and blocked by
`scripts/check-publish.sh`. The root `game.iso` is also local-only and must not
be committed.
