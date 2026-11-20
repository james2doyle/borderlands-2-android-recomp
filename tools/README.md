# tools\

- `reach_menu.sh` - cold boot to the BL2 verified menu, hands-free (needs `adb`,
  device with the game installed). Usage: `tools/reach_menu.sh [outdir]`.
  Drives the menu with keyevent 66 (Enter->START mapping, APK b0d099eb+);
  captures `rm_boot/rm_s1/rm_s2/rm_menu/rm_menu_stable.png` + live-grepped
  `troca-live.txt` (troca lines rotate out of the ring buffer fast). Menu
  gate: view `rm_menu` by eye, MAIN MENU text = menu, anything else = rerun.
  Sends NO input after the menu shot (NEW GAME is highlighted).
- `title_watch.py` - reliable title-card trigger for menu reach (needs `adb`,
  Python 3 + Pillow). Usage: `python3 -B tools/title_watch.py --out <dir>`
  (`--dry-run` to watch without pressing, `--no-exit` to keep watching until
  `--max-seconds` instead of stopping on the first candidate, `--serial`).
  Watches `adb exec-out screencap` every ~1.2 s and sends Enter (keyevent 66,
  the BorderlandsActivity Enter->START mapping) **only** on the verified BL2
  title-card signature: center cyan fraction > 0.05 **and** outer cyan
  fraction < 0.01 (title 0.093/0.000; teal/black menu bands 0.03-0.09/0.03-0.08;
  attract video <=0.03/0.006-0.036). On a hit it presses START, re-checks
  after 1.2 s, and only presses again at the 3 s mark if the title is still up
  (the first press can already open the menu; a blind second backs out to the
  attract). It never presses on any other screen, so it cannot confirm
  NEW GAME. After a press it stops after two consecutive checks of either a
  static screen or the current broken-menu band signature (0.02 < outer cyan
  < 0.25, mean luma 15-140; the menu's feedback bands animate, so this normally
  fires first) and writes `final_candidate.png`; view that file and require
  MAIN MENU text. The band exit can false-positive on a bright attract frame,
  so treat its exit as a hint, not a verdict.
- `gaps\` - function-gap recovery scripts (Python 3). Usage: `docs\REXGLUE_PORT_PLAYBOOK.md` §4.
  - `xex_extract.py` needs `pip install cryptography`. Its output (`*.pe`) is game code; never commit it.
- `rexglue-sdk-bin\` - created by `build.bat`, which downloads the official SDK release. Ignored by git.
- Local diagnostic decoders (kept next to this README; ignored by git, never commit game-derived output):
  - `despejo_png.py` - resolve/EDRAM destination dumps (fmt 6 color / fmt 23 depth, XG 32x32 macro/micro tiling per pixel). Run `python3 -B tools/despejo_png.py --selftest` before trusting output.
  - `textura_png.py` - texture data as the game stores it (Xenos tiling in blocks, DXT1/3/5 + DXN/DXT5A + 8/16/32/64-bit formats, big-endian words). Prints FNV-1a-64 + nonzero counts in the `[PROBE]` log format for direct comparison with device probe lines. Run `python3 -B tools/textura_png.py --selftest` first; for resolve/EDRAM dumps use `despejo_png.py` instead.
