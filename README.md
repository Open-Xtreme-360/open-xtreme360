# Xtreme360

[Português](README.pt-BR.md) · [Website](https://open-xtreme-360.github.io/open-xtreme360/) · [Download](https://github.com/Open-Xtreme-360/open-xtreme360/releases/latest) · [Installation guide](docs/install.md)

The open source launcher for Xbox 360 consoles with RGH or JTAG. Games, emulators and files, in Full HD at 60 frames per second.

![Xtreme360's home screen](docs/screens/home.png)

> **In beta**, and tested on [a single console](#tested-on). Keep the launcher you use today until you're sure.

## What it does

- **Games:** extracted, GOD and XBLA, found by themselves, with play time, favorites and covers from [an address of yours](https://open-xtreme-360.github.io/open-xtreme360/server/#covers)
- **Your own server:** the games on your computer show among the others, to [download or play over the network](https://open-xtreme-360.github.io/open-xtreme360/server/) (experimental, and off until you turn it on in the server). Only to preserve media you own: it's not an online service or a store
- **Saves kept safe:** a copy of each game's saves goes to your server, from every drive, and one button brings back any of the last three
- **Free games:** made by fans and shared with an open license, each with its author, license and page. They come from the author's own address
- **Files:** copies, moves and deletes between the hard drive and USB drives, and by FTP. **Move to…** takes a game to another drive, with nothing lost if it stops halfway
- **For everyone:** kids mode with a PIN and only the games you choose, larger text, high contrast, less motion, and colors for color blindness
- **Looks after the console:** fan control, temperatures, and a warning before the hard drive fails
- **Plugins**, all off until you want them: [emulators](https://open-xtreme-360.github.io/open-xtreme360/emulators/), a [browser](https://open-xtreme-360.github.io/open-xtreme360/browser/), a [notepad](https://open-xtreme-360.github.io/open-xtreme360/notepad/) to read texts and logs, and [more controllers](https://open-xtreme-360.github.io/open-xtreme360/controllers/)
- **AI assistants:** [one file on your computer](https://open-xtreme-360.github.io/open-xtreme360/assistants/) lets them see your games, open one, and change the settings and the theme, if you allow it
- **Updates:** installs its own new versions, only if they're signed by the project, and never loses your settings

### Keeping your saves

1. Put the newest [server](https://github.com/Open-Xtreme-360/open-xtreme360-server) on your computer, with `saves = on`.
2. On the console, turn on **Settings > Network and FTP > Save backup**.

They're copied each time the launcher opens, before any download. To bring one back: **Y** on the game, then **Restore save**. They only
come back to the same console and profile, so keep a copy of your profile too.

## Install

1. **[Download the newest version](https://github.com/Open-Xtreme-360/open-xtreme360/releases/latest)**, the file `Xtreme360-….zip`, and extract it.
2. Copy the whole `Xtreme360` folder to the **root of the hard drive**, with a USB drive in FAT32 or by FTP:

   ```text
   Hdd1:\
   ├── Xtreme360\
   │   └── default.xex      the launcher, and its settings beside it
   ├── Games\<name>\        extracted games, each with its default.xex
   ├── Content\0000000000000000\   GOD and XBLA
   ├── Apps\<name>\         homebrew
   └── Roms\<system>\       games for the emulators
   ```

3. Open `Hdd1:\Xtreme360\default.xex` from the file manager you already use.

### Open it with the console

DashLaunch reads `launch.ini`, at the root of the hard drive. Keep a copy of the original, then change these two lines, as on the
console it's tested on:

```ini
[Paths]
BUT_Y = Hdd:\Aurora\Aurora.xex
Default = Hdd:\Xtreme360\default.xex
```

It's `Hdd:` here, without the 1. Hold **Y** at power-on for your old launcher, or **RB** for the original Xbox menu. After the first
update, `BUT_Y` may be `Hdd:\Xtreme360\previous.xex`, the version before. More in the [full guide](docs/install.md).

## Screens

Pictures of a real console, with free games. What belongs to others, or is private, is blurred.

### Games

| | | |
|---|---|---|
| ![Covers](docs/screens/games.png)<br>**Covers**: in three sizes | ![List](docs/screens/list.png)<br>**List** | ![Mosaic](docs/screens/mosaic.png)<br>**Mosaic** |
| ![Showcase](docs/screens/showcase.png)<br>**Showcase** | ![By platform](docs/screens/games-platforms.png)<br>**By platform** | ![Details](docs/screens/details.png)<br>**Details**: Y on any game |
| ![Play or download](docs/screens/games-offer-there.png)<br>**Play or download** | ![Search](docs/screens/games-search.png)<br>**Search**: LS | ![Everything](docs/screens/search-typed.png)<br>**Everything**: games, apps, settings |
| ![Restore a save](docs/screens/saves.png)<br>**Restore a save** | ![Free games](docs/screens/free-games.png)<br>**Free games**: in Plug-ins | ![Move to another drive](docs/screens/move.png)<br>**Move to…** |

### Files and plugins

| | | |
|---|---|---|
| ![Drives](docs/screens/files.png)<br>**Drives**: and what takes space | ![Folders](docs/screens/folders.png)<br>**Folders**: side by side | ![Apps](docs/screens/apps.png)<br>**Apps** |
| ![Plugins](docs/screens/plugins.png)<br>**Plugins** | ![How to use each](docs/screens/plugin-details.png)<br>**How to use each** | ![Menu](docs/screens/menu.png)<br>**Menu**: BACK |

### Settings

| | | |
|---|---|---|
| ![Look](docs/screens/look.png)<br>**Look** | ![Your color](docs/screens/picker.png)<br>**Your color** | ![Controller test](docs/screens/pad-test.png)<br>**Controller test** |
| ![General](docs/screens/general.png)<br>**General** | ![Covers addresses](docs/screens/covers-list.png)<br>**Covers addresses**: in green when they work | ![Network and FTP](docs/screens/network.png)<br>**Network and FTP** |
| ![System](docs/screens/system.png)<br>**System** | ![Language](docs/screens/languages.png)<br>**Language** | ![Options](docs/screens/panel.png)<br>**Options**: START, on every tab |
| ![Kids mode](docs/screens/kids.png)<br>**Kids mode** | ![Accessibility](docs/screens/access.png)<br>**Accessibility** | |

## Every setting

| Where | What you can change |
|---|---|
| **Home**, START | Games on the side: recent, favorites or most played |
| **Games**, START | Which to show, layout, size, sorting and its direction, favorites first, group by platform, names |
| **Apps**, START | Blocks or list, and sorting |
| **Files**, START | By drive or by folder, sorting, system partitions |
| **Controllers** | Test every button; change the buttons of those the plugin drives |
| **Look** | Accent, corners, shadow, transition and its speed, background, or any color of yours |
| **Accessibility** | Larger text, high contrast, less motion, colors for color blindness |
| **Language** | English, Português (Brasil), Español |
| **General** | Look for updates, update by itself, date and time from the internet, hide private data to record the screen, time zone, navigation sounds, fan, covers addresses, game servers |
| **Kids mode** | Turn it on, its PIN, and which games it shows |
| **Network and FTP** | FTP and its password, AI assistants, save backup. All off at first |
| **System** | Temperatures, memory and space; the hard drive's health; updates; a check of the internal memory |

## Tested on

| | |
|---|---|
| Console | Xbox 360 Corona, with 4 GB of internal memory |
| Modification | RGH |
| Kernel | 2.0.17559.0 |
| Starts with | DashLaunch 3, with the `launch.ini` above |
| Hard drive | 320 GB, internal, with the launcher in `Hdd1:\Xtreme360` |
| Picture and network | 1080p by HDMI, Wi-Fi |
| Controller | GameSir, on a cable, with the controllers plugin |

Does it work on yours? [Tell us](https://github.com/Open-Xtreme-360/open-xtreme360/issues) the model and kernel, and what went wrong if it didn't.

## Something went wrong?

[Open an issue](https://github.com/Open-Xtreme-360/open-xtreme360/issues/new/choose), in English or Portuguese, with:

1. **What you were doing** when it happened, and whether it happens again. A photo of the TV helps.
2. **Your console and the launcher's version**, as in Settings, System.
3. **The event log.** Connect a USB drive, open Settings, System, and press **Y**. Attach the file `xtreme360-events.txt`.
   By FTP, it's `Hdd1/Xtreme360/events.txt`.

If the console hangs, turn it off and on, and only then save the log: what came before is still in it. It tells what the
launcher did in the last two days, with the names of games, but no addresses, passwords or profile names.

## Taking part

- **Translate:** copy `lang/en.json` to your language's code, such as `lang/fr.json`, translate the texts and open a pull request.
- **Suggest a free game:** one its author lets everyone share. Add it to `plugins/games.json`, with the license and the author's page.
- **Make a plugin:** [docs/plugins.md](docs/plugins.md).
- **Make a theme:** [docs/themes.md](docs/themes.md).
- **Build:** on Linux with Git and Podman. The first time takes a while, as it builds the compiler, and about 7 GB.

  ```bash
  git clone --recurse-submodules https://github.com/Open-Xtreme-360/open-xtreme360.git
  cd open-xtreme360
  tools/test.sh     # tests, on the PC
  tools/build.sh    # the console's .xex files, in build-xbox/
  ```

Commits are in English, as [Conventional Commits](https://www.conventionalcommits.org). Nothing from the official
development kit (XDK) is used or accepted.

## Support

Xtreme360 is free, and stays so. If it's useful to you, you can support it. In the launcher, **Settings > About** has
the codes for your phone.

- **Bitcoin:** `BC1QP8ZTY39CFJZ2S42H2WKZ5LS2JX3ARF4KT4VUFN`
- **Pix** (Brazil), key: `dfc107e6-b3ef-4144-b8f7-2bee7e774e0e`
- **PayPal**, on a phone with its app: [send](https://www.paypal.com/qrcodes/p2pqrc/KK7WMZJYRRJLG)

## With admiration

Xtreme360 exists out of admiration for the Xbox 360, its brand and the legacy it left in games. It's a pleasure to work,
even if indirectly, with a platform that marked a generation, and to help the consoles that are still around stay alive.

## License

GPL-3.0, with [third-party components](THIRD_PARTY_NOTICES.md). An independent project, not affiliated with the console's maker. Trademarks belong to their owners.
[Terms and privacy](docs/legal.md): no warranty, no games, and nothing is collected about you.
