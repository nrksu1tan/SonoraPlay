# Releasing Sonora Play

Releases are built and published by GitHub Actions (`.github/workflows/build.yaml`) when a `v*` tag is pushed.
Nothing is built or uploaded by hand.

## Versions and tags

- Versions follow `X.Y.Z` (semantic versioning). A release is tagged `vX.Y.Z`.
- A tag with a suffix, such as `v1.3.0-beta.1` or `v1.3.0-rc.1`, becomes a GitHub pre-release. The in-app update
  check never offers pre-releases.
- A beta that the app should offer as an update is therefore a normal release (`vX.Y.Z`) whose notes say that
  it's a beta. 1.3.0 was one.
- The version in `CMakeLists.txt` (`project(<name> VERSION X.Y.Z ...)`) is the source of truth. The workflow fails
  if the tag doesn't match it: `v1.3.0` needs `VERSION 1.3.0` (or `1.3.0.0`). This keeps the version the app
  reports equal to the release tag. Otherwise the app would offer the same update forever.

## Where to bump the version

| File | What to change |
|---|---|
| `CMakeLists.txt` | `project(... VERSION X.Y.Z ...)`. Required, and checked by CI. |
| `vcpkg.json` | `"version": "X.Y.Z"`. Only metadata, but keep it in sync. |
| `app/Version.h` | The fallback numbers and string, used only by a build without CMake's definitions. |

The exe's version resource (`app/SonoraPlay.rc`), the About dialog and the update check take the version from
CMake (`PROJECT_VERSION`, see `app/Version.h`).

## Cutting a release

1. Make sure the latest build of `main` is green.
2. Bump the version in the files above, commit it to `main` (for example "Release 1.3.0") and push. Wait for CI.
   To say something above the generated notes, add `docs/release-notes/vX.Y.Z.md` (named after the tag) to the
   same commit. The app's "What's new" link opens the release page, so users read it.
3. Tag the commit and push the tag:

   ```
   git tag -a v1.3.0 -m "Sonora Play 1.3.0"
   git push origin v1.3.0
   ```

4. The workflow builds and tests the exe, builds the installer and the portable zip, and creates the GitHub
   release with automatically generated notes (the pull requests and commits since the previous tag). You can edit
   the notes on GitHub afterwards.
5. Smoke-test the published installer on a real PC: install, stream from an iPhone or Mac, check "start with
   Windows", update over the previous version, and uninstall.

If a job fails, fix the cause and use "Re-run failed jobs". If the release already exists, the release job replaces
its files. Never move or reuse a tag once its release has been published, because users may have seen it. Publish
`X.Y.(Z+1)` instead.

## Release files

| File | Contents |
|---|---|
| `SonoraPlay-X.Y.Z-setup.exe` | Inno Setup installer (per-machine, x64) |
| `SonoraPlay-X.Y.Z-win64.zip` | Portable version: `SonoraPlay.exe`, `LICENSE.txt`, `README.md` |
| `SHA256SUMS.txt` | SHA-256 hashes of the two files above, in `sha256sum` format |

For a pre-release, `X.Y.Z` in the names is the full version, for example `SonoraPlay-1.3.0-beta.1-setup.exe`.
The update check relies on these names, so don't change them without changing the app.

Builds of branches and pull requests produce the same files as workflow artifacts (`packages` and
`SonoraPlay.exe`), with the version `X.Y.Z-ci.<run number>`. They're kept for 30 days.

## Update check

The app looks for updates with an unauthenticated request:

```
GET https://api.github.com/repos/nrksu1tan/SonoraPlay/releases/latest
Accept: application/vnd.github+json
X-GitHub-Api-Version: 2022-11-28
User-Agent: SonoraPlay/<own version>
```

GitHub rejects requests without a `User-Agent` header. The response is the newest published release that isn't a
draft or a pre-release, or 404 if there's none. The app uses these fields:

- `tag_name`, such as `"v1.3.0"`. Ignore the response unless it matches `^v(\d+)\.(\d+)\.(\d+)$`. Compare the three
  numbers with the app's own version numerically, not as strings (1.10.0 is newer than 1.9.0). The app's own
  version should come from `PROJECT_VERSION`, which CI keeps equal to the tag.
- `html_url`: the release page, to open in the browser. Portable installs should just do this.
- `assets[]`: each has a `name`, `browser_download_url`, `size` and `digest` (`"sha256:<hex>"`). The installer is the
  asset named `SonoraPlay-X.Y.Z-setup.exe`.
- `body`: the release notes in Markdown, if the app wants to show them.

Unauthenticated requests are limited to 60 an hour per IP address, which other programs on the same network share.
Check at most once a day (plus when the user asks), and treat every failure (network error, 403 or 429 for the rate
limit, 404, unexpected JSON) as "no update", without bothering the user.

### The update in one click

The app (`app/Updater.cpp`, `MainDlg::OfferUpdate` and the functions after it) updates itself:

1. When the check finds a new version, a banner offers it: **Update**, **Remind me later** (`UpdateRemindAfter`: a day
   later), **Skip this version** (`UpdateSkippedVersion`: until a newer one). "Check for updates" always offers it.
2. Meanwhile, the release's file is downloaded to `%TEMP%\SonoraPlay-update`: the setup for an installed copy (its
   uninstaller `unins000.exe`/`.dat` is next to the exe), the zip for a portable one. Only https URLs of `github.com`
   and `*.githubusercontent.com` are followed. The file's SHA-256 has to match its line in `SHA256SUMS.txt` of the
   same release; a signed app also requires the same Authenticode publisher.
3. **Update** waits until nothing has played for 10 seconds (paused, stopped, or no sender): the music is never
   interrupted. "Install now" (banner, tray) doesn't wait.
4. Then:
   - setup: it's started (not with "runas": Inno Setup elevates itself, so the restart with `runasoriginaluser`
     runs without administrator rights) with
     `/SILENT /SUPPRESSMSGBOXES /NORESTART /SP- /relaunch=1 /readyfile="<%TEMP%\SonoraPlay-update\setup-ready>"`
     and `/relaunchargs="-config=x --background"` if needed. Windows asks for administrator rights now. Once Setup
     runs with them, it writes the ready file (`InitializeSetup`), the app quits, Setup installs and starts it again.
     If the setup ends without the file (the user said no), the update is offered again.
   - portable: the new exe has been taken out of the zip (`tar.exe`), checked (product name, version, signature) and
     put in place of the running one (renamed to `SonoraPlay.exe.old`) when **Update** was clicked; the app quits and
     `main()` starts the new exe with the same arguments.
5. After the start the app says "Sonora Play has been updated" and removes the downloads and the old exe.

The setup's version resource has to say "Sonora Play" and the release's version, like the exe of the zip. A signed app
only takes an update signed by the same publisher; once the releases are signed, they have to stay signed.

The older way still works for scripts: `/SILENT /SUPPRESSMSGBOXES /NORESTART /SP- /relaunch=1` closes a running app
(after 10 seconds), installs and starts it again.

To test the update with a build of the current version, pretend an older one:
`set SONORAPLAY_TEST_VERSION=1.0.0` before starting the exe. Use a copy in a folder of its own and `-config=updatetest`:
a portable copy replaces its own exe.

## Installer details

`installer/SonoraPlay.iss` relies on these names. Keep them in sync with the app:

| Name | Value | Shared with |
|---|---|---|
| `AppId` | `{19D286A2-4128-4B03-9748-726D295D8D17}` | Windows (upgrades, Apps & features). Never change it. |
| `AppMutexName` | `SonoraPlay_AppMutex` (also `Global\SonoraPlay_AppMutex`) | Mutexes the app creates at startup. The installer uses them to detect and close a running app. |
| `AutostartValueName` | `SonoraPlay` under `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` | The app's "start with Windows" option (`AppSettings::GetAutostartName`) |
| `AppUserModelID` | `SonoraPlay.SonoraPlay` | The AppUserModelID the app gives WinToast |
| `ToastShortcutName` | `Sonora Play` | The per-user Start menu shortcut WinToast creates. Removed on uninstall. |
| `FirewallRuleName` | `Sonora Play` | Inbound TCP and UDP rules for the exe on private and domain networks, removed on uninstall |

The uninstaller never deletes the user's settings: the config file in the user profile and `HKCU\Software\<app>`.

The installer and the exe aren't code-signed, so SmartScreen warns about them (see README.md).

## CI and the dependency cache

The workflow runs on `windows-latest`. It loads the MSVC environment with `vcvars64.bat` and clones vcpkg next to
the repository at the `builtin-baseline` commit from `vcpkg.json`. It builds the dependencies with the
`x64-windows-static-release` triplet, which is a release-only `x64-windows-static`, as both target and host triplet.
This way Qt is built once. Then it configures the `x64-Release` preset with `CMAKE_BUILD_TYPE=Release` instead of the preset's
RelWithDebInfo, builds, runs `ctest`, and checks with `dumpbin` that the exe only imports DLLs
that ship with Windows.

The compiled dependencies are kept in a vcpkg binary cache: the `files` provider writes to a directory that
`actions/cache` saves and restores.

- Restore picks the newest cache entry with the same triplet and MSVC version, preferring the same baseline and
  `vcpkg.json`. vcpkg names each archive after its ABI hash, so an entry that doesn't fit is never used by mistake.
  Only the packages whose hash changed are rebuilt.
- After a successful configure, archives that weren't used are deleted. A new cache entry is saved only if the set of
  archives changed. This also happens when the configure step fails or times out, so a long first build keeps its
  progress.
- Without a cache, a build takes 1.5 to 3 hours: after a change of the vcpkg baseline that touches Qt, or when the
  runner image gets a new MSVC version. With the cache it takes a few minutes plus the app build.
- To start from scratch, delete the `vcpkg-*` entries under Actions > Caches on GitHub.

To update the dependencies, change `builtin-baseline` in `vcpkg.json`, for example with
`..\vcpkg\vcpkg x-update-baseline` after a `git pull` in `..\vcpkg`.
