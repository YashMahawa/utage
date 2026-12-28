<h1 align="center"><img src="packaging/icon/png/256.png" width="128" alt=""><br>Utage</h1>

<p align="center">
  Lyrics for the whole screen.<br>
  Play a song anywhere, press one shortcut, and every word lights as it's sung.
</p>

<p align="center"><a href="https://utage.vexlor.dev"><b>utage.vexlor.dev</b></a></p>

https://github.com/user-attachments/assets/812cb84e-dbaa-44d1-83c9-9adba851bce9

<p align="center">
  <a href="https://github.com/YashMahawa/utage/actions/workflows/ci.yml"><img src="https://github.com/YashMahawa/utage/actions/workflows/ci.yml/badge.svg" alt="CI"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0-15151B.svg" alt="GPL-3.0 license"></a>
  <img src="https://img.shields.io/badge/platform-windows%20%7C%20macos%20%7C%20linux-15151B.svg" alt="Windows, macOS and Linux">
</p>

Utage (宴, a feast with singing) follows whatever your computer is playing and turns it into a full-screen view: the cover, a clear glass player and the lyrics, in colours taken from the cover. It is a small native program with its own drawing engine. There is no web engine and no large toolkit inside.

It runs on **Windows, macOS and Linux**, with the same engine and each system's own media controls, windows and shortcuts.

## Install

**Windows** 10 (1903) or 11: download the [installer](https://github.com/YashMahawa/utage/releases/latest/download/Utage-windows-x64-setup.exe) ([for ARM](https://github.com/YashMahawa/utage/releases/latest/download/Utage-windows-arm64-setup.exe)), or paste this into PowerShell:

```powershell
irm https://utage.vexlor.dev/install.ps1 | iex
```

**macOS** 13 or later, Apple silicon and Intel: paste this into Terminal, or download the [disk image](https://github.com/YashMahawa/utage/releases/latest/download/Utage-macos.dmg) and drag Utage to Applications:

```sh
curl -fsSL https://utage.vexlor.dev/install.sh | sh
```

**Linux**, any distribution from 2022 or later (glibc 2.35):

```sh
curl -fsSL https://utage.vexlor.dev/install.sh | sh
```

Everything is installed for your user only, without a password. Open Utage once, then press <kbd>Alt</kbd>+<kbd>K</kbd> (<kbd>Option</kbd>+<kbd>K</kbd> on a Mac) while a song plays. On Linux you bind the key yourself, in your desktop's settings, to `~/.local/bin/utage --toggle`. On Hyprland:

```
bind = ALT, K, exec, ~/.local/bin/utage --toggle
```

The apps are not signed with a paid certificate. The commands above avoid most of the warnings; with a downloaded file each system asks once:

- **Windows** may show "Windows protected your PC". Choose **More info**, then **Run anyway**.
- **macOS** refuses the first time. Try to open Utage, then go to **System Settings > Privacy & Security** and choose **Open Anyway**.

### Updates

Utage looks for a new version once a day, downloads it and puts it in place while you are not using it. **System > Updates** in the settings shows the version, checks at once, or switches this off. Each download is compared with a list of checksums signed with a key that only this project holds, and anything else is thrown away.

To remove it: Windows Settings > Apps, or on macOS and Linux

```sh
curl -fsSL https://utage.vexlor.dev/install.sh | sh -s -- --uninstall
```

### Build it yourself

On Linux, install what it needs and run the script. A copy you built does not update itself.

<details><summary><b>Arch</b></summary>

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

`packaging/` has what makes the downloads for each system.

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
- **Fixes word timing**: when word-by-word lyrics are off but the other services agree with each other, each line is moved to where they say it is sung. You can switch it off in **Sources**.
- **Understands YouTube titles**: “Artist - Song (Official Video) 4K”, lo-fi and slowed uploads and label channels still find the right song and a sharp cover. When a video adds scenes or cuts parts, the lyrics move to where they are sung. The timing comes from people's marks on SponsorBlock and from the video's captions, which are also the last resort when nobody has the lyrics. This also happens when the length matches but the timing is clearly off, and songs saved earlier are corrected by themselves. Captions only give the timing, never the words, and only when enough lines agree, because automatic captions mishear. Nothing extra to install; if [yt-dlp](https://github.com/yt-dlp/yt-dlp) is there, it is the backup.
- **Spells other scripts in Latin letters**: Hindi, Punjabi and other Indian languages, Japanese, Korean, Chinese, Thai, Russian, Greek and more. On by default, one switch to turn off.
- **Your own files**: put `Artist - Title.lrc` in the `lyrics` folder: `~/.config/utage` on Linux, `%APPDATA%\Utage` on Windows, `~/Library/Application Support/Utage` on a Mac.

## What it uses

| | Waiting for the shortcut | Player open, moving cover |
|---|---|---|
| **Windows** 11, virtual machine | 11 MB private | 87 MB |
| **macOS**, Mac mini | 17 MB, plus the small helper that reads Now Playing | not measured yet |
| **Linux**, laptop with Intel graphics | 8 MB | 95 MB, plus 51 MB of graphics memory |

With the player open at 60 frames a second and 1080p, the Linux laptop used 13% of one processor core (it has eight) and 7% of its built-in graphics. While it waits, Utage uses no measurable processor or graphics time on Linux and macOS.

**Why Linux looks higher in a system monitor.** Many monitors show 170 MB or more there. That number also counts files shared with other programs, above all the Mesa graphics driver, which runs inside each app that draws. The table shows Utage's fair share instead (PSS). Built-in graphics have no memory of their own, so pictures, letters and the screen's buffers sit in normal memory too; those are the 51 MB. The settings window with its live preview takes more than the player. About half a minute after you close everything, all of it is given back.

Measured in December 2026 on one machine each. The Windows, macOS and Linux figures come from each system's own counters, so compare them loosely.

## Privacy

There is no account, no tracking and no server of ours. To find lyrics and covers, Utage sends the song's title, artist, album and length to public services: lyric sources such as LRCLIB, LyricsPlus, BetterLyrics and KuGou, and the searches of Apple, YouTube Music and Deezer for covers. Moving covers come from the album's public Apple Music page. When the playing version does not match the album's length, the title is searched on YouTube and the start of a fingerprint of the video goes to [SponsorBlock](https://sponsor.ajay.app), whose data is under CC BY-NC-SA 4.0. Results are kept in a cache folder on your computer. Both kinds of lookup can be switched off in **Sources**. Once a day it asks GitHub whether there is a new version, unless you switch that off in **System**.

## Known limits

- Linux: made and tested on Hyprland. Other Wayland desktops and X11 have had less testing.
- The Mac version was tested on one Mac mini and the Windows version in a virtual machine. Please [report](https://github.com/YashMahawa/utage/issues) what looks wrong on yours.
- Japanese is spelled in Latin letters with the system's own dictionary: always on a Mac, on Windows when Japanese is among your languages (not tested yet). On Linux Japanese lyrics stay in Japanese.
- macOS shows one player at a time, the one in Control Center.
- Moving covers exist only for albums that have one on Apple Music. Windows N editions show the still cover, unless Microsoft's Media Feature Pack is installed.
- Lyrics come from other people's services. Some songs have none, or only line-by-line timing.
- Lo-fi and re-cut uploads without captions show the right cover, but their lyrics may be missing, because nothing says when each line is sung. You can still pick a source by hand and shift it.
- Romanised text is worked out by rules, so a word can come out differently from how a singer would write it.

## Building and testing

```sh
cmake -B build && cmake --build build -j4
cmake --build build --target romanisation-test && ctest --test-dir build
```

On Windows (Visual Studio with the Clang tools) use `cmake -B build -T ClangCL`; on a Mac run `packaging/mac/package.sh`. Both fetch the few libraries they need at fixed versions.

`tools/film` is the renderer behind the film above: it runs the real view on a scripted clock and mouse, and writes every frame.

## Credits

[SDL](https://libsdl.org), [FreeType](https://freetype.org), [HarfBuzz](https://harfbuzz.github.io), [FriBidi](https://github.com/fribidi/fribidi), [ICU](https://icu.unicode.org), [FFmpeg](https://ffmpeg.org) (in the Linux download, LGPL), [TweetNaCl](https://tweetnacl.cr.yp.to), [stb_image](https://github.com/nothings/stb) and Google Sans Flex ([OFL](assets/GoogleSansFlex-OFL.txt)). The lyric motion began in the author's fork of [Caelestia](https://github.com/caelestia-dots/shell).

The film's music was written for it, played on the free VSCO 2 Community Edition orchestra (CC0). The songs, lyrics and covers shown belong to their owners and appear only to show the app; Utage is not connected to them.

GPL-3.0. See [LICENSE](LICENSE).
