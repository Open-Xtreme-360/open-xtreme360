# Installing Xtreme360

[Português](instalar.md)

**This is a beta.** It has been tested on a single console: a Corona 4 GB Xbox 360 with RGH, kernel 17559. Expect
bugs, and keep the launcher you use today until you're sure you like this one.

## What you need

- An Xbox 360 **already modified** with RGH or JTAG, with DashLaunch. Xtreme360 doesn't open on a stock console.
- A hard drive, or room on the internal memory. If the internal memory is failing, use the hard drive.
- An Xbox 360 controller. This version has no support of its own for others yet.
- A USB drive formatted as **FAT32**, or the console and a computer on the same network.

## 1. Download

1. Open the [releases page](https://github.com/msntsroot/xtreme360/releases) and download the newest version's `.zip`.
2. Extract it. You get a folder named `Xtreme360` with `default.xex` inside.

In the end the console should look like this:

```
Hdd1:\
├── Xtreme360\default.xex   the launcher
├── Games\                  extracted games, one folder each
├── Apps\                   homebrew
└── Emulators\              emulators
```

## 2. Copy it to the console

Pick one of the two ways.

### With a USB drive

1. On the computer, copy the `Xtreme360` folder to the root of the USB drive.
2. Plug the drive into the Xbox.
3. Open the file manager you already use on the console. **In Aurora**, press BACK and choose **File Manager**.
4. Open the USB drive, `Usb0:`, on one side and the hard drive, `Hdd1:`, on the other. In Aurora, LB and RB switch sides.
5. Copy the whole `Xtreme360` folder from the USB drive to the root of the hard drive.

If the file manager refuses to copy to the root of the hard drive, use the way below.

### Over the network, with Aurora

1. With Aurora open, look up the console's IP address in its settings.
2. On the computer, open an FTP program such as [FileZilla](https://filezilla-project.org) and connect to that address, port
   21. Aurora's default user and password are both `xboxftp`.
3. Open `Hdd1` and upload the `Xtreme360` folder there.

## 3. Open it

In the file manager, go to `Hdd1:\Xtreme360` and open `default.xex`.

To see it in Aurora's list, add `Hdd1:\Xtreme360` to the scan paths in Aurora's settings.

That's it, you can use it like this without changing anything else. The next step is optional.

## 4. Open it when the console turns on (optional)

DashLaunch decides what opens at power-on, through a file named `launch.ini`, usually at the root of the hard drive.

1. Copy `launch.ini` from the console to the computer and **keep an untouched copy of it**.
2. Open the file in a text editor and, under `[Paths]`, note what `Default` says. That's the launcher you use today.
3. Change the two lines below. In `BUT_Y`, put the path you noted:

   ```ini
   BUT_Y = Hdd:\Aurora\Aurora.xex
   Default = Hdd:\Xtreme360\default.xex
   ```

   The hard drive is `Hdd:` here, without the 1. On the internal memory, the name depends on the console: `FlashMu:`,
   `IntMu:` or `MmcMu:`.
4. Put the file back in the same place and restart the console.

From then on the console starts in Xtreme360. **Holding Y at power-on** opens the old launcher, and **holding RB** opens the
original Xbox menu. If something goes wrong, use either and put back the `launch.ini` you kept.

## Games

The launcher looks for them by itself, on the hard drive and on USB drives:

- Extracted games: `Games\Name of the game\default.xex`
- GOD and XBLA games: `Content\0000000000000000`
- Homebrew: `Apps`, `Emulators`, `Homebrew` and `Tools`

To copy games, use the **Files** screen with a USB drive. Over the network, turn FTP on in **Settings > Network and FTP**: it's
off by default, and the screen shows the address, the user and the password, made just for your console.

## Covers

The launcher downloads each game's cover once and keeps it in `Xtreme360\covers`. It comes from
[XboxUnity](https://xboxunity.net), and all that leaves the console is the game's ID.

The last game's wide background comes from `download.xbox.com`, which DashLaunch often blocks. If it doesn't show, the option
behind it is `livestrong = true` in `launch.ini`. With `livestrong = false`, Microsoft's addresses other than Xbox Live's are
let through. Keep `liveblock = true`, which is what blocks Xbox Live.

You can also choose the picture: put a `.jpg` or `.png` in the root of a USB drive and use **Details > Change cover**.

## Updating

From 0.0.2 on, the launcher looks for a new version on GitHub each time it opens, and tells you. To install it, go to
**Settings > System** and press A. It only takes files signed by the project, and keeps the version before it as
`Xtreme360\previous.xex`. To stop it from looking by itself, press START in Settings.

**From 0.0.1 to the next one, you replace it by hand:** put the new version's `Xtreme360\default.xex` over the old one. Your
settings, theme and covers stay in the folder.

## Removing

1. If you changed `launch.ini`, put the original back **first**.
2. Delete the `Xtreme360` folder. Your games are outside it and aren't touched.

## If something goes wrong

| What happens | What to do |
|---|---|
| It doesn't open | Check that the whole folder was copied and that the console is an RGH or JTAG |
| The console starts somewhere else | Check the path in `Default`, with `Hdd:` and without the 1 |
| "Format not supported" on a USB drive | Format it as FAT32 on a computer. That erases what's on it |
| The update asks for the date | Set the date and time in the Xbox's settings |
| No games show | Check that each game is in a folder inside `Games` |
| A small or blurry picture | In the Xbox's settings, choose 1080p or 720p; at 1080i the picture loses quality |
| A failing memory warning in Settings > System | Save games on the hard drive, not on the internal memory |

To report a bug, open an [issue](https://github.com/msntsroot/xtreme360/issues) with the console's model and what happened. The
file `Xtreme360\default.log` helps, but read it before sending: it has your profile's name and the console's network address.
