# Code signing

Releases are signed for free by [SignPath.io](https://about.signpath.io) with a certificate of the
[SignPath Foundation](https://signpath.org), which signs open source projects at no cost. Signed files show
"SignPath Foundation" as the publisher. Windows SmartScreen then knows who made the file, and the warning
"Windows protected your PC" goes away once the certificate has enough reputation, which a widely used shared certificate
like this one usually has.

The workflow is ready (`.github/workflows/build.yaml`). It signs nothing until the repository has the SignPath settings
below, so builds work the same without them.

## How it works

For a `v*` tag, once the settings exist:

1. The workflow builds and tests `SonoraPlay.exe` as usual and uploads it as an artifact.
2. **Sign exe** sends it to SignPath with the artifact configuration `exe`. SignPath checks that the request comes from
   this repository's GitHub Actions run, and waits for an approver to approve it in the SignPath web app (up to an
   hour, then the job fails). The workflow then checks the signature (`Get-AuthenticodeSignature`) and uses the signed exe.
3. The installer is built with the signed exe inside, and signed the same way (artifact configuration `installer`).
4. The portable zip is made with the signed exe, `SHA256SUMS.txt` is computed from the signed files, and the release
   is published.

Branch builds, pull requests and `main` are never signed.

The app's update in one click checks the signature: a signed Sonora Play only installs an update that is signed by the
same publisher (see `Updater::SignatureAcceptable`). Until the first signed release, the SHA-256 checksum of the
release is the check.

## Setting it up

These steps need the maintainer's accounts, so they can't be automated.

1. **Requirements of the SignPath Foundation.** They're met by the repository as it is: an OSI-approved license
   (GPL-3.0), no proprietary components, a public repository, builds by GitHub Actions, a description of the app on the
   download page (the README), and the [code signing policy](../README.md#code-signing-policy) and
   [privacy](../README.md#privacy) sections of the README. Turn on multi-factor authentication for your GitHub account;
   SignPath requires it for everyone in the project.
2. **Apply** at <https://signpath.org/apply> with the repository URL. The review takes a few days to a few weeks.
3. **When it's approved**, SignPath creates an organization and a project for Sonora Play. In the SignPath web app:
   - Under *Trusted build systems*, connect the GitHub.com build system to the project (it's predefined).
   - In the project, add the artifact configurations `exe` and `installer`: paste the files from
     `.signpath/artifact-configurations/` (`exe.xml`, `installer.xml`). They only allow a file named `SonoraPlay.exe` /
     `SonoraPlay-*-setup.exe` with the product name "Sonora Play" and the version of the release.
   - Check the slugs of the project (`SonoraPlay`) and the signing policy (`release-signing`). If they differ, set the
     repository variables `SIGNPATH_PROJECT_SLUG` and `SIGNPATH_SIGNING_POLICY_SLUG` below.
   - Create a CI user (or an API token for your user) that may submit signing requests.
4. **In the GitHub repository**, *Settings > Secrets and variables > Actions*:
   - secret `SIGNPATH_API_TOKEN`: the API token from step 3
   - variable `SIGNPATH_ORGANIZATION_ID`: the ID of the SignPath organization (in its URL and settings)
   - optional variables `SIGNPATH_PROJECT_SLUG` and `SIGNPATH_SIGNING_POLICY_SLUG`
5. **Release** as usual (docs/RELEASING.md). When the workflow reaches *Sign exe*, approve the request in the SignPath
   web app (it also sends an email), then the same for *Sign installer*.

To pause signing, delete the variable `SIGNPATH_ORGANIZATION_ID`. Careful: a signed Sonora Play only installs updates
signed by the same publisher, so once releases are signed, an unsigned release can't be installed by the update in one
click (people would have to download it themselves).

## Without SignPath

- A certificate of your own costs money (an OV certificate on a hardware token, or Azure Trusted Signing at about
  $10 a month), and a new certificate starts without reputation, so SmartScreen keeps warning for a while.
- A self-signed certificate doesn't help: Windows doesn't trust it.
- The Microsoft Store signs the apps it distributes (registration is free for individual developers), but it needs an
  MSIX package: a separate project.
