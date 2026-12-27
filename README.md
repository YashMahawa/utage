<h1 align="center"><img src="packaging/icon/png/256.png" width="128" alt=""><br>Utage</h1>

<p align="center">
  Lyrics for the whole screen.<br>
  Play a song anywhere, press one shortcut, and every word lights as it's sung.
</p>

<p align="center"><a href="https://utage.vexlor.dev"><b>utage.vexlor.dev</b></a></p>

<p align="center"><a href="https://utage.vexlor.dev/#film"><img src="website/assets/film.jpg" width="860" alt="Utage showing Blinding Lights with the words lighting as they are sung. Opens the film."></a><br><a href="https://utage.vexlor.dev/#film">Watch the 58-second film</a></p>

<p align="center">
  <a href="https://github.com/YashMahawa/utage/actions/workflows/ci.yml"><img src="https://github.com/YashMahawa/utage/actions/workflows/ci.yml/badge.svg" alt="CI"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0-15151B.svg" alt="GPL-3.0 license"></a>
  <img src="https://img.shields.io/badge/platform-linux-15151B.svg" alt="Linux">
</p>

Utage (宴, a feast with singing) follows whatever your computer is playing and turns it into a full-screen view: the cover, a clear glass player and the lyrics, in colours taken from the cover. It is a small native program with its own drawing engine. There is no web engine and no large toolkit inside.

**Linux works today.** Windows and macOS are next: the drawing code is shared, but the parts that talk to each system are not finished, so there is nothing to download for them yet.

## Install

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

- **Follows any player** your desktop knows about (MPRIS): Spotify, browsers, music apps.
- **Asks several lyric sources at once**, keeps the closest match in time and trims credits from the start.
- **Spells other scripts in Latin letters**: Hindi and other Indian languages, Japanese, Korean, Chinese, Thai, Russian, Greek and more. On by default, one switch to turn off.
- **Your own files**: put `Artist - Title.lrc` in `~/.config/utage/lyrics/`.

## What it uses

| | |
|---|---|
| Program | 1.7 MB, plus a 4 MB font. It uses the libraries your system already has |
| Memory while it waits | about 10 MB of its own share (PSS). Tools that also count shared system libraries (RSS) show up to 27 MB. Measured on Arch Linux, December 2026 |

## Privacy

There is no account, no tracking and no server of ours. To find lyrics and covers, Utage sends the song's title, artist, album and length to public services: lyric sources such as LRCLIB, LyricsPlus, BetterLyrics and KuGou, and Apple's and Deezer's search for covers. Results are kept in `~/.cache/utage`. Both kinds of lookup can be switched off in **Sources**.

## Known limits

- Made and tested on Hyprland. Other Wayland desktops and X11 have had less testing.
- Lyrics come from other people's services. Some songs have none, or only line-by-line timing.
- Romanised text is worked out by rules, so a word can come out differently from how a singer would write it.

## Building and testing

```sh
cmake -B build && cmake --build build -j4
cmake --build build --target romanisation-test && ctest --test-dir build
```

`tools/film` is the renderer behind the film above: it runs the real view on a scripted clock and mouse, and writes every frame.

## Credits

[SDL](https://libsdl.org), [FreeType](https://freetype.org), [HarfBuzz](https://harfbuzz.github.io), [FriBidi](https://github.com/fribidi/fribidi), [ICU](https://icu.unicode.org), [stb_image](https://github.com/nothings/stb) and Google Sans Flex ([OFL](assets/GoogleSansFlex-OFL.txt)). The lyric motion began in the author's fork of [Caelestia](https://github.com/caelestia-dots/shell).

Film music: "Neon" by [Scott Buckley](https://www.scottbuckley.com.au), [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/), shortened. The songs, lyrics and covers shown belong to their owners and appear only to show the app; Utage is not connected to them.

GPL-3.0. See [LICENSE](LICENSE).
