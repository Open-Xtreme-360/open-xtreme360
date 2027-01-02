# Installing Xtreme360

[Português](instalar.md)

| You need | |
|---|---|
| Console | Xbox 360 **with RGH or JTAG**, and DashLaunch |
| USB drive | In **FAT32** |
| File manager | The one in the launcher you use today. Keep it until you're sure: this is a beta |

## 1. Copy

1. **[Download the newest version](https://github.com/Open-Xtreme-360/open-xtreme360/releases/latest)**, the file `Xtreme360-….zip`, and extract it.
2. Copy the `Xtreme360` folder to the USB drive, and plug it into the console.
3. In your file manager (in Aurora: BACK > **File Manager**), copy it from `Usb0:` to the root of `Hdd1:`.

```text
Hdd1:\
├── Xtreme360\                   the launcher
├── Games\<name>\                extracted games, each with its default.xex
├── Content\0000000000000000\    GOD and XBLA
├── Apps\<name>\                 homebrew
└── Roms\<system>\               games for the emulators
```

## 2. Open

Open `Hdd1:\Xtreme360\default.xex`. That's all: it's ready to use.

It finds what's in those folders, on the hard drive and on USB drives. To copy by network, turn on FTP in **Settings > Network and
FTP**. To use the games on your computer, see [your own server](https://github.com/Open-Xtreme-360/open-xtreme360-server/blob/main/docs/install.md).

## 3. Start with the console (optional)

1. Copy `launch.ini` from the root of the hard drive to your computer, and **keep an untouched copy**.
2. In `[Paths]`, move what's in `Default` to `BUT_Y`, and put Xtreme360 in its place:

   ```ini
   BUT_Y = Hdd:\Aurora\Aurora.xex
   Default = Hdd:\Xtreme360\default.xex
   ```

3. Put the file back and restart.

| Held as it turns on | Opens |
|---|---|
| Nothing | Xtreme360 |
| **Y** | Your old launcher |
| **RB** | The original Xbox menu |

Without another launcher, and after the first update, `BUT_Y` can be `Hdd:\Xtreme360\previous.xex`: the version before.

## Your saves, on your computer

With [your own server](https://github.com/Open-Xtreme-360/open-xtreme360-server/blob/main/docs/install.md) and `saves = on` in it, turn on **Settings > Network and FTP > Save
backup**. It keeps the last three of each game, and **Restore save**, in the game's details, brings one back to the same console and profile.

## Updating and removing

- **Update:** the launcher tells you when there's a new version. Press A in **Settings > System**.
- **Your settings stay** from one version to another. If a file of yours is damaged, the launcher brings it back by itself from
  a copy, or from the last three snapshots in `Xtreme360\backup`. To start over, delete that folder and the `.json` and `.copy` files.
- **Remove:** put your own `launch.ini` back first, then delete the `Xtreme360` folder. Your games aren't in it.

## If something goes wrong

| What happens | What to do |
|---|---|
| The console starts somewhere else | Check the path in `Default`: it's `Hdd:`, without the 1 |
| "Format not supported" on a USB drive | Format it in FAT32 on the computer. That erases it |
| Updates don't download | In Settings, General, turn on the date and time from the internet |
| Games have no cover | Add an address in Settings, General, or press Y on the game to choose an image |
| A game doesn't show | It must be in a folder of its own inside `Games` |
| The hard drive ran out of space | Press Y on the game, then **Move to…**, with a USB drive connected |
| Small or blurry picture | Choose 1080p or 720p in the Xbox settings, not 1080i |

Anything else: [open an issue](https://github.com/Open-Xtreme-360/open-xtreme360/issues) with your console's model.
