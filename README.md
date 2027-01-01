# Xtreme360

[Português](README.pt-BR.md) · [Website](https://open-xtreme-360.github.io/open-xtreme360/)

A free, open source launcher for Xbox 360 consoles with RGH or JTAG.

![Xtreme360's home screen](docs/screens/home.png)

**In beta**, tested on a single console. **[Download](https://github.com/Open-Xtreme-360/open-xtreme360/releases)** and follow the
**[installation guide](docs/install.md)**: it takes a few minutes.

## What it does

- Opens extracted, GOD and XBLA games, and homebrew, with covers from [an address of your own](https://open-xtreme-360.github.io/open-xtreme360/server/)
- Copies, moves and deletes files between the hard drive and USB, and by FTP
- Updates itself, and installs plug-ins: [emulators](https://open-xtreme-360.github.io/open-xtreme360/emulators/), a [browser](https://open-xtreme-360.github.io/open-xtreme360/browser/) and
  [more controllers](https://open-xtreme-360.github.io/open-xtreme360/controllers/)
- Installs games from [a server of your own](https://open-xtreme-360.github.io/open-xtreme360/server/), even if the network drops
- Lets an [AI assistant](https://open-xtreme-360.github.io/open-xtreme360/assistants/) see your games and open one, if you allow it
- Takes your colors, in real Full HD at 60 frames per second

| | |
|---|---|
| ![Games](docs/screens/games.png)<br>Games | ![A game's details](docs/screens/details.png)<br>Details |
| ![Files](docs/screens/files.png)<br>Files | ![Look](docs/screens/look.png)<br>Look |

## Taking part

- **Report a bug:** [open an issue](https://github.com/Open-Xtreme-360/open-xtreme360/issues).
- **Translate:** copy `lang/en.json` to your language's code, such as `lang/es.json`, translate the texts and open a pull
  request.
- **Make a plug-in:** [docs/plugins.md](docs/plugins.md).
- **Build:** on Linux with Git and Podman. The first time takes a while, as it builds the compiler, and about 7 GB.

  ```bash
  git clone --recurse-submodules https://github.com/Open-Xtreme-360/open-xtreme360.git
  cd open-xtreme360
  tools/test.sh     # tests, on the PC
  tools/build.sh    # the console's .xex files, in build-xbox/
  ```

Commits are in English, as [Conventional Commits](https://www.conventionalcommits.org). Nothing from Microsoft's
development kit (XDK) is used or accepted.

## License

GPL-3.0, with [third-party components](THIRD_PARTY_NOTICES.md). Not affiliated with Microsoft; Xbox is its trademark.
