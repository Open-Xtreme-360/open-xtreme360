# Performance

Xtreme360 has to feel instant on a console from 2005. A change that breaks a limit isn't merged, however good it is.

| | Limit | How it was on 2027-01-01 |
|---|---|---|
| Launcher ready to draw | 200 ms | 137 ms |
| Late frames while it opens, with covers and the internet coming | 5 | 0 |
| CPU in each frame, on average | 1.5 ms | 0.6 ms |
| GPU in each frame, on average, at 1920x1080 | 5 ms | 4.9 ms |
| Late frames, going through every tab | 0 | 0 |
| Late frames added by a download, a copy or a scan | 0 | 0 |
| Memory in use, after 30 minutes too, with the 32 MB the Xbox keeps for itself | 70 MB | 65 MB |
| Emulators and other plug-ins that draw: each frame | 13 ms of 16.7 | 12 ms, SNES |
| Their late frames, opening a game, saving and loading in half a minute | 3% | 2%, PS1 |
| Gaps in their sound in that time | 3 | 3 |

## Rules

- **The screen's thread only draws and reads the controller.** Disk, network, unpacking and waiting go on other threads.
- **Each processor has its work:** the screen on 0, FTP on 2, the internet on 3, the disk on 4, covers made ahead on 5.
- **Everything has a limit:** lists, caches, queues and what comes from the network, with the limit in the code.
- **Nothing is made again each frame** that could be kept from the last one, nor at each opening: pictures wait on the disk as
  the console draws them, and Home's are there by the first frame.
- **Free it all before a game opens.** What stays resident is only what a game needs.
- **Numbers from a console,** not from a PC, and not from a guess.

## Measuring

**On the PC, at each change:** `tools/test.sh` draws every screen and fails if one paints more, or makes more triangles,
commands or allocations, than `tests/screen_costs.txt` says. If a screen has to cost more, or is new, run
`build-host/ui_preview --costs tests/screen_costs.txt --save` and explain the difference in the pull request.

**On the console, before merging:** install a test build (`DEV=ON tools/build.sh`), and run the [test kit](https://github.com/Open-Xtreme-360/open-xtreme360-testkit) on the
PC. It opens the launcher three times, goes through the tabs, plays six free games and compares everything with this table:

```bash
python3 testkit.py all <console's address>
```

To find what's slow, a test build logs each late frame with the time of each step (`slow:`). To see where the memory goes,
`SITE MEMORY` over FTP lists it by kind, each video block and each thread's stack.

Put what it says in the pull request. Without a console, say so: someone who has one runs it before merging.
