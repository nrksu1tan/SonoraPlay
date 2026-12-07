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

## Building (Windows)

You'll need Visual Studio 2022 or newer with the "Desktop development with C++" workload, and
[vcpkg](https://github.com/microsoft/vcpkg) for these dependencies: Qt 6 (`qtbase`), OpenSSL, spdlog, sockpp,
WinToast, GTest, and FFmpeg (`avcodec`, `swresample`) for AirPlay 2.

Open the folder in Visual Studio as a CMake project and pick the `x64-Release` preset. Step-by-step build instructions
will follow.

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
