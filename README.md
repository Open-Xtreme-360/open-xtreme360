# Xtreme360

[Português](README.pt-BR.md) · **[Website](https://msntsroot.github.io/xtreme360/)**

A free, open source launcher for Xbox 360 consoles with RGH or JTAG: simple, fast and yours to customize.

![Xtreme360's home screen](docs/screens/home.png)

**In beta.** It has been tested on a single console, so expect bugs.

- **[Download](https://github.com/msntsroot/xtreme360/releases)**
- **[Installation guide](docs/install.md)**, with a USB drive or with Aurora

## What works today

- Extracted, GOD and XBLA games, homebrew and emulators, as covers, a mosaic, a showcase or a list
- A cover and a background for each game, downloaded by the launcher or chosen by you
- Copy, move, rename and delete between the hard drive, the internal memory and USB, with system folders protected
- An FTP server, off by default
- Updates from the launcher itself, with their signature checked (from 0.0.2 on)
- Play time for each game (from 0.0.3 on)
- Search through games, apps and options
- Accent, corners, shadow and background to choose, in a theme file you can share
- Temperatures, memory and free space, with a warning if the internal memory is failing
- Your profile's avatar, signed in when the console turns on
- English and Brazilian Portuguese
- Real Full HD, at 60 frames per second

## What's left for v1

- Xbox One/Series, GameSir and generic USB controllers, with automatic detection and a button mapper

## Screens

Drawn by the launcher itself, with demo games.

| | |
|---|---|
| ![Home](docs/screens/home.png)<br>Home | ![Games, as covers](docs/screens/games.png)<br>Games, as covers |
| ![Games, as a mosaic](docs/screens/mosaic.png)<br>Games, as a mosaic | ![Games, as a showcase](docs/screens/showcase.png)<br>Games, as a showcase |
| ![Games, as a list](docs/screens/list.png)<br>Games, as a list | ![Each screen's options, on START](docs/screens/panel.png)<br>Each screen's options, on START |
| ![A game's details](docs/screens/details.png)<br>A game's details | ![Deleting always asks first](docs/screens/delete.png)<br>Deleting always asks first |
| ![Apps and emulators](docs/screens/apps.png)<br>Apps and emulators | ![Files: copying from a USB drive](docs/screens/files.png)<br>Files: copying from a USB drive |
| ![Files: what takes up the hard drive](docs/screens/files-hdd.png)<br>Files: what takes up the hard drive | ![Files: two panes](docs/screens/folders.png)<br>Files: two panes |
| ![Files: copy, move, rename](docs/screens/file-actions.png)<br>Files: copy, move, rename | ![On-screen keyboard](docs/screens/rename.png)<br>On-screen keyboard |
| ![Controller test](docs/screens/pad-test.png)<br>Controller test | ![Look](docs/screens/look.png)<br>Look |
| ![A color of your own](docs/screens/picker.png)<br>A color of your own | ![A theme made with it](docs/screens/theme.png)<br>A theme made with it |
| ![Language, changed on the spot](docs/screens/language.png)<br>Language, changed on the spot | ![Network and FTP](docs/screens/network.png)<br>Network and FTP |
| ![Update](docs/screens/update.png)<br>Update | ![Format not supported](docs/screens/files-unreadable.png)<br>A USB drive the Xbox can't read |
| ![System](docs/screens/system.png)<br>System | ![Failing memory warning](docs/screens/system-bad.png)<br>Failing memory warning |
| ![Search everything](docs/screens/search-typed.png)<br>Search everything | ![Menu, on BACK](docs/screens/menu.png)<br>Menu, on BACK |

## Building

You need Linux, Git and Podman (or Docker).

```bash
git clone --recurse-submodules https://github.com/msntsroot/xtreme360.git
cd xtreme360
tools/test.sh            # tests on the PC, only needs cmake and g++
tools/build.sh           # makes the .xex files in build-xbox/
```

The first time, `tools/build.sh` builds [xsdk](https://github.com/xenosworks/xsdk)'s compiler. It takes a while, uses
about 7 GB along the way and keeps the result in `~/.cache/xtreme360`.

The project neither uses nor accepts material from Microsoft's development kit (XDK).

## Translating

Each language is a file in [`lang/`](lang). To add one:

1. Copy `lang/en.json` to the language's code, such as `lang/es.json`.
2. Translate only the text to the right of the colon. In `language_name`, write the language's name in the language itself.
3. Keep `{0}` and `{1}`: the launcher replaces each with a number or a name, and they can move within the sentence.
4. Open a pull request. A test checks the file by itself.

There's nothing to program or build. Missing texts show in English.

## Contributing

Commits and pull requests in English, following [Conventional Commits](https://www.conventionalcommits.org), such as
`feat(core): sort games by play time`.

## Folders

| Folder | What's in it |
|---|---|
| `src/core` | Reading games, the library and themes; builds and is tested on the PC |
| `src/ui` | The screens; they draw on the console and on the PC |
| `src/services` | Network services: FTP, updates and covers |
| `src/app` | The launcher on the console |
| `src/probe` | An app that checks on the console what the launcher needs |
| `lang` | One file per language |
| `plugin` | A plugin that stays active while games run |
| `tests` | The tests, on the PC |
| `tools` | Scripts to build, test, package and draw the screens |
| `keys` | The public key that checks updates |
| `docs` | Installation guides and pictures of the screens |
| `site` | The website, in Vue, published on GitHub Pages |

## License

GPL-3.0. Third-party components are listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

An independent project, not affiliated with Microsoft. Xbox is a registered trademark of Microsoft.
