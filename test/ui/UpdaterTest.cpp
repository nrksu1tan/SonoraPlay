#include <gtest/gtest.h>

#include "Updater.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

using Kind = Updater::Kind;

namespace
{
    std::wstring W(const QString& text)
    {
        return text.toStdWString();
    }

    void Touch(const QString& path, const QByteArray& content = "x")
    {
        QFile file(path);
        ASSERT_TRUE(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write(content);
    }

    std::wstring ThisExe()
    {
        wchar_t exe[MAX_PATH * 2]{};
        ::GetModuleFileNameW(nullptr, exe, MAX_PATH * 2);
        return exe;
    }
}

TEST(Updater, ValidVersions)
{
    for (const char* version : { "1.2.0", "10.0.12", "1.3.0-beta.1", "2.0.0-rc.2", "0.0.1" })
    {
        EXPECT_TRUE(Updater::IsValidVersion(version)) << version;
    }
}

TEST(Updater, InvalidVersionsAreRefused)
{
    // (the version comes from the network: it ends up in a URL and a file name)
    for (const char* version : { "", "1", "1.2", "1.2.3.4", "v1.2.0", "1.2.0-", "1.2.0/../x", "1.2.0?x=1", "1..2.0",
        "1.2.0 ", "1.2.0-beta 1", "1.2.0-..\\x", "a.b.c", "1.2.0#", "1.2.0-beta/1" })
    {
        EXPECT_FALSE(Updater::IsValidVersion(version)) << version;
    }
    EXPECT_FALSE(Updater::IsValidVersion(std::string(100, '1')));
}

TEST(Updater, AssetNamesOfTheRelease)
{
    EXPECT_EQ(Updater::AssetName(Kind::Installer, "1.2.0"), "SonoraPlay-1.2.0-setup.exe");
    EXPECT_EQ(Updater::AssetName(Kind::Portable, "1.2.0"), "SonoraPlay-1.2.0-win64.zip");
    EXPECT_EQ(Updater::AssetName(Kind::Installer, "1.3.0-beta.1"), "SonoraPlay-1.3.0-beta.1-setup.exe");
}

TEST(Updater, AssetUrl)
{
    EXPECT_EQ(Updater::AssetUrl("1.2.0", "SonoraPlay-1.2.0-setup.exe"),
        L"https://github.com/nrksu1tan/SonoraPlay/releases/download/v1.2.0/SonoraPlay-1.2.0-setup.exe");
    EXPECT_TRUE(Updater::IsAllowedUrl(Updater::AssetUrl("1.2.0", "SHA256SUMS.txt")));
}

TEST(Updater, AllowedUrls)
{
    std::wstring host;
    std::wstring path;
    ASSERT_TRUE(Updater::IsAllowedUrl(L"https://github.com/nrksu1tan/SonoraPlay/releases/download/v1.2.0/a.exe", &host, &path));
    EXPECT_EQ(host, L"github.com");
    EXPECT_EQ(path, L"/nrksu1tan/SonoraPlay/releases/download/v1.2.0/a.exe");

    ASSERT_TRUE(Updater::IsAllowedUrl(L"https://release-assets.githubusercontent.com/github-production-release-asset/1?sp=r&sig=x", &host, &path));
    EXPECT_EQ(host, L"release-assets.githubusercontent.com");
    EXPECT_EQ(path, L"/github-production-release-asset/1?sp=r&sig=x");

    EXPECT_TRUE(Updater::IsAllowedUrl(L"https://objects.githubusercontent.com/x"));
    EXPECT_TRUE(Updater::IsAllowedUrl(L"https://GitHub.com/x"));
}

TEST(Updater, OtherUrlsAreRefused)
{
    for (const wchar_t* url : {
        L"http://github.com/x",                         // not https
        L"https://github.com.evil.example/x",           // another host
        L"https://evilgithub.com/x",
        L"https://githubusercontent.com.evil.example/x",
        L"https://evil-githubusercontent.com/x",
        L"https://github.com:8443/x",                   // another port
        L"https://user:pass@github.com/x",              // credentials
        L"ftp://github.com/x",
        L"file:///C:/Windows/notepad.exe",
        L"/relative/path",
        L"" })
    {
        EXPECT_FALSE(Updater::IsAllowedUrl(url)) << QString::fromWCharArray(url).toStdString();
    }
}

TEST(Updater, FindChecksum)
{
    const std::string sums =
        "e0d8f9a6062ffb395bcbce54b9479a26dfc0ebfad1c8d9350265868a7730d185  SonoraPlay-1.2.0-setup.exe\n"
        "444F2DB136B925ADB7720D1B15B1B41468A14BE44BEAE33A9050E8C244DE8C9F *SonoraPlay-1.2.0-win64.zip\r\n";

    EXPECT_EQ(Updater::FindChecksum(sums, "SonoraPlay-1.2.0-setup.exe").value_or(""),
        "e0d8f9a6062ffb395bcbce54b9479a26dfc0ebfad1c8d9350265868a7730d185");
    // (binary mode, uppercase, Windows line end)
    EXPECT_EQ(Updater::FindChecksum(sums, "SonoraPlay-1.2.0-win64.zip").value_or(""),
        "444f2db136b925adb7720d1b15b1b41468a14be44beae33a9050e8c244de8c9f");
    EXPECT_FALSE(Updater::FindChecksum(sums, "SonoraPlay-1.2.0").has_value());
    EXPECT_FALSE(Updater::FindChecksum(sums, "setup.exe").has_value());
}

TEST(Updater, MalformedChecksumsAreIgnored)
{
    EXPECT_FALSE(Updater::FindChecksum("", "a.exe").has_value());
    EXPECT_FALSE(Updater::FindChecksum("abc  a.exe\n", "a.exe").has_value());
    EXPECT_FALSE(Updater::FindChecksum(std::string(64, 'g') + "  a.exe\n", "a.exe").has_value());
    EXPECT_FALSE(Updater::FindChecksum(std::string(64, 'a') + "a.exe\n", "a.exe").has_value());
    EXPECT_FALSE(Updater::FindChecksum(std::string(63, 'a') + "  a.exe\n", "a.exe").has_value());
    EXPECT_EQ(Updater::FindChecksum("garbage\n" + std::string(64, 'a') + "  a.exe", "a.exe").value_or(""), std::string(64, 'a'));
}

TEST(Updater, Sha256OfFile)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString path = QDir(dir.path()).filePath(QStringLiteral("abc.txt"));
    Touch(path, "abc");
    EXPECT_EQ(Updater::Sha256OfFile(W(path)), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    EXPECT_TRUE(Updater::Sha256OfFile(W(QDir(dir.path()).filePath(QStringLiteral("missing")))).empty());
}

TEST(Updater, InstalledOrPortable)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString exe = QDir(dir.path()).filePath(QStringLiteral("SonoraPlay.exe"));
    Touch(exe);
    EXPECT_EQ(Updater::KindOf(W(exe)), Kind::Portable);

    // only the exe of an uninstaller isn't enough
    Touch(QDir(dir.path()).filePath(QStringLiteral("unins000.exe")));
    EXPECT_EQ(Updater::KindOf(W(exe)), Kind::Portable);

    Touch(QDir(dir.path()).filePath(QStringLiteral("unins000.dat")));
    EXPECT_EQ(Updater::KindOf(W(exe)), Kind::Installer);
}

TEST(Updater, SetupArguments)
{
    // silent, restarts the app, tells when it runs with administrator rights
    const std::wstring arguments = Updater::InstallerArguments(L"C:\\Temp\\SonoraPlay-update\\setup-ready");

    for (const wchar_t* argument : { L"/SILENT", L"/SUPPRESSMSGBOXES", L"/NORESTART", L"/SP-", L"/relaunch=1",
        L"/readyfile=\"C:\\Temp\\SonoraPlay-update\\setup-ready\"" })
    {
        EXPECT_NE(arguments.find(argument), std::wstring::npos) << QString::fromWCharArray(argument).toStdString();
    }
    EXPECT_EQ(arguments.find(L"/relaunchargs"), std::wstring::npos);
}

TEST(Updater, SetupRestartsWithTheSameArguments)
{
    const std::wstring arguments = Updater::InstallerArguments(L"C:\\x", L"-config=work --background");
    EXPECT_NE(arguments.find(L"/relaunchargs=\"-config=work --background\""), std::wstring::npos);
}

TEST(Updater, ReadyFile)
{
    const std::wstring ready = Updater::SetupReadyFile();
    EXPECT_NE(ready.find(L"\\SonoraPlay-update\\setup-ready"), std::wstring::npos);
    EXPECT_EQ(ready.find_first_of(L"\r\n\t\""), std::wstring::npos);
}

TEST(Updater, NoProcessHasEnded)
{
    void* process = nullptr;
    EXPECT_TRUE(Updater::HasEnded(process));
    Updater::CloseProcess(process);
    EXPECT_EQ(process, nullptr);
}

TEST(Updater, OnlySonoraPlayOfTheVersion)
{
    // this test program has no version resource; a system file is another product
    wchar_t exe[MAX_PATH * 2]{};
    ::GetModuleFileNameW(nullptr, exe, MAX_PATH * 2);
    EXPECT_FALSE(Updater::IsSonoraPlay(exe, "1.2.0"));

    wchar_t system[MAX_PATH]{};
    ::GetSystemDirectoryW(system, MAX_PATH);
    EXPECT_FALSE(Updater::IsSonoraPlay(std::wstring(system) + L"\\notepad.exe", "1.2.0"));
    EXPECT_FALSE(Updater::IsSonoraPlay(L"C:\\no\\such\\file.exe", "1.2.0"));
}

TEST(Updater, SignatureStates)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString path = QDir(dir.path()).filePath(QStringLiteral("unsigned.exe"));
    Touch(path, "MZ not really an exe");
    EXPECT_NE(Updater::SignatureOf(W(path)), Updater::Signature::Valid);
    EXPECT_EQ(Updater::SignatureOf(ThisExe()), Updater::Signature::None);
}

TEST(Updater, UnsignedFilesHaveNoSigner)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString path = QDir(dir.path()).filePath(QStringLiteral("unsigned.exe"));
    Touch(path, "MZ not really an exe");
    EXPECT_FALSE(Updater::SignerOf(W(path)).has_value());
}

TEST(Updater, SignedSystemFilesHaveASigner)
{
    // (catalog signed files have no embedded signature: notepad isn't one of them on every Windows)
    wchar_t system[MAX_PATH]{};
    ::GetSystemDirectoryW(system, MAX_PATH);
    const std::wstring wintrust = std::wstring(system) + L"\\..\\explorer.exe";
    const auto signer = Updater::SignerOf(wintrust);

    if (!signer)
    {
        GTEST_SKIP() << "explorer.exe has no embedded signature here";
    }
    EXPECT_NE(signer->find(L"Microsoft"), std::wstring::npos);
}

TEST(Updater, AnUnsignedAppTakesAnyUpdate)
{
    // (this test program isn't signed: the checksum is the check then)
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString path = QDir(dir.path()).filePath(QStringLiteral("update.exe"));
    Touch(path);
    ASSERT_FALSE(Updater::SignerOf(ThisExe()).has_value());
    EXPECT_TRUE(Updater::SignatureAcceptable(W(path), ThisExe()));
}

TEST(Updater, ASignedAppTakesOnlyItsPublisher)
{
    wchar_t system[MAX_PATH]{};
    ::GetSystemDirectoryW(system, MAX_PATH);
    const std::wstring signedReference = std::wstring(system) + L"\\..\\explorer.exe";

    if (!Updater::SignerOf(signedReference))
    {
        GTEST_SKIP() << "explorer.exe has no embedded signature here";
    }
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString path = QDir(dir.path()).filePath(QStringLiteral("update.exe"));
    Touch(path);
    EXPECT_FALSE(Updater::SignatureAcceptable(W(path), signedReference));
    EXPECT_TRUE(Updater::SignatureAcceptable(signedReference, signedReference));
}

TEST(Updater, RefusesABadVersionWithoutDownloading)
{
    int done = 0;
    Updater updater(nullptr, [&done](Updater::Result, const Updater::Package&) { ++done; });
    EXPECT_FALSE(updater.Download("1.2.0/../../x", Kind::Installer));
    EXPECT_FALSE(updater.IsBusy());
    EXPECT_EQ(done, 0);
}

TEST(Updater, CancelStopsQuietly)
{
    int done = 0;
    Updater updater(nullptr, [&done](Updater::Result, const Updater::Package&) { ++done; });
    // (a release which doesn't exist: the download fails or is cancelled, but never hangs)
    ASSERT_TRUE(updater.Download("0.0.1", Kind::Installer));
    updater.Cancel();
    EXPECT_FALSE(updater.IsBusy());
}

TEST(Updater, ReplacePortableRefusesAZipWithoutTheExe)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString exe = QDir(dir.path()).filePath(QStringLiteral("SonoraPlay.exe"));
    Touch(exe, "old");
    const QString zip = QDir(dir.path()).filePath(QStringLiteral("broken.zip"));
    Touch(zip, "not a zip");

    std::wstring error;
    EXPECT_FALSE(Updater::ReplacePortableExe(W(zip), W(exe), "1.2.0", error));
    EXPECT_FALSE(error.empty());

    // the old exe is untouched
    QFile file(exe);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    EXPECT_EQ(file.readAll(), QByteArray("old"));
}

//
// The real thing (network): downloads the files of the published release 1.2.0 and checks them.
// Run with --gtest_also_run_disabled_tests.
//
TEST(UpdaterOnline, DISABLED_DownloadsAndChecksTheRelease)
{
    for (const Kind kind : { Kind::Portable, Kind::Installer })
    {
        std::mutex mtx;
        std::condition_variable cv;
        bool finished = false;
        Updater::Result result = Updater::Result::DownloadFailed;
        Updater::Package package;
        int64_t lastReceived = 0;

        Updater updater(
            [&lastReceived](int64_t received, int64_t) { lastReceived = received; },
            [&](Updater::Result r, const Updater::Package& p)
            {
                const std::lock_guard<std::mutex> guard(mtx);
                result = r;
                package = p;
                finished = true;
                cv.notify_all();
            });
        ASSERT_TRUE(updater.Download("1.2.0", kind));
        {
            std::unique_lock<std::mutex> lock(mtx);
            ASSERT_TRUE(cv.wait_for(lock, std::chrono::minutes(5), [&finished]() { return finished; }));
        }
        EXPECT_EQ(result, Updater::Result::Ok);
        EXPECT_GT(lastReceived, 1000000);
        EXPECT_TRUE(QFile::exists(QString::fromStdWString(package.path)));

        if (kind == Kind::Installer)
        {
            EXPECT_TRUE(Updater::IsSonoraPlay(package.path, "1.2.0"));
            EXPECT_FALSE(Updater::IsSonoraPlay(package.path, "1.3.0"));
        }

        if (kind == Kind::Portable)
        {
            // takes the exe out of the zip and puts it in place of a "running" one in a folder of its own
            QTemporaryDir dir;
            ASSERT_TRUE(dir.isValid());
            const QString exe = QDir(dir.path()).filePath(QStringLiteral("SonoraPlay.exe"));
            Touch(exe, "old");
            std::wstring error;
            EXPECT_TRUE(Updater::ReplacePortableExe(package.path, W(exe), "1.2.0", error)) << QString::fromStdWString(error).toStdString();
            EXPECT_GT(QFile(exe).size(), 1000000);
            EXPECT_TRUE(QFile::exists(exe + QStringLiteral(".old")));
            Updater::CleanUp(W(exe));
            EXPECT_FALSE(QFile::exists(exe + QStringLiteral(".old")));
        }
    }
}
