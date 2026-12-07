# Sonora Play

**AirPlay 2 audio receiver for Windows.** Stream music from your iPhone, iPad or Mac to your PC speakers.

> **Formerly ShairportQt.** Sonora Play is an independent continuation of
> [ShairportQt](https://github.com/Frank-Friemel/ShairportQt) by Frank Friemel, focused on Windows and AirPlay 2.
> If you were looking for ShairportQt, you're in the right place.

## Status

Sonora Play is in early development. Right now the code is ShairportQt 1.0.0.7 plus an experimental AirPlay 2 receiver.
The renaming and the Windows-specific work are in progress.

| Feature | State |
|---|---|
| AirPlay 1 (RAOP) audio | ✅ inherited from ShairportQt |
| AirPlay 2 audio (buffered AAC/ALAC, pairing, PTP timing) | 🧪 experimental, off by default |
| Remote control, track info and artwork | ✅ |
| Windows media overlay (SMTC) and toast notifications | ✅ |
| Platform | Windows 10/11 (x64, arm64) |

To turn on AirPlay 2, check "AirPlay 2 (experimental)" in the options dialog. Details are in
[doc/AirPlay2.md](doc/AirPlay2.md).

Linux code inherited from ShairportQt is still in the tree, but this project doesn't maintain or test it.

## Roadmap

- Security hardening of the network and audio parsers
- Rebranding from ShairportQt and a new installer
- Windows CI builds and GitHub releases
- Better sync and latency (PTP drift correction), WASAPI audio output
- AirPlay 2 together with password protection, and multi-room

## Installation

Download the latest version from the [Releases page](https://github.com/nrksu1tan/SonoraPlay/releases/latest).
Sonora Play needs 64-bit Windows 10 (version 1809 or later) or Windows 11. On Arm64 PCs the x64 build runs under
emulation.

- **Installer** (`SonoraPlay-<version>-setup.exe`, recommended): installs Sonora Play for all users in
  `C:\Program Files\Sonora Play` and needs administrator rights. It adds a Start menu shortcut and, if you want, a
  desktop icon and "start with Windows". It also adds Windows Firewall rules so that AirPlay senders can reach
  Sonora Play on private and domain networks. To update, run the new installer: it closes Sonora Play and keeps
  your settings.
- **Portable** (`SonoraPlay-<version>-win64.zip`): unzip it anywhere and run `SonoraPlay.exe`. The exe is
  self-contained and needs no other files. When Windows Firewall asks, allow access on private networks.

Sonora Play isn't code-signed, so Microsoft Defender SmartScreen may show "Windows protected your PC" the first time
you start the installer or the exe. Click **More info**, then **Run anyway**. Your browser may also warn that the
file isn't commonly downloaded. Each release lists the SHA-256 hashes of its files in `SHA256SUMS.txt`. To check
that a download is intact, compare it with the output of `Get-FileHash <file>` in PowerShell.

Your iPhone, iPad or Mac only finds Sonora Play if your PC's network is set to **Private** in the Windows network
settings. The firewall rules don't cover public networks.

To uninstall, use Settings > Apps. Your settings stay in your user profile and are used again if you reinstall.

## Building (Windows)

You'll need:

- Visual Studio 2022 or newer with the "Desktop development with C++" workload, which includes CMake and Ninja
- Git
- [Inno Setup](https://jrsoftware.org/isinfo.php) 6.3 or newer, only to build the installer

The dependencies come from [vcpkg](https://github.com/microsoft/vcpkg) and are linked statically: Qt 6 (`qtbase`),
OpenSSL, spdlog, sockpp, WinToast, GTest, and FFmpeg (`avcodec`, `swresample`) for AirPlay 2.

1. Clone vcpkg next to this repository, because the CMake presets look for it in `..\vcpkg`. Use a full clone, not
   `--depth 1`: `vcpkg.json` pins the dependency versions with a `builtin-baseline` commit.

   ```
   git clone https://github.com/microsoft/vcpkg ..\vcpkg
   ..\vcpkg\bootstrap-vcpkg.bat -disableMetrics
   ```

2. Open the "x64 Native Tools Command Prompt" or "Developer PowerShell" for Visual Studio in the repository folder,
   then configure and build:

   ```
   cmake --preset x64-Release
   cmake --build out\build\x64-Release
   ```

   The first configure builds Qt, FFmpeg, OpenSSL and the other dependencies, which takes an hour or more. vcpkg
   caches them, so later builds are fast. The result is `out\build\x64-Release\SonoraPlay.exe`, a single exe that
   needs no DLLs. You can also open the folder in Visual Studio and pick the `x64-Release` preset there.

   To save time, add `-DVCPKG_HOST_TRIPLET=x64-windows-static` to the first command. Otherwise vcpkg builds Qt a
   second time, as a dynamic host tool.

3. The unit tests are built for the Debug and Release build types, but not for the preset's default
   (RelWithDebInfo). To build and run them:

   ```
   cmake --preset x64-Release -DCMAKE_BUILD_TYPE=Release
   cmake --build out\build\x64-Release
   ctest --test-dir out\build\x64-Release --output-on-failure
   ```

4. To build the installer, pass the version to the Inno Setup compiler:

   ```
   "C:\Program Files (x86)\Inno Setup 6\ISCC.exe" /DAppVersion=1.2.3 installer\SonoraPlay.iss
   ```

   It writes `installer\Output\SonoraPlay-1.2.3-setup.exe`.

GitHub Actions builds and tests every push and pull request the same way (`.github/workflows/build.yaml`) and
publishes a release for every `v*` tag. [docs/RELEASING.md](docs/RELEASING.md) explains how to cut a release.

## Credits

Sonora Play is built on the work of these people and projects:

- **Frank Friemel**, author of [ShairportQt](https://github.com/Frank-Friemel/ShairportQt) and Shairport4w. Sonora Play
  is based on his code.
- **James Laird**, author of the original [Shairport](https://github.com/abrasive/shairport).
- **Adrien Toubiana** ([adrientoub](https://github.com/adrientoub)), author of the AirPlay 2 receiver
  ([ShairportQt PR #45](https://github.com/Frank-Friemel/ShairportQt/pull/45)).
- **Mike Brady** and the [Shairport Sync](https://github.com/mikebrady/shairport-sync) contributors, for the FairPlay
  setup replies (MIT License).
- **[maboroshin](https://github.com/maboroshin)**, for the Japanese translation.
- Third-party code included in this repository:
  - [cpp-httplib](https://github.com/yhirose/cpp-httplib) by Yuji Hirose (MIT)
  - [RapidJSON](https://github.com/Tencent/rapidjson) by Tencent and Milo Yip (MIT)
  - Apple's `dns_sd.h` (BSD-3-Clause)
- Libraries used at build time: Qt, OpenSSL, spdlog, sockpp, WinToast, FFmpeg and GoogleTest.

## License

GPL-3.0, the same license as ShairportQt. See [LICENSE](LICENSE). Some files carry their own MIT or BSD notices, which
are kept in the source.

AirPlay, iPhone, iPad and Mac are trademarks of Apple Inc. Sonora Play is not affiliated with or endorsed by Apple.
