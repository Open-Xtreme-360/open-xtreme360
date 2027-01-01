# Making a plug-in

[Português](criar-plugins.md)

A plug-in is a folder with a `plugin.json` and one or more `.xex` files. It can be:

- **a program**, which shows in Apps once it's on, such as a browser;
- **an emulator**, whose games show in the Games tab;
- **a resident**, which stays loaded while games run, such as a driver.

Start from [open-xtreme360-emulators](https://github.com/Open-Xtreme-360/open-xtreme360-emulators), a complete example.

## 1. Describe it

```json
{
	"id": "hello",
	"version": "0.1.0",
	"launcher": "0.0.3",
	"author": "Your name",
	"license": "MIT",
	"name": { "en": "Hello", "pt-BR": "Olá" },
	"note": { "en": "Says hello.", "pt-BR": "Diz olá." },
	"help": { "en": ["Turn it on.", "Open it in Apps."], "pt-BR": ["Ligue.", "Abra em Apps."] },
	"program": "hello.xex",
	"files": [{ "name": "hello.xex", "size": 1048576, "sha256": "…" }]
}
```

- `id`: lower case letters, digits and `-`. It's also the folder's name.
- `launcher`: the oldest Xtreme360 it works with.
- `help`: up to 6 short steps, shown with Y in the Plug-ins tab.
- `files`: every file but `plugin.json`, up to 32 MB each.
- A program can open files of the Files tab, with A: `"opens": ["txt", "log"]`. It needs Xtreme360 0.0.5.
- An emulator has `systems` in place of `program`:
  `"systems": [{ "name": "NES", "program": "nes.xex", "extensions": ["nes"] }]`

### Pictures

Put these in the folder and in `files`. Both are optional, and `.jpg` works too:

| File | Shape | Size | Where it shows |
|---|---|---|---|
| `cover.png` | 3:4 | 384 x 512 | The icon in Plug-ins and Apps. It shows the middle, so keep the logo there |
| `background.png` | 16:9 | 1280 x 720 | Behind the name in the details (Y) |

Games and apps use the same names, beside their `default.xex`. Art made for Aurora works as it is, in an `aurora-art`
folder beside the app or in `Xtreme360/covers`: `GC<title ID>.asset` is the cover and `BK<title ID>.asset` the background.

## 2. Read what the launcher sends

Your program starts with these lines as its launch data (`xsdk_launch_data`, in [xsdk](https://github.com/xenosworks/xsdk)):

```
xtreme360=1
back=\Device\Harddisk0\Partition1\Xtreme360\default.xex
language=pt-BR
accent=4CCB6C
rom=hdd:/Roms/NES/Game.nes
file=hdd:/Notes/list.txt
```

When it ends, start the program in `back`, so the user returns to the launcher. `rom` is the chosen game, only for
emulators, and `file` the one chosen in Files. Ignore any name you don't know.

Updating replaces the plug-in's folder, except for files that start with `user-`: keep settings in those. Emulators keep
saves in a `saves` folder beside the game.

## 3. If it stays loaded

`"resident": "driver.xex"` is an [xsdk plugin](https://github.com/xenosworks/xsdk) with this in its memory:

```c
struct {
	char magic[16];          // "xtreme360 plugin", aligned to 16 bytes
	uint32_t format;         // 1
	volatile uint32_t state; // 0 starting, 1 ready, 2 doesn't work on this console, 3 about to unload
	volatile uint32_t quit;  // the launcher's: put everything back and unload
	volatile uint32_t beats; // one more each second
	volatile uint32_t hold;  // the launcher's: a game is about to open, so start nothing now
	volatile uint32_t busy;  // in the middle of something a game has to wait for
};
```

The launcher loads it as it opens, if the user turned it on, and takes it out when it's turned off, updated or removed. If
the console stops in the first 5 seconds, it's turned off. [open-xtreme360-controllers](https://github.com/Open-Xtreme-360/open-xtreme360-controllers) is an example.

## 4. Try it

Send the folder by FTP to `Hdd1/Xtreme360/plugins/<id>/` and open the launcher again. Every plug-in comes
turned off: turn it on in the Plug-ins tab. If it isn't there, something in `plugin.json` is wrong.

## 5. Publish it

Put each file, without a `.zip`, in a GitHub release and [open an issue](https://github.com/Open-Xtreme-360/open-xtreme360/issues)
with the link. We look at the source, try it and add it to the signed catalog, the only place the launcher installs from.

It must be open source, with no games, BIOS files or material from the official development kit (XDK).
