# Performance

Xtreme360 has to feel instant on a console from 2005. A change that breaks a limit isn't merged, however good it is.

| | Limit | How it was on 2026-12-31 |
|---|---|---|
| Launcher ready to draw | 300 ms | 81 ms |
| CPU in each frame, on average | 2 ms | 0.5 ms |
| GPU in each frame, on average, at 1920x1080 | 5 ms | 2.1 ms |
| Late frames, going through every tab | 0 | 0 |
| Late frames added by a download, a copy or a scan | 0 | 0 |
| Memory in use, after 30 minutes too, with the 32 MB the Xbox keeps for itself | 80 MB | 64 MB, on 2027-01-01 |
| Emulators and other plug-ins that draw: each frame | 13 ms of 16.7 | 12 ms, SNES |
| Their late frames, opening a game, saving and loading in half a minute | 3% | 2%, PS1 |
| Gaps in their sound in that time | 3 | 3 |

## Rules

- **The screen's thread only draws and reads the controller.** Disk, network, unpacking and waiting go on other threads.
- **Everything has a limit:** lists, caches, queues and what comes from the network, with the limit in the code.
- **Nothing is made again each frame** that could be kept from the last one.
- **Free it all before a game opens.** What stays resident is only what a game needs.
- **Numbers from a console,** not from a PC, and not from a guess.

## Measuring

Install a test build (`DEV=ON tools/build.sh`), and run the [test kit](https://github.com/Open-Xtreme-360/open-xtreme360-testkit) on the
PC. It goes through the tabs, plays six free games and compares everything with this table:

```bash
python3 testkit.py all <console's address>
```

To see where the memory goes, ask a test build over FTP: `SITE MEMORY` lists it by kind, each video block and each
thread's stack.

Put what it says in the pull request. Without a console, say so: someone who has one runs it before merging.
