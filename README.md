# Xtreme360

[Português](README.pt-BR.md) · [Website](https://open-xtreme-360.github.io/open-xtreme360/) · [Download](https://github.com/Open-Xtreme-360/open-xtreme360/releases/latest) · [Installation guide](docs/install.md)

The open source launcher for Xbox 360 consoles with RGH or JTAG. Games, emulators and files, in Full HD at 60 frames per second.

![Xtreme360's home screen](docs/screens/home.png)

> **In beta**, and tested on [a single console](#tested-on). Keep the launcher you use today until you're sure.

## What it does

- **Games:** extracted, GOD and XBLA, found by themselves, with play time, favorites and covers from [an address of yours](https://open-xtreme-360.github.io/open-xtreme360/server/#covers)
- **Your own server:** the games on your computer show among the others, to [download or play over the network](https://open-xtreme-360.github.io/open-xtreme360/server/) (experimental, and off until you turn it on in the server)
- **Files:** copies, moves and deletes between the hard drive and USB drives, and by FTP
- **Plugins**, all off until you want them: [emulators](https://open-xtreme-360.github.io/open-xtreme360/emulators/), a [browser](https://open-xtreme-360.github.io/open-xtreme360/browser/) and [more controllers](https://open-xtreme-360.github.io/open-xtreme360/controllers/)
- **AI assistants:** [one file on your computer](https://open-xtreme-360.github.io/open-xtreme360/assistants/) lets them see your games and open one, if you allow it
- **Updates:** installs its own new versions, only if they're signed by the project, and never loses your settings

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

### Games

| | | |
|---|---|---|
| ![Covers](docs/screens/games.png)<br>**Covers**: in three sizes | ![List](docs/screens/list.png)<br>**List** | ![Mosaic](docs/screens/mosaic.png)<br>**Mosaic** |
| ![Showcase](docs/screens/showcase.png)<br>**Showcase** | ![By platform](docs/screens/games-platforms.png)<br>**By platform** | ![Details](docs/screens/details.png)<br>**Details**: Y on any game |
| ![Your server](docs/screens/games-servers.png)<br>**Your server**: dimmed until they are here | ![Play or download](docs/screens/games-offer-there.png)<br>**Play or download** | ![Downloads](docs/screens/transfers.png)<br>**Downloads**: RS, and they go on if the network drops |
| ![Search](docs/screens/games-search.png)<br>**Search**: LS | ![Everything](docs/screens/search-typed.png)<br>**Everything**: games, apps, settings | ![Options](docs/screens/panel.png)<br>**Options**: START, on every tab |

### Files and plugins

| | | |
|---|---|---|
| ![Drives](docs/screens/files.png)<br>**Drives**: and what takes space | ![Folders](docs/screens/folders.png)<br>**Folders**: side by side | ![Apps](docs/screens/apps.png)<br>**Apps** |
| ![Plugins](docs/screens/plugins.png)<br>**Plugins** | ![How to use each](docs/screens/plugin-details.png)<br>**How to use each** | ![Menu](docs/screens/menu.png)<br>**Menu**: BACK |

### Settings

| | | |
|---|---|---|
| ![Look](docs/screens/look.png)<br>**Look** | ![Your color](docs/screens/picker.png)<br>**Your color** | ![Controller test](docs/screens/pad-test.png)<br>**Controller test** |
| ![Button mapper](docs/screens/pad-map.png)<br>**Button mapper** | ![General](docs/screens/general.png)<br>**General** | ![Covers addresses](docs/screens/covers-list.png)<br>**Covers addresses**: in green when they work |
| ![Network and FTP](docs/screens/network.png)<br>**Network and FTP** | ![System](docs/screens/system.png)<br>**System** | ![Language](docs/screens/languages.png)<br>**Language** |

### On the console

Taken on the console below, with colors of its owner's choice.

| | | |
|---|---|---|
| ![Home](docs/screens/console/home.png)<br>**Home** | ![Plugins](docs/screens/console/plugins.png)<br>**Plugins** | ![Controllers](docs/screens/console/controllers.png)<br>**Controllers** |
| ![Look](docs/screens/console/look.png)<br>**Look** | ![System](docs/screens/console/system.png)<br>**System** | ![Language](docs/screens/console/language.png)<br>**Language** |

## Every setting

| Where | What you can change |
|---|---|
| **Home**, START | Games on the side: recent, favorites or most played |
| **Games**, START | Which to show, layout, size, sorting and its direction, favorites first, group by platform, names |
| **Apps**, START | Blocks or list, and sorting |
| **Files**, START | By drive or by folder, sorting, system partitions |
| **Controllers** | Test every button; change the buttons of those the plugin drives |
| **Look** | Accent, corners, shadow, transition and its speed, background, or any color of yours |
| **Language** | English, Português (Brasil) |
| **General** | Look for updates, update by itself, date and time from the internet, time zone, covers addresses, game servers |
| **Network and FTP** | FTP and its password, AI assistants. Both off at first |
| **System** | Temperatures, memory and space; updates; a check of the internal memory |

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

## Taking part

- **Translate:** copy `lang/en.json` to your language's code, such as `lang/es.json`, translate the texts and open a pull request.
- **Make a plugin:** [docs/plugins.md](docs/plugins.md).
- **Build:** on Linux with Git and Podman. The first time takes a while, as it builds the compiler, and about 7 GB.

  ```bash
  git clone --recurse-submodules https://github.com/Open-Xtreme-360/open-xtreme360.git
  cd open-xtreme360
  tools/test.sh     # tests, on the PC
  tools/build.sh    # the console's .xex files, in build-xbox/
  ```

Commits are in English, as [Conventional Commits](https://www.conventionalcommits.org). Nothing from Microsoft's
development kit (XDK) is used or accepted.

## Support

Xtreme360 is free, and stays so. If it's useful to you, you can support it. In the launcher, **Settings > Credits and support** has
the codes for your phone.

- **Bitcoin:** `BC1QP8ZTY39CFJZ2S42H2WKZ5LS2JX3ARF4KT4VUFN`
- **Pix** (Brazil), key: `dfc107e6-b3ef-4144-b8f7-2bee7e774e0e`

## License

GPL-3.0, with [third-party components](THIRD_PARTY_NOTICES.md). Not affiliated with Microsoft; Xbox is its trademark.
