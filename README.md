<h1 align="center"><img src="packaging/icon/png/256.png" width="128" alt=""><br>Utage</h1>

<p align="center">
  Lyrics for the whole screen.<br>
  Play a song anywhere, press one shortcut, and every word lights as it's sung.
</p>

<p align="center"><a href="https://utage.vexlor.dev"><b>utage.vexlor.dev</b></a></p>

<p align="center"><a href="https://utage.vexlor.dev/#film"><img src="website/assets/film.jpg" width="860" alt="Utage showing Blinding Lights with the words lighting as they are sung. Opens the film."></a><br><a href="https://utage.vexlor.dev/#film">Watch the 46-second film</a></p>

<p align="center">
  <a href="https://github.com/YashMahawa/utage/actions/workflows/ci.yml"><img src="https://github.com/YashMahawa/utage/actions/workflows/ci.yml/badge.svg" alt="CI"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0-15151B.svg" alt="GPL-3.0 license"></a>
  <img src="https://img.shields.io/badge/platform-windows%20%7C%20macos%20%7C%20linux-15151B.svg" alt="Windows, macOS and Linux">
</p>

Utage (宴, a feast with singing) follows whatever your computer is playing and turns it into a full-screen view: the cover, a clear glass player and the lyrics, in colours taken from the cover. It is a small native program with its own drawing engine. There is no web engine and no large toolkit inside.

It runs on **Windows, macOS and Linux**, with the same engine and each system's own media controls, windows and shortcuts.

## Install

| | |
|---|---|
| **Windows** 10 (1903) or 11 | [Installer](https://github.com/YashMahawa/utage/releases/latest/download/Utage-windows-x64-setup.exe), or [for ARM](https://github.com/YashMahawa/utage/releases/latest/download/Utage-windows-arm64-setup.exe) |
| **macOS** 13 or later, Apple silicon and Intel | [Utage for Mac](https://github.com/YashMahawa/utage/releases/latest/download/Utage-macos.zip) |
| **Linux** | build it with the two commands below |

Open Utage once, then press <kbd>Alt</kbd>+<kbd>K</kbd> (<kbd>Option</kbd>+<kbd>K</kbd> on a Mac) while a song plays. On Linux you bind the key yourself, as shown below. The shortcut and the option to start with your computer are under **System** in the settings.

The apps are not signed with a paid certificate, so each system asks once:

- **Windows** may show "Windows protected your PC". Choose **More info**, then **Run anyway**.
- **macOS** will refuse the first time. Move Utage to Applications, try to open it, then go to **System Settings > Privacy & Security** and choose **Open Anyway**.

`SHA256SUMS.txt` in each [release](https://github.com/YashMahawa/utage/releases) lists the checksums.

### Linux

Utage is built on your machine and installed for your user only.

<details open><summary><b>Arch</b></summary>

```sh
sudo pacman -S --needed base-devel cmake git sdl3 freetype2 harfbuzz fribidi fontconfig icu curl libwebp libpulse wayland wayland-protocols ffmpeg
```
</details>
<details><summary><b>Fedora</b></summary>

```sh
sudo dnf install gcc-c++ cmake git SDL3-devel freetype-devel harfbuzz-devel fribidi-devel fontconfig-devel libicu-devel libcurl-devel libwebp-devel pulseaudio-libs-devel systemd-devel wayland-devel wayland-protocols-devel ffmpeg-free-devel
```
</details>
<details><summary><b>Ubuntu</b> (a release that has <code>libsdl3-dev</code>)</summary>

```sh
sudo apt install g++ cmake git pkg-config libsdl3-dev libfreetype-dev libharfbuzz-dev libfribidi-dev libfontconfig-dev libicu-dev libcurl4-openssl-dev libwebp-dev libpulse-dev libsystemd-dev libwayland-dev libwayland-bin wayland-protocols libavformat-dev libavcodec-dev libswscale-dev
```
</details>

```sh
git clone --depth 1 https://github.com/YashMahawa/utage
cd utage && ./install.sh
```

Then bind a key to `utage --toggle` in your desktop's settings. On Hyprland:

```
bind = SUPER, U, exec, utage --toggle
```

Open **Utage** from your launcher for the settings window. `~/.local/bin` has to be on your `PATH`.

## Five looks

| Look | |
|---|---|
| **Encore** | Bold words with a bounce, and colour that drifts out of the cover. The default. |
| **Signature** | Lighter type and a calm hand. |
| **Stage** | Only the words, large and centred. |
| **Vinyl** | The cover becomes a record and turns while the song plays. |
| **Night** | Thin letters and deep colour, for a dark room. |

<p>
  <img src="website/assets/signature.jpg" width="49%" alt="Signature with a Korean song">
  <img src="website/assets/vinyl.jpg" width="49%" alt="Vinyl with a Japanese song, its cover turned into a record">
  <img src="website/assets/stage.jpg" width="49%" alt="Stage with a Hindi song, words only">
  <img src="website/assets/night.jpg" width="49%" alt="Night with a French song">
</p>

Each one is a starting point. Change the typeface, size, glow, glass, background, the animation for quiet parts and the way the view opens and closes, with a live preview beside the controls, and keep the result as your own preset.

## In the view

| | |
|---|---|
| <kbd>Space</kbd> | play or pause |
| <kbd>←</kbd> <kbd>→</kbd> | back or forward |
| <kbd>↑</kbd> <kbd>↓</kbd> | volume |
| click a line | jump to it |
| lyrics button, top right | choose a source, or drag the timing ruler until the words match |
| <kbd>Esc</kbd> | close |

- **Follows any player** your system knows about: Spotify, browsers, music apps. It uses the media controls in Windows, Now Playing on a Mac and MPRIS on Linux.
- **Asks several lyric sources at once**, keeps the closest match in time and trims credits from the start.
- **Spells other scripts in Latin letters**: Hindi and other Indian languages, Japanese, Korean, Chinese, Thai, Russian, Greek and more. On by default, one switch to turn off.
- **Your own files**: put `Artist - Title.lrc` in the `lyrics` folder: `~/.config/utage` on Linux, `%APPDATA%\Utage` on Windows, `~/Library/Application Support/Utage` on a Mac.

## What it uses

| | Program, plus a 4 MB font | Memory while it waits |
|---|---|---|
| Windows | 5.7 MB | 11 MB private |
| macOS | 5 MB for each kind of Mac | 17 MB, plus 4 MB for the part that reads Now Playing |
| Linux | 1.7 MB, using the libraries your system has | 10 MB (PSS) |

Measured in December 2026 on one machine or virtual machine each. While it waits it uses no measurable processor time. With the player open it needs more, mostly for the cover and the graphics driver, and gives it back a while after you close it.

## Privacy

There is no account, no tracking and no server of ours. To find lyrics and covers, Utage sends the song's title, artist, album and length to public services: lyric sources such as LRCLIB, LyricsPlus, BetterLyrics and KuGou, and Apple's and Deezer's search for covers. Moving covers come from the album's public Apple Music page. Results are kept in a cache folder on your computer. Both kinds of lookup can be switched off in **Sources**.

## Known limits

- Linux: made and tested on Hyprland. Other Wayland desktops and X11 have had less testing.
- Windows and macOS: new in 0.1.0 and tested mostly on virtual machines. Please [report](https://github.com/YashMahawa/utage/issues) what looks wrong on yours.
- Japanese is spelled in Latin letters with the system's own dictionary: always on a Mac, on Windows when Japanese is among your languages (not tested yet). On Linux Japanese lyrics stay in Japanese.
- macOS shows one player at a time, the one in Control Center.
- Moving covers exist only for albums that have one on Apple Music. Windows N editions show the still cover, unless Microsoft's Media Feature Pack is installed.
- Lyrics come from other people's services. Some songs have none, or only line-by-line timing.
- Romanised text is worked out by rules, so a word can come out differently from how a singer would write it.

## Building and testing

```sh
cmake -B build && cmake --build build -j4
cmake --build build --target romanisation-test && ctest --test-dir build
```

On Windows (Visual Studio with the Clang tools) use `cmake -B build -T ClangCL`; on a Mac run `packaging/mac/package.sh`. Both fetch the few libraries they need at fixed versions.

`tools/film` is the renderer behind the film above: it runs the real view on a scripted clock and mouse, and writes every frame.

## Credits

[SDL](https://libsdl.org), [FreeType](https://freetype.org), [HarfBuzz](https://harfbuzz.github.io), [FriBidi](https://github.com/fribidi/fribidi), [ICU](https://icu.unicode.org), [stb_image](https://github.com/nothings/stb) and Google Sans Flex ([OFL](assets/GoogleSansFlex-OFL.txt)). The lyric motion began in the author's fork of [Caelestia](https://github.com/caelestia-dots/shell).

The film's music was written for it, played on the free VSCO 2 Community Edition orchestra (CC0). The songs, lyrics and covers shown belong to their owners and appear only to show the app; Utage is not connected to them.

GPL-3.0. See [LICENSE](LICENSE).
