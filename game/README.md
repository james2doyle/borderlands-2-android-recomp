# game\ — put YOUR game files here (never committed)

This repository contains **no game code or data**. To play you need your own copy of
*Borderlands* (Xbox 360), dumped from a disc/console you own.

Copy the contents of the game's root folder here so that this layout exists:

```
game\
  default.xex            (any capitalisation, e.g. Default.xex)
  nxeart
  WillowGame\
    CookedXenon\
    Movies\
```

Tested version: `default.xex` SHA-256
`740B985BC81204419C0967AAFD965EFA483521E4AA0A7FC0F78F7FA0F11CA943`.
Other versions (title updates, other regions, GOTY) may need different
`functions_gaps.toml` entries. Run the gap scripts in `tools\gaps` (see the playbook).

Everything in this folder except this README is ignored by git and blocked by
`scripts\check-publish.ps1`.
