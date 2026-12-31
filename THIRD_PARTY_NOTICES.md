# Third-party notices

| Component | Where | License |
|---|---|---|
| [xsdk](https://github.com/xenosworks/xsdk) | `third_party/xsdk` (submodule) | MIT |
| [imgui-xenon](https://github.com/xenosworks/imgui-xenon), Dear ImGui with an Xbox 360 backend | `third_party/imgui-xenon` (submodule) | MIT |
| [Open Avatar Lib](https://github.com/F4b1-/open-avatar-lib), which draws the profile's avatar from the console's own files | `third_party/open-avatar-lib` (submodule) | MIT |
| [curl-xenon](https://github.com/xenosworks/curl-xenon), curl for the console | `third_party/curl-xenon` (submodule) | curl |
| [mbedtls-xenon](https://github.com/xenosworks/mbedtls-xenon), Mbed TLS for the console | `third_party/mbedtls-xenon` (submodule) | Apache-2.0 or GPL-2.0-or-later |
| [Mozilla's list of certificate authorities](https://curl.se/docs/caextract.html) | `third_party/mbedtls-xenon/programs/xsdk/cacert.pem` | MPL-2.0 |
| [Red Hat Display and Red Hat Text](https://github.com/RedHatOfficial/RedHatFont) | `assets/fonts` | OFL-1.1 (`assets/fonts/OFL.txt`) |
| [cJSON](https://github.com/DaveGamble/cJSON) 1.7.19 | `third_party/cjson` | MIT |
| [stb_image](https://github.com/nothings/stb) 2.30 | `third_party/stb` | MIT or public domain |
| Names of controllers, from Linux's [xpad.c](https://github.com/torvalds/linux/blob/master/drivers/input/joystick/xpad.c) | `src/pad/models.inc` | GPL-2.0-or-later |
| [Vue](https://github.com/vuejs/core) 3 | the website only, installed from npm (`site/package.json`) | MIT |

Each component keeps its own license text in its folder; cJSON's is at the top of its source files and stb_image's at the end.

Facts, without code, came from:

- [freestyledash](https://github.com/XboxUnity/freestyledash) (GPL-3.0): the package header's layout, mounting a package
  with `XamContentOpenFile`, and the SMC's temperature request.
- [Xenia](https://github.com/xenia-project/xenia) (BSD-3-Clause): export ordinals.
- [xsdk](https://github.com/xenosworks/xsdk)'s `tests/exfat_load.c` (MIT): loading a resident plugin from a title.
- [UsbdSecPatch](https://github.com/InvoxiPlayGames/UsbdSecPatch) (MIT, Copyright (c) 2022 InvoxiPlayGames): the two places
  in kernel 17559 that let a controller without authentication work.
- [Xbox360-Series-Controllers-Native](https://github.com/Jacckii/Xbox360-Series-Controllers-Native) (GPL-3.0): how the
  kernel's USB driver keeps its list of drivers, and how to have it offer a device again.
