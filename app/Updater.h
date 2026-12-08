#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

//
// The update in one click. Downloads the file of a release from GitHub in the background (the installer, or the zip
// for a portable copy), checks it against the release's SHA256SUMS.txt (and its signature, if this exe is signed)
// and keeps it in %TEMP%\SonoraPlay-update. Installing it is a separate step (StartInstaller / ReplacePortableExe),
// done by MainDlg when the user clicks "Update".
// Only https URLs of github.com and githubusercontent.com are followed.
//
class Updater
{
public:
    enum class Kind
    {
        Installer,      // installed with the setup: the update is the setup of the new version
        Portable        // the zip: the exe is replaced
    };

    enum class Result
    {
        Ok,
        DownloadFailed,
        ChecksumFailed,
        SignatureFailed,
        Cancelled
    };

    struct Package
    {
        Kind            kind{ Kind::Installer };
        std::string     version;
        std::wstring    path;           // the downloaded file
        std::string     sha256;         // its checksum (lowercase hex, of SHA256SUMS.txt): to check it again before it's run
    };

    // both are called on the updater's thread
    using Progress = std::function<void(int64_t received, int64_t total)>;
    using Done = std::function<void(Result result, const Package& package)>;

    Updater(Progress progress, Done done);
    ~Updater();

    Updater(const Updater&) = delete;
    Updater& operator=(const Updater&) = delete;

    // downloads the release of the version for this copy (in the background); false: a download is running already
    bool Download(const std::string& version, Kind kind);

    // the version being downloaded, or downloaded (empty: none)
    std::string Version() const;
    bool IsBusy() const noexcept;

    // stops a running download and joins the thread (the callbacks aren't called afterwards)
    void Cancel() noexcept;

    //
    // the parts (also used by the tests)
    //

    // installed with the setup (its uninstaller is next to the exe), or portable
    static Kind KindOf(const std::wstring& exePath);

    // "1.2.0", "1.3.0-beta.1": digits, dots, a suffix of letters, digits, dots and hyphens
    static bool IsValidVersion(const std::string& version);

    // SonoraPlay-1.2.0-setup.exe, SonoraPlay-1.2.0-win64.zip (the names CI gives the files, see docs/RELEASING.md)
    static std::string AssetName(Kind kind, const std::string& version);

    // https://github.com/<owner>/<repo>/releases/download/v<version>/<asset>
    static std::wstring AssetUrl(const std::string& version, const std::string& asset);

    // https, and github.com or a host of githubusercontent.com: splits it into host and path (with the query)
    static bool IsAllowedUrl(const std::wstring& url, std::wstring* host = nullptr, std::wstring* path = nullptr);

    // the checksum of the file in a SHA256SUMS.txt ("<64 hex>  <name>" or "<64 hex> *<name>"), lowercase
    static std::optional<std::string> FindChecksum(const std::string& sums, const std::string& fileName);

    // SHA-256 of a file, lowercase hex (empty: unreadable)
    static std::string Sha256OfFile(const std::wstring& path);

    // the publisher of a validly signed file (Authenticode), nullopt if it isn't signed or the signature is invalid
    static std::optional<std::wstring> SignerOf(const std::wstring& path);

    // Authenticode: not signed, validly signed, or a signature that doesn't verify (or can't be checked)
    enum class Signature
    {
        None,
        Valid,
        Invalid
    };
    static Signature SignatureOf(const std::wstring& path, std::wstring* signer = nullptr);

    // a file may replace this app: if the reference (the running exe) is signed, the file must be signed by the same
    // publisher; if the reference's signature doesn't verify, nothing is accepted
    static bool SignatureAcceptable(const std::wstring& file, const std::wstring& reference);

    // the version resource says "Sonora Play" and the version (the setup and the exe of a release)
    static bool IsSonoraPlay(const std::wstring& file, const std::string& version);

    // The arguments of an update with the setup (see docs/RELEASING.md): it writes the ready file once it runs with
    // administrator rights (then the app quits), waits for the app to quit, installs and starts it again (with
    // relaunchArguments, e.g. "-config=x --background")
    static std::wstring InstallerArguments(const std::wstring& readyFile, const std::wstring& relaunchArguments = {});

    // the ready file of InstallerArguments: %TEMP%\SonoraPlay-update\setup-ready
    static std::wstring SetupReadyFile();

    // Starts the setup. Not with "runas": Inno Setup asks for administrator rights itself and keeps the original
    // process, which starts the app again without them. The process handle is returned (to be closed by the caller).
    static bool StartInstaller(const std::wstring& installer, const std::wstring& arguments, void*& process, unsigned long& error);

    // the started setup has ended (e.g. the user said no to Windows)
    static bool HasEnded(void* process) noexcept;
    static void CloseProcess(void*& process) noexcept;

    // a portable copy: takes SonoraPlay.exe out of the zip, checks it and puts it in place of the running exe
    // (renamed to <exe>.old, removed with CleanUp at the next start)
    static bool ReplacePortableExe(const std::wstring& zip, const std::wstring& exePath, const std::string& version, std::wstring& error);

    // what an update leaves behind: <exe>.old and the downloads
    static void CleanUp(const std::wstring& exePath) noexcept;

    // %TEMP%\SonoraPlay-update
    static std::wstring DownloadFolder();

private:
    void Run(std::string version, Kind kind) noexcept;
    bool Fetch(const std::wstring& url, size_t maxSize, std::string* body, const std::wstring* file,
        const std::string* expectedSha256, bool& checksumMismatch);
    void SetRequest(void* request);
    bool Stopped() const noexcept;

    const Progress          m_progress;
    const Done              m_done;
    mutable std::mutex      m_mtx;
    std::thread             m_thread;
    std::atomic_bool        m_busy{ false };
    std::atomic_bool        m_cancel{ false };
    std::string             m_version;
    void*                   m_request{ nullptr };   // HINTERNET of the running request (guarded by m_mtx)
};
