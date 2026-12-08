<p align="center">
  <img src="res/SonoraPlay.png" width="104" alt="">
</p>

<h1 align="center">Sonora Play</h1>

<p align="center">
  <b>Free AirPlay 2 receiver for Windows 10 and 11.</b><br>
  Turn your PC into an AirPlay speaker: play music from your iPhone, iPad or Mac on the speakers of your computer.
</p>

<p align="center">
  by <a href="https://github.com/nrksu1tan"><b>Nursultan</b></a>
</p>

<p align="center">
  <a href="https://github.com/nrksu1tan/SonoraPlay/actions/workflows/build.yaml"><img src="https://github.com/nrksu1tan/SonoraPlay/actions/workflows/build.yaml/badge.svg" alt="Build"></a>
  <img src="https://img.shields.io/badge/Windows-10%20%7C%2011-0078D4" alt="Windows 10 | 11">
  <img src="https://img.shields.io/badge/AirPlay-1%20%2B%202-555555" alt="AirPlay 1 + 2">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0-blue" alt="GPL-3.0"></a>
</p>

<p align="center">
  <a href="https://github.com/nrksu1tan/SonoraPlay/releases/latest"><b>Download</b></a> ·
  <a href="#getting-started">Getting started</a> ·
  <a href="#features">Features</a> ·
  <a href="#faq">FAQ</a> ·
  <a href="#troubleshooting">Troubleshooting</a> ·
  <a href="#building">Building</a> ·
  <a href="README.ru.md">Русский</a>
</p>

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/images/main-dark.png">
    <img src="docs/images/main-light.png" width="860" alt="The main window of Sonora Play: a turntable with the album art on the record, the track and the controls next to it">
  </picture>
</p>

**Sonora Play is a free, open-source AirPlay receiver for Windows.** Windows can't receive AirPlay by itself: with
Sonora Play, your PC shows up in the AirPlay list of your iPhone like any AirPlay speaker. Pick it, and the sound
comes out of your computer: from Apple Music, Spotify, YouTube, podcasts or any other app. The album art turns on a
record while the track plays, and you control the playback from the PC, the keyboard or the Windows media overlay.

It supports AirPlay 2 and AirPlay 1, lossless ALAC, and needs nothing but one small app: no iTunes, no account, no ads.

> Coming from **ShairportQt**? Sonora Play is its successor and takes over its settings, see [History](#history).

## Getting started

1. [Download](https://github.com/nrksu1tan/SonoraPlay/releases/latest) and run `SonoraPlay-<version>-setup.exe`.
2. Start Sonora Play. It waits in the tray for a connection.
3. On your iPhone or iPad, open **Control Center**, tap the AirPlay icon on the music controls and choose your PC.
   On a Mac, choose it under **Control Center > Sound**, or with the AirPlay button of the app.

The PC appears under its own name, or as "Sonora Play" if its name is a generic one like `DESKTOP-1A2B3C`. You can
rename it in **Settings > Receiver**.

Your iPhone and your PC have to be in the same network, and Windows has to treat that network as **private**. See
[Troubleshooting](#troubleshooting) if the PC doesn't show up.

## Features

**Streaming**

- AirPlay 2 and AirPlay 1, from iPhone, iPad and Mac
- Lossless ALAC up to 48 kHz / 24-bit, and AAC
- With AirPlay 2, the music goes on after a call, Siri or a notification
- Title, artist, album and cover of the track
- Play, pause, skip and volume from the PC, which control the playback on your iPhone
- An optional password (AirPlay 1)

**Sound**

- Audio output through WASAPI, with an exclusive (bit-perfect) mode that bypasses the Windows mixer
- Latency presets, from the quickest reaction to the most stable playback on a weak Wi-Fi
- A 10-band equalizer with presets and a preamp, crossfeed for headphones and volume leveling

**Windows**

- The track and the controls in the Windows media overlay and on the lock screen
- The media keys and the volume keys of your keyboard control the iPhone
- A mini player in a corner of the screen, above all windows
- Tray icon, notifications about new tracks, start with Windows
- Light and dark theme, following Windows or chosen by you
- Settings in the style of Windows 11, with a search and an explanation for every setting
- One exe without extra runtimes. Sonora Play tells you when a new version is out.
- English and Russian. German, Spanish, Catalan and Japanese cover the older parts of the app.

<table>
  <tr>
    <td width="55%">
      <picture>
        <source media="(prefers-color-scheme: dark)" srcset="docs/images/settings-dark.png">
        <img src="docs/images/settings-light.png" alt="The settings: sections on the left, cards on the right, and the explanation of the exclusive mode">
      </picture>
    </td>
    <td width="45%">
      <picture>
        <source media="(prefers-color-scheme: dark)" srcset="docs/images/mini-dark.png">
        <img src="docs/images/mini-light.png" alt="The mini player: cover, track, previous, play/pause, next">
      </picture>
      <p>
        <b>Settings</b>: every setting has a <code>?</code> with what it does, why and when to change it.<br><br>
        <b>Mini player</b>: drag it into any corner, double-click it to open the main window, right-click it to hide it.
      </p>
    </td>
  </tr>
</table>

## Installation

Sonora Play needs 64-bit Windows 10 (version 1809 or later) or Windows 11. On Arm64 PCs the x64 build runs under
emulation. Download it from the [Releases page](https://github.com/nrksu1tan/SonoraPlay/releases/latest):

| File | What it is |
|---|---|
| `SonoraPlay-<version>-setup.exe` | **The installer (recommended).** A regular Windows setup: installs Sonora Play for all users in `C:\Program Files\Sonora Play`, adds it to the Start menu, opens the Windows Firewall for it on private networks and can start it with Windows. To update, run the setup of the new version: your settings stay. |
| `SonoraPlay-<version>-win64.zip` | **Portable.** Unzip it anywhere and run `SonoraPlay.exe`. When Windows Firewall asks, allow access on private networks. |
| `SHA256SUMS.txt` | The SHA-256 hashes of both files. Compare them with `Get-FileHash <file>` in PowerShell. |

Until the releases are code-signed (see [Code signing policy](#code-signing-policy)), Microsoft Defender SmartScreen
may show "Windows protected your PC" the first time: click **More info**, then **Run anyway**.

Updates install themselves after one click, see [How do I update?](#how-do-i-update)

To uninstall, use **Settings > Apps** in Windows. Your settings stay in `%APPDATA%\Sonora Play` and are used again if
you install Sonora Play later.

## Keyboard

| Keys | In the main window |
|---|---|
| <kbd>Ctrl</kbd> + <kbd>,</kbd> | Settings |
| <kbd>Ctrl</kbd> + <kbd>E</kbd> | Sound and equalizer |
| <kbd>Ctrl</kbd> + <kbd>Shift</kbd> + <kbd>M</kbd> | Mini player |
| <kbd>Ctrl</kbd> + <kbd>M</kbd> | Minimize to the tray |
| <kbd>F1</kbd> | About |
| <kbd>F10</kbd> or right-click | The menu |
| <kbd>Ctrl</kbd> + <kbd>Q</kbd> | Quit (closing the window keeps Sonora Play in the tray) |

The media keys (play/pause, next, previous) and the volume keys control the iPhone while it's connected, in any app.

## FAQ

### How do I AirPlay from my iPhone to a Windows PC?

Install Sonora Play on the PC and start it. On the iPhone, open Control Center, tap the AirPlay icon of the music
controls and choose the PC. Both have to be in the same Wi-Fi or network. See [Getting started](#getting-started).

### Does Windows 10 or Windows 11 support AirPlay?

Not by itself: Windows has no AirPlay receiver. Sonora Play adds one, for audio from the iPhone, iPad and Mac.

### Can I use my PC or laptop as an AirPlay speaker?

Yes, that's what Sonora Play does. The sound plays on whatever your PC plays on: its speakers, headphones, a USB DAC
or an amplifier connected by HDMI or optical.

### Does it support AirPlay 2?

Yes, AirPlay 2 is on by default, with AirPlay 1 for older devices. With AirPlay 2 the audio is buffered, so playback
keeps going through a weak Wi-Fi, a phone call or a notification.

### Is the sound lossless?

Apple Music and other apps send ALAC (lossless) or AAC over AirPlay. Sonora Play decodes ALAC without loss and, in its
exclusive mode, sends the audio to your sound card past the Windows mixer.

### Can I mirror my iPhone screen or play videos on the PC?

No, Sonora Play is for audio. The sound of videos (YouTube and others) plays through it, the picture stays on the
iPhone.

### Is Sonora Play free? Is it safe?

It's free and open source (GPL-3.0): every line of code is in this repository, and every release is built by GitHub
Actions from it. Sonora Play has no ads, no account and no tracking, see [Privacy](#privacy).

### How is it different from Shairport4w, ShairportQt or AirServer?

Shairport4w and ShairportQt are its predecessors: Sonora Play continues ShairportQt with AirPlay 2, a new interface,
sound settings and updates in one click. AirServer is a paid app which also mirrors screens; Sonora Play is free and
does audio.

### How do I update?

Sonora Play looks for a new version once a day. When there is one, a banner offers it: **Update** downloads it in the
background and installs it as soon as no music plays, then Sonora Play starts again by itself. **Remind me later**
asks again in a day, **Skip this version** waits for the next one.

## Troubleshooting

<details>
<summary><b>My iPhone doesn't show the PC in the AirPlay list</b></summary>

- The iPhone and the PC have to be in the same network. Guest networks often keep devices apart.
- In Windows, open **Settings > Network & internet**, choose your connection and set it to **Private network**. On a
  public network, Windows Firewall blocks AirPlay.
- The portable version: when Windows Firewall asked for access, it has to be allowed on private networks. Check
  **Windows Security > Firewall & network protection > Allow an app through firewall**.
- In **Settings > Receiver > Service Discovery**, try the other option. "Apple Bonjour" needs the Bonjour service,
  which comes with iTunes, for example.
- A VPN on the PC or on the iPhone can hide the devices from each other.

</details>

<details>
<summary><b>The sound stutters or drops out</b></summary>

Choose **Stable** under **Settings > Sound > Latency**. A PC connected by cable and an iPhone on 5 GHz Wi-Fi help, too.
With AirPlay 2 the sound is buffered ahead, so keep it on in **Settings > Receiver**.

</details>

<details>
<summary><b>The playback stops when a call comes in</b></summary>

That's AirPlay 1. With AirPlay 2, iOS keeps the connection during calls, Siri and notifications. AirPlay 2 is on by
default, but it doesn't work while a password is set: remove the password in **Settings > Receiver**.

</details>

<details>
<summary><b>Where are the settings and the log?</b></summary>

The settings are in `%APPDATA%\Sonora Play\config.json`. The password and the AirPlay 2 key are encrypted for your
Windows account. With **Settings > System > Write a log file**, Sonora Play writes `SonoraPlay.log` to your user
folder. The button next to it opens the folder. Please attach the log to bug reports.

</details>

## Privacy

Sonora Play doesn't collect, store or send any information about you or your PC.

- The audio and the track information (title, artist, album, cover) go only between your devices in your network.
- Once a day, Sonora Play asks github.com for the latest release. When you click **Update**, it downloads the new
  version from github.com. These requests carry nothing but the usual data of a web request (your IP address and
  "SonoraPlay" as the user agent). You can switch them off in **Settings > System**.
- Nothing else goes over the internet. The settings stay in `%APPDATA%\Sonora Play` on your PC.

## Code signing policy

Free code signing provided by [SignPath.io](https://about.signpath.io), certificate by
[SignPath Foundation](https://signpath.org).

- Releases are built by GitHub Actions from this repository (`.github/workflows/build.yaml`). Only release builds of
  tags are signed, and each signing request is approved by hand.
- Committers and reviewers: [Nursultan](https://github.com/nrksu1tan)
- Approvers: [Nursultan](https://github.com/nrksu1tan)
- Signed files show "SignPath Foundation" as the publisher. The process is described in
  [docs/CODE_SIGNING.md](docs/CODE_SIGNING.md).

## Building

You'll need Visual Studio 2022 or newer with the "Desktop development with C++" workload (it includes CMake and Ninja),
Git, and [Inno Setup](https://jrsoftware.org/isinfo.php) 6.3 or newer for the installer. The dependencies come from
[vcpkg](https://github.com/microsoft/vcpkg) and are linked statically: Qt 6 (`qtbase`), OpenSSL, spdlog, sockpp,
WinToast, GoogleTest, and FFmpeg (`avcodec`, `swresample`) for AirPlay 2.

1. Clone vcpkg next to this repository, where the CMake presets look for it. Use a full clone, not `--depth 1`, because
   `vcpkg.json` pins the versions with a `builtin-baseline` commit.

   ```
   git clone https://github.com/microsoft/vcpkg ..\vcpkg
   ..\vcpkg\bootstrap-vcpkg.bat -disableMetrics
   ```

2. In a "Developer PowerShell for Visual Studio" in the repository folder, configure and build:

   ```
   cmake --preset x64-Release
   cmake --build out\build\x64-Release
   ```

   The first configure builds Qt, FFmpeg, OpenSSL and the rest, which takes an hour or more. vcpkg caches them, so
   later builds are quick. To save time, add `-DVCPKG_HOST_TRIPLET=x64-windows-static` to the first command: otherwise
   vcpkg builds Qt a second time as a host tool. The result is `out\build\x64-Release\SonoraPlay.exe`, which needs no
   DLLs.

3. Run the tests: `SonoraPlayTest` (protocols, audio, network) and `SonoraPlayUiTest` (settings, windows, texts,
   theme).

   ```
   ctest --test-dir out\build\x64-Release --output-on-failure
   ```

4. Build the installer:

   ```
   "C:\Program Files (x86)\Inno Setup 6\ISCC.exe" /DAppVersion=1.2.3 installer\SonoraPlay.iss
   ```

   It writes `installer\Output\SonoraPlay-1.2.3-setup.exe`.

`SonoraPlay.exe --ui-preview=<folder>` renders all windows in light and dark, English and Russian, to PNG files
(the screenshots above come from it). `--export-icon=<folder>` writes the app icon.

GitHub Actions builds and tests every push the same way and publishes a release for every `v*` tag, see
[docs/RELEASING.md](docs/RELEASING.md).

### Project layout

| Folder | Contents |
|---|---|
| `app/` | The application: main window, settings, tray, system integration |
| `app/ui/` | The look: theme, style, controls, turntable, mini player, icons (all drawn in code) |
| `app/localization/` | The texts in all languages |
| `lib/` | AirPlay 1 (RAOP) and AirPlay 2, audio decoding, WASAPI output, sound processing |
| `test/`, `test/ui/` | Unit tests and UI tests (GoogleTest) |
| `installer/` | The Inno Setup script |
| `docs/` | AirPlay 2 notes, release process |

## Contributing

Bug reports and pull requests are welcome. For a bug, describe your Windows version, the sending device and app, and
attach `SonoraPlay.log` (see [above](#troubleshooting)). Please keep pull requests focused, and make sure that both
test programs pass.

## History

Sonora Play is made by [Nursultan](https://github.com/nrksu1tan). It started in 2026 as a continuation of
[ShairportQt](https://github.com/Frank-Friemel/ShairportQt) by Frank Friemel, a Qt port of Shairport4w, and has
grown into an app of its own: AirPlay 2 by default, audio output through WASAPI, sound processing, a new interface,
the installer and the releases. The repository keeps the full history, so the commits of ShairportQt are part of it.

If you used ShairportQt: Sonora Play takes over its settings and its "start with Windows" entry the first time it
starts. Don't run both at the same time, because they would share the same AirPlay identity.

## Credits

- **[Nursultan](https://github.com/nrksu1tan)**, author and maintainer of Sonora Play
- **Frank Friemel**, author of [ShairportQt](https://github.com/Frank-Friemel/ShairportQt) and Shairport4w, on whose
  code Sonora Play is based
- **James Laird**, author of the original [Shairport](https://github.com/abrasive/shairport)
- **Adrien Toubiana** ([adrientoub](https://github.com/adrientoub)), author of the AirPlay 2 receiver
  ([ShairportQt PR #45](https://github.com/Frank-Friemel/ShairportQt/pull/45))
- **Mike Brady** and the [Shairport Sync](https://github.com/mikebrady/shairport-sync) contributors, for the FairPlay
  setup replies (MIT License)
- **[maboroshin](https://github.com/maboroshin)**, for the Japanese translation
- Code included in this repository: [cpp-httplib](https://github.com/yhirose/cpp-httplib) by Yuji Hirose (MIT),
  [RapidJSON](https://github.com/Tencent/rapidjson) by Tencent and Milo Yip (MIT), Apple's `dns_sd.h` (BSD-3-Clause)
- Libraries: Qt, OpenSSL, spdlog, sockpp, WinToast, FFmpeg and GoogleTest

## License

[GPL-3.0](LICENSE), like ShairportQt. Some files carry their own MIT or BSD notices, which are kept in the source.

AirPlay, iPhone, iPad and Mac are trademarks of Apple Inc. Sonora Play is not affiliated with or endorsed by Apple.
