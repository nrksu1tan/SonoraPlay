#include "MainDlg.h"
#include <string>

#include <QApplication>
#include <QSizePolicy>
#include <QPainter>
#include <QDialog>
#include <QDialogButtonBox>
#include <QSpacerItem>
#include <QDesktopServices>
#include <QSlider>
#include <QComboBox>
#include <QMessageBox>
#include <QPushButton>
#include <QStringList>
#include <QUrl>
#include <QBuffer>
#include <QFile>
#include <QCloseEvent>
#include <QContextMenuEvent>
#include <QDir>
#include <QFileInfo>
#include <QScopeGuard>
#include <QShortcut>
#include <QKeySequence>
#include <QVBoxLayout>
#if QT_CONFIG(sessionmanager)
#include <QSessionManager>
#endif

#include "localization/StringIDs.h"
#include <spdlog/spdlog.h>
#include "RaopServer.h"
#include "libutils.h"
#include "TimeLabel.h"
#include "definitions.h"
#include "audio/PlaySound.h"
#include "AppInfo.h"
#include "AppSettings.h"
#include "SettingsDlg.h"
#include "UpdateChecker.h"
#include "ui/AppIcon.h"
#include "ui/Controls.h"
#include "ui/Icons.h"
#include "ui/MiniPlayer.h"
#include "ui/Style.h"
#include "ui/Theme.h"
#include "ui/TurntableView.h"
#include <time.h>
#include <algorithm>
#include <cstring>
#include <cmath>
#include <utility>

#include <wintoastlib.h>
#include <shellapi.h>

using namespace std;
using namespace literals;

using namespace WinToastLib;

// Lets a toast notification (activated on a WinRT thread) safely reach the dialog,
// even if the toast outlives the dialog.
class MainDlg::ToastActivationTarget
{
public:
    explicit ToastActivationTarget(MainDlg* dlg) noexcept
        : m_dlg{ dlg }
    {
    }

    void Activate() noexcept
    {
        try
        {
            const lock_guard<mutex> guard(m_mtx);

            if (m_dlg)
            {
                // queued to the GUI thread
                emit m_dlg->ActivateWindow();
            }
        }
        catch (...)
        {
        }
    }

    void OpenUrl(const QString& url) noexcept
    {
        try
        {
            const lock_guard<mutex> guard(m_mtx);

            if (m_dlg)
            {
                // queued to the GUI thread
                emit m_dlg->OpenUrl(url);
            }
        }
        catch (...)
        {
        }
    }

    void Detach() noexcept
    {
        try
        {
            const lock_guard<mutex> guard(m_mtx);
            m_dlg = nullptr;
        }
        catch (...)
        {
        }
    }

private:
    mutex       m_mtx;
    MainDlg*    m_dlg;
};

namespace
{
    vector<unsigned char> EncodePng(const QImage& image)
    {
        vector<unsigned char> result;

        if (!image.isNull())
        {
            QByteArray array;
            QBuffer buffer(&array);

            if (buffer.open(QIODevice::WriteOnly) && image.save(&buffer, "PNG", 100))
            {
                result.assign(array.constData(), array.constData() + array.size());
            }
        }
        return result;
    }

    // Single instance: the shared memory holds the UDP port of the running instance, which takes the "show" command.
    // Its name is the one of ShairportQt (which only reads the port): Sonora Play and ShairportQt with the same
    // AirPlay identity never run at the same time. The marker tells which of them is running.
    struct InstanceInfo
    {
        uint16_t    port;
        char        marker[14];
    };
    constexpr char InstanceMarker[sizeof(InstanceInfo::marker)] = "SonoraPlay";

    QString ToQString(const char* utf8)
    {
        return QString::fromUtf8(utf8);
    }

    // "AirPlay 2 | buffered (TCP) | AAC 44100 Hz, 16-bit, 2 ch | ..." -> "AirPlay 2 | AAC 44100 Hz, 16-bit, 2 ch"
    QString ShortConnectionInfo(const QString& info)
    {
        const QStringList parts = info.split(QStringLiteral(" | "), Qt::SkipEmptyParts);

        if (parts.isEmpty())
        {
            return {};
        }
        QString result = parts.front();

        for (int i = 1; i < parts.size(); ++i)
        {
            if (parts[i].contains(QStringLiteral(" Hz")))
            {
                result += QStringLiteral(" | ") + parts[i];
                break;
            }
        }
        return result;
    }

    // "AirPlay 2 | buffered (TCP) | ALAC 48000 Hz, 24-bit, 2 ch -> ... | ..." -> "AirPlay 2 · ALAC 48 kHz · 24-bit"
    QString CompactConnectionInfo(const QString& info)
    {
        const QStringList parts = info.split(QStringLiteral(" | "), Qt::SkipEmptyParts);

        if (parts.isEmpty())
        {
            return {};
        }
        const QString dot = QStringLiteral(" \u00B7 ");

        // "AirPlay 1 (RAOP)" -> "AirPlay 1"
        QString protocol = parts.front();
        const qsizetype bracket = protocol.indexOf(QStringLiteral(" ("));

        if (bracket > 0)
        {
            protocol.truncate(bracket);
        }
        QString result = protocol;

        for (int i = 1; i < parts.size(); ++i)
        {
            if (!parts[i].contains(QStringLiteral(" Hz")))
            {
                continue;
            }
            // "ALAC 48000 Hz, 24-bit, 2 ch -> 48000 Hz 24-bit" / "... (announced)"
            QString format = parts[i].section(QStringLiteral(" -> "), 0, 0);
            const qsizetype announced = format.indexOf(QStringLiteral(" ("));

            if (announced > 0)
            {
                format.truncate(announced);
            }
            const QStringList fields = format.split(QStringLiteral(", "), Qt::SkipEmptyParts);

            if (fields.isEmpty())
            {
                break;
            }
            // "ALAC 48000 Hz" -> "ALAC 48 kHz"
            const QStringList codecAndRate = fields.front().split(QLatin1Char(' '), Qt::SkipEmptyParts);
            QString codec = codecAndRate.value(0);
            bool ok = false;
            const int rate = codecAndRate.value(1).toInt(&ok);

            if (ok && rate > 0)
            {
                const QString kHz = rate % 1000 == 0 ? QString::number(rate / 1000) : QString::number(rate / 1000., 'f', 1);
                codec += QStringLiteral(" ") + kHz + QStringLiteral(" kHz");
            }
            result += dot + codec;

            // the bit depth tells something for lossless audio only
            if (fields.size() > 1 && !codecAndRate.value(0).startsWith(QStringLiteral("AAC")))
            {
                result += dot + fields[1];
            }
            break;
        }
        return result;
    }
}

MainDlg::MainDlg(QApplication* app,
    const SharedPtr<IValueCollection>& config,
    const std::string& configName,
    bool startInBackground,
    shared_ptr<IMultimediaStateReceiver>&& multimediaStateReceiver,
    std::function<bool()> saveConfig)
    : m_app{ app }
    , m_config{ config }
    , m_strConfigName{ configName }
    , m_startInBackground{ startInBackground }
    , m_dnsSD{ MakeShared<DnsSD>(VariantValue::Key("ForceNativeDnsSD").TryGet<bool>(config).value_or(false)) }
    , m_saveConfig{ std::move(saveConfig) }
    , m_iconApp{ ui::AppIcon::Icon() }
    , m_multimediaStateReceiver { std::move(multimediaStateReceiver) }
    , m_asyncTasks{ 5, true }
{
    assert(m_app);
    assert(m_multimediaStateReceiver);

    m_mediaControlEnabled = !VariantValue::Key("NoMediaControl").TryGet<bool>(m_config).value_or(false);

    if (VariantValue::Key("GlobalInstanceHandler").TryGet<bool>(config).value_or(true))
    {
        // connect to global instance object
        // (the name of ShairportQt: see InstanceInfo)
        const auto instanceName = string(AppInfo::LegacyName) + "_"s + EncodeToHex(VariantValue::Key("HWaddress").Get<vector<uint8_t>>(config), true);
        m_instance = new QSharedMemory(instanceName.c_str(), this);

        if (m_instance->attach())
        {
            // double attach/detach-sequence in order to release
            // orphaned shared memory objects
            m_instance->detach();

            if (m_instance->attach())
            {
                spdlog::debug("successfully attached to instance memory: {}", instanceName);
                const uint16_t* port = static_cast<const uint16_t*>(m_instance->constData());

                // (the memory of ShairportQt has room for the port only: the rest of its page is zero)
                const bool isSonoraPlay = port && m_instance->size() >= static_cast<qsizetype>(sizeof(InstanceInfo)) &&
                    memcmp(static_cast<const InstanceInfo*>(m_instance->constData())->marker, InstanceMarker, sizeof(InstanceMarker)) == 0;

                if (port && !isSonoraPlay)
                {
                    // ShairportQt is running with the same AirPlay identity: two receivers with the same identity
                    // confuse the senders, and the settings would be overwritten by each other
                    spdlog::warn("{} is running with the same AirPlay identity", AppInfo::LegacyName);
                    m_instance->detach();

                    if (!m_startInBackground)
                    {
                        ShowMessageBox(m_config, StringID::LEGACY_INSTANCE_RUNNING, nullptr, MsgBoxType::Warning);
                    }
                    throw runtime_error("main instance notified");
                }
                if (port && m_startInBackground)
                {
                    // e.g. the autostart, while Sonora Play is running already: nothing to do
                    spdlog::info("already running: {} on Port: {}", instanceName, *port);
                    m_instance->detach();
                    throw runtime_error("main instance notified");
                }
                if (port)
                {
                    RtpEndpoint notifier;

                    if (notifier.SendTo("show", 4, *port))
                    {
                        // we've notified the main instance successfully -> terminate this instance
                        spdlog::info("successfully signaled 'show' to instance memory: {} on Port: {}", instanceName, *port);
                        m_instance->detach();
                        throw runtime_error("main instance notified");
                    }
                    else
                    {
                        spdlog::error("failed to send 'show'");
                    }
                }
                else
                {
                    spdlog::error("failed to get memory-data");
                }
                if (!m_instance->detach())
                {
                    assert(false);
                }
            }
        }
        if (m_instance->create(sizeof(InstanceInfo)))
        {
            InstanceInfo* info = static_cast<InstanceInfo*>(m_instance->data());
            assert(info);

            memcpy(info->marker, InstanceMarker, sizeof(InstanceMarker));
            m_instanceEndpoint = make_unique<RtpEndpoint>(this);
            info->port = m_instanceEndpoint->GetPort();
            spdlog::debug("successfully created instance memory: {} on Port: {}", instanceName,
                m_instanceEndpoint->GetPort());
        }
        else
        {
            spdlog::error("failed to create to instance memory: {}", instanceName);
        }
    }
    spdlog::info("DnsSD uses Bonjour: {}", m_dnsSD->UsesAppleBonjour() ? "yes" : "no");

    // the album art without a sender (Windows media overlay): the app icon
    m_logoPng = EncodePng(ui::AppIcon::Render(256));

    m_currentVolume = VariantValue::Key("Volume").Get<int64_t>(m_config);

    // create signal/slot connections
    connect(this, &MainDlg::ShowMessage, this, &MainDlg::OnShowMessage);
    connect(this, &MainDlg::UpdateMMState, this, &MainDlg::OnUpdateMMState);
    connect(this, &MainDlg::UpdateWidgets, this, &MainDlg::OnUpdateWidgets);
    connect(this, &MainDlg::SetProgressInfo, this, &MainDlg::OnProgressInfo);
    connect(this, &MainDlg::SetConnectionInfo, this, &MainDlg::OnConnectionInfo);
    connect(this, &MainDlg::ShowStatus, this, &MainDlg::OnShowStatus);
    connect(this, &MainDlg::SetPlayState, this, &MainDlg::OnPlayState);
    connect(this, &MainDlg::ShowDmapInfo, this, &MainDlg::OnDmapInfo);
    connect(this, &MainDlg::ShowAlbumArt, this, &MainDlg::OnAlbumArt);
    connect(this, &MainDlg::ShowAdArt, this, &MainDlg::OnShowAdArt);
    connect(this, &MainDlg::ShowToastMessage, this, &MainDlg::OnShowToastMessage);
    connect(this, &MainDlg::ActivateWindow, this, &MainDlg::OnActivateWindow);
    connect(this, &MainDlg::HideWindow, this, &MainDlg::OnHideWindow);
    connect(this, &MainDlg::Quit, this, &MainDlg::OnQuit);
    connect(this, &MainDlg::UpdateCheckFinished, this, &MainDlg::OnUpdateCheckFinished);
    connect(this, &MainDlg::OpenUrl, this, &MainDlg::OnOpenUrl);

    // shut down properly, also if the event loop is left without closing the dialog (e.g. at session end)
    connect(m_app, &QCoreApplication::aboutToQuit, this, [this]() { Shutdown(); });

#if QT_CONFIG(sessionmanager)
    // Windows session end (logoff, shutdown, restart): we might be killed without any further notice
    connect(m_app, &QGuiApplication::commitDataRequest, this, [this](QSessionManager&)
        {
            // (closing the window quits now, instead of hiding it in the tray)
            m_sessionEnding = true;
            PersistSettings();
        });
#endif

    m_toastActivationTarget = make_shared<ToastActivationTarget>(this);

    setWindowIcon(m_iconApp);
    setWindowTitle(m_strConfigName.empty() ? ToQString(AppInfo::Name) :
        ToQString(AppInfo::Name) + QStringLiteral(" (") + QString::fromStdString(m_strConfigName) + QStringLiteral(")"));

    // the window is a turntable; the settings, the sound and the mini player are behind its buttons
    CreateTurntableView();
    CreateMoreMenu();
    CreateMiniPlayer();

    QVBoxLayout* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);
    mainLayout->addWidget(m_view);

    setMinimumSize(m_view->minimumSizeHint());
    resize(m_view->sizeHint());

    // the frame follows the theme
    ui::Theme::Instance().RegisterWindow(this);

    auto geometry = VariantValue::Key("WindowGeometry").TryGet<vector<BYTE>>(m_config);

    // restore Window Geometry
    if (geometry.has_value())
    {
        const auto geometryBlob = std::move(geometry.value());

        const QByteArray geo((const char*)geometryBlob.data(), static_cast<int>(geometryBlob.size()));
        restoreGeometry(geo);
        m_savedGeometry = geo;
    }

    if (VariantValue::Key("KeepSticky").TryGet<bool>(m_config).value_or(false))
    {
        setWindowFlag(Qt::WindowStaysOnTopHint, true);
    }
    ConfigureSystemTray();

    // save the settings periodically, if they have changed (volume, window geometry, ...):
    // there is no guarantee that we get the chance to save them on exit (killed process, crash, power loss)
    m_persistTimer = new QTimer(this);
    m_persistTimer->setInterval(2000);
    connect(m_persistTimer, &QTimer::timeout, this, [this]() { PersistSettings(); });
    m_persistTimer->start();

    try
    {
        // look for new releases (called on the checker's thread)
        m_updateChecker = make_unique<UpdateChecker>(AppInfo::Version, [this](const UpdateChecker::Result& result)
            {
                emit UpdateCheckFinished(static_cast<int>(result.status), QString::fromStdString(result.latestVersion),
                    QString::fromStdString(result.releaseUrl), result.manual);
            });
        m_updateChecker->SetAutomatic(VariantValue::Key("CheckForUpdates").TryGet<bool>(m_config).value_or(true));

        // create a scheduler thread
        m_scheduler = make_unique<std::thread>([this]() { RunScheduler(); });

        // create the main RAOP service asynchronously, finally
        // (on the same worker as all later restarts, so they never overlap)
        m_raopRestartPending = true;
        m_raopWorker.emplace_back([this]() -> void
            {
                try
                {
                    ConfigureDacpBrowser();
                }
                catch (const exception& e)
                {
                    spdlog::error("failed to configure the DACP browser: {}", e.what());
                }
                RunRaopServiceRestart();
            });

        // the keyboard hook calls back into this object, so we install it last
        m_handleKeyboardHook = KeyboardHook::Setup(this);
    }
    catch (...)
    {
        // the destructor won't be called
        Shutdown();
        throw;
    }
}

MainDlg::~MainDlg()
{
    Shutdown();
}

// GUI thread only
void MainDlg::Shutdown() noexcept
{
    if (m_shutdownDone)
    {
        return;
    }
    // the settings window has its last word first (a text field which is still being edited, the equalizer)
    try
    {
        if (m_settingsDlg)
        {
            m_settingsDlg->close();
        }
        delete m_settingsDlg.data();
    }
    catch (...)
    {
    }
    m_shutdownDone = true;

    spdlog::info("Main Dialog: shutting down");

    // no more release checks (cancels a running request)
    if (m_updateChecker)
    {
        m_updateChecker->Stop();
    }

    // (a top-level window without a parent)
    delete m_miniPlayer.data();

    // save the settings first: at session end we might be terminated at any time
    try
    {
        StoreWindowGeometry(true);
    }
    catch (...)
    {
        spdlog::error("failed to save geometry");
    }
    PersistSettings();

    if (m_persistTimer)
    {
        m_persistTimer->stop();
    }

    // no more keyboard hook callbacks into this object
    m_handleKeyboardHook.reset();

    if (m_toastActivationTarget)
    {
        m_toastActivationTarget->Detach();
    }

    if (m_systemTray)
    {
        m_systemTray->hide();
    }

    try
    {
        bool remoteControl = false;
        {
            const lock_guard<mutex> guard(m_mtx);
            remoteControl = m_currentDacpID.id != 0;
        }

        // is Dacp available?
        if (remoteControl)
        {
            // by chance ... try to convince the AirPlay sender
            // to stop playing via Dacp
            SendDacpCommandSync("stop"s);
        }
    }
    catch (...)
    {
    }

    try
    {
        {
            unique_lock<mutex> sync(m_mtx);

            // notify the scheduler thread and the workers that we're about to close
            m_dialogClosed = true;
            m_remoteControlAvailable = false;
            m_condDatachange.NotifyAndUnlock(sync);
        }

        // drop pending remote commands, wait for a running RAOP (re-)start
        // (which doesn't publish a new service anymore, now that m_dialogClosed is set)
        m_dacpCommandQueue.clear(true);
        m_raopWorker.clear(true);
        m_threadSetVolume.clear(true);

        map<uint64_t, DacpServicePtr> mapDacpService;
        DnsHandlePtr dacpBrowser;
        shared_ptr<RaopServer> raopServer;
        unique_ptr<std::thread> scheduler;

        {
            const lock_guard<mutex> guard(m_mtx);

            // swap all objects which we want to shutdown
            raopServer.swap(m_raopServer);
            mapDacpService.swap(m_mapDacpService);
            dacpBrowser.swap(m_dacpBrowser);
            scheduler.swap(m_scheduler);
        }

        if (scheduler)
        {
            if (scheduler->joinable())
            {
                try
                {
                    scheduler->join();
                }
                catch (...)
                {
                    assert(false);
                }
            }
            scheduler.reset();
        }

        // terminate the RAOP service synchronously (unpublishes the AirPlay service)
        raopServer.reset();

        {
            const lock_guard<mutex> guard(m_mtx);
            m_imageQueue.clear();
            m_timePointShowAlbumArt = 0;
        }

        // shutdown DACP browser
        dacpBrowser.reset();

        // remove all collected DACP infos
        mapDacpService.clear();
    }
    catch (const exception& e)
    {
        spdlog::error("failed to shut down the services: {}", e.what());
    }
    catch (...)
    {
        spdlog::error("failed to shut down the services");
    }

    // cleanup MultimediaStateReceiver
    m_multimediaStateReceiver->Cleanup();

    try
    {
        // wait for the remaining asynchronous operations
        list<future<void>> asyncOperations;
        {
            const lock_guard<mutex> guard(m_mtx);
            asyncOperations.swap(m_listAsyncOperations);
        }
        asyncOperations.clear();
    }
    catch (...)
    {
    }

    try
    {
        m_instanceEndpoint.reset();

        if (m_instance && m_instance->isAttached())
        {
            if (!m_instance->detach())
            {
                throw runtime_error("detach returned 'false'");
            }
            else
            {
                spdlog::debug("successfully detached from instance memory");
            }
        }
    }
    catch (const exception& e)
    {
        spdlog::error("failed to detach from instance memory: {}", e.what());
    }

    // anything changed meanwhile (e.g. the volume)?
    PersistSettings();
}

// GUI thread only
void MainDlg::PersistSettings() noexcept
{
    try
    {
        StoreWindowGeometry(false);

        if (m_saveConfig)
        {
            m_saveConfig();
        }
    }
    catch (const exception& e)
    {
        spdlog::error("failed to save the settings: {}", e.what());
    }
    catch (...)
    {
        spdlog::error("failed to save the settings");
    }
}

// GUI thread only
void MainDlg::StoreWindowGeometry(bool force)
{
    // the geometry of a hidden or minimized window isn't meaningful (unless we're closing)
    if (!force && (!isVisible() || isMinimized()))
    {
        return;
    }
    const QByteArray geometry = saveGeometry();

    if (geometry.isEmpty() || geometry == m_savedGeometry)
    {
        return;
    }
    m_savedGeometry = geometry;

    const auto blob = MakeShared<BlobStream>(static_cast<size_t>(geometry.size()), geometry.constData());
    VariantValue::Key("WindowGeometry").Set(m_config, blob);
}

// scheduler thread runs here
void MainDlg::RunScheduler() noexcept
{
    list<future<void>> listAsyncOperations;

    try
    {
        const QString   emptyString;
        uint64_t        garbageCounter  = 0;
        uint64_t        progressState   = 0;
        int             previousPos     = 0;
        bool            hasPlayingState = false;
        bool            hasSession      = false;

        unique_lock<mutex> sync(m_mtx);

        for (;;)
        {
            // wait for event(s) with timeout of 1s
            if (m_condDatachange.WaitAndLock(sync, [this]() -> bool
                {
                    return m_dialogClosed;
                }, 1000) == cv_status::timeout)
            {
                auto raopServer = m_raopServer;
                sync.unlock();

                if (raopServer)
                {
                    int     duration{};
                    int     position{};
                    string  clientID;

                    if (raopServer->GetProgress(duration, position, clientID))
                    {
                        try
                        {
                            try
                            {
                                // AirPlay 2 senders aren't in the RAOP client collection
                                const auto client = raopServer->GetClient(clientID);

                                if (client.IsValid())
                                {
                                    auto clientInfo = VariantValue::Key("clientInfo").TryGet<string>(client);

                                    if (clientInfo.has_value())
                                    {
                                        clientID = std::move(clientInfo.value());
                                    }
                                }
                            }
                            catch (...)
                            {
                            }

                            emit SetProgressInfo(position, duration, QString::fromStdString(clientID));
                            emit SetConnectionInfo(QString::fromStdString(raopServer->GetConnectionInfo()));
                            progressState = 0;

                            if (!hasSession)
                            {
                                // a sender is connected: its track info goes to the media overlay
                                hasSession = true;
                                m_multimediaStateReceiver->OnUpdateSessionState(true);
                            }

                            if (raopServer->IsPlaying())
                            {
                                if (!hasPlayingState)
                                {
                                    hasPlayingState = true;
                                    emit SetPlayState(true);
                                }
                            }
                            else
                            {
                                if (hasPlayingState && previousPos == position)
                                {
                                    hasPlayingState = false;
                                    emit SetPlayState(false);
                                }
                            }
                            previousPos = position;
                        }
                        catch (...)
                        {
                        }
                    }
                    else if (progressState++ == 1)
                    {
                        // When we get here ... there is non RAOP client connected.
                        // Just empty the GUI.
                        try
                        {
                            // empty the progress info
                            emit SetProgressInfo(0, 0, emptyString);
                            emit SetConnectionInfo(emptyString);

                            // empty the title info
                            emit ShowDmapInfo(emptyString, emptyString, emptyString);
                            
                            // show the default logo
                            emit ShowAdArt();

                            if (hasPlayingState)
                            {
                                hasPlayingState = false;
                                SetPlayState(false);
                            }
                            if (hasSession)
                            {
                                // the sender has gone: clear the media overlay
                                hasSession = false;
                                m_multimediaStateReceiver->OnUpdateSessionState(false);
                            }
                        }
                        catch (...)
                        {
                        }
                    }
                    raopServer.reset();
                }

                if (++garbageCounter % 10 == 0)
                {
                    // garbage out the asynchronous operations
                    assert(!sync.owns_lock());
                    sync.lock();

                    for (auto asyncOperation = m_listAsyncOperations.begin(); asyncOperation != m_listAsyncOperations.end(); )
                    {
                        if (asyncOperation->wait_for(0ms) == future_status::ready)
                        {
                            asyncOperation = m_listAsyncOperations.erase(asyncOperation);
                        }
                        else
                        {
                            ++asyncOperation;
                        }
                    }
                    sync.unlock();
                }

                const auto timePointShowAlbumArt = m_timePointShowAlbumArt.load();

                // check, if any "show album art" action is pending...
                if (timePointShowAlbumArt && ((uint64_t) ::time(NULL)) >= timePointShowAlbumArt)
                {
                    assert(!sync.owns_lock());
                    sync.lock();

                    // reset the timer
                    m_timePointShowAlbumArt = 0ull;

                    // if an image is still pending...
                    if (!m_imageQueue.empty())
                    {
                        sync.unlock();

                        // ... schedule a call to Qt slot "OnAlbumArt" 
                        try
                        {
                            emit ShowAlbumArt();
                        }
                        catch (...)
                        {
                        }
                    }
                    else
                    {
                        sync.unlock();
                    }
                }
                assert(!sync.owns_lock());

                // volume changes?
                // check only, if no volume adjustments are ongoing
                if (m_threadSetVolume.threads() == 0)
                {
                    const int64_t currentVolume = VariantValue::Key("Volume").Get<int64_t>(m_config);

                    if (m_currentVolume != currentVolume)
                    {
                        m_currentVolume = currentVolume;
                        m_multimediaStateReceiver->OnUpdateVolume(pow(10.0, currentVolume * 0.00005));
                    }
                }

                // any toast message pending?
                int64_t toastDue = m_timePointShowToastMessage.load();

                if (toastDue != 0 && chrono::steady_clock::now().time_since_epoch().count() >= toastDue)
                {
                    // reset the timer (unless it has been re-armed meanwhile)
                    if (m_timePointShowToastMessage.compare_exchange_strong(toastDue, 0))
                    {
                        emit ShowToastMessage();
                    }
                }

                assert(!sync.owns_lock());
                sync.lock();
            }
            assert(sync.owns_lock());

            if (m_dialogClosed)
            {
                // join with the currently running asynchronous operations and exit
                listAsyncOperations = std::move(m_listAsyncOperations);
                break;
            }
        }
    }
    catch (const exception& e)
    {
        spdlog::error("unexpected exception in RunScheduler: {}", e.what());
    }
    catch (...)
    {
        spdlog::error("unexpected exception in RunScheduler");
    }
}

void MainDlg::CreateTurntableView()
{
    m_view = new ui::TurntableView(this);

    m_labelTotalTimeTitleInfo = new TimeLabel(m_config, TimeLabel::undefinedTimeLabel);
    m_view->SetRemainingLabel(m_labelTotalTimeTitleInfo);
    m_view->SetAccessibleTexts(GetString(StringID::ACCESSIBLE_PROGRESS), GetString(StringID::ACCESSIBLE_VOLUME_LEVEL),
        GetString(StringID::ACCESSIBLE_RECORD));
    m_view->SetButtonTexts(GetString(StringID::BUTTON_SOUND_EQ), GetString(StringID::BUTTON_SETTINGS), GetString(StringID::BUTTON_MINI_PLAYER));
    m_view->SetSpinEnabled(VariantValue::Key("SpinRecord").TryGet<bool>(m_config).value_or(true));

    //
    // https://openairplay.github.io/airplay-spec/audio/remote_control.html
    //
    connect(m_view->PreviousButton(), &QAbstractButton::clicked, this, [this]() { SendDacpCommand("previtem"s); });
    connect(m_view->NextButton(), &QAbstractButton::clicked, this, [this]() { SendDacpCommand("nextitem"s); });
    connect(m_view->PlayPauseButton(), &QAbstractButton::clicked, this, [this]() { SendDacpCommand("playpause"s); });
    connect(m_view->SoundButton(), &QAbstractButton::clicked, this, &MainDlg::OnSound);
    connect(m_view->SettingsButton(), &QAbstractButton::clicked, this, &MainDlg::OnOptions);
    connect(m_view->MiniPlayerButton(), &QAbstractButton::clicked, this, &MainDlg::OnMiniPlayer);

    // the volume slider: the sender steps to the level ("Volume": -30000..0)
    connect(m_view, &ui::TurntableView::VolumeRequested, this, [this](qreal level)
        {
            const double volume = std::clamp(static_cast<double>(level), 0., 1.) * 30000. - 30000.;
            SetVolume(pow(10.0, volume * 0.00005));
        });

    m_view->SetStatus(ui::TurntableView::Status::Starting, GetString(StringID::STATUS_STARTING));
    m_view->SetRemoteControlAvailable(false);
    UpdateMultimediaControlAccessibleNames();

    // the level of the sender's volume (while the window is shown)
    m_volumeTimer = new QTimer(this);
    m_volumeTimer->setInterval(300);
    connect(m_volumeTimer, &QTimer::timeout, this, [this]() { UpdateVolumeLevel(); });
}

// the mini player: created right away (hidden), shown by UpdateMiniPlayer
void MainDlg::CreateMiniPlayer()
{
    m_miniPlayer = new ui::MiniPlayer;
    m_miniPlayer->setWindowTitle(windowTitle());
    m_miniPlayer->SetTexts(GetString(StringID::MINI_OPEN), GetString(StringID::MINI_HIDE));
    m_miniPlayer->SetSpinEnabled(VariantValue::Key("SpinRecord").TryGet<bool>(m_config).value_or(true));
    m_miniPlayer->SetCorner(static_cast<ui::ScreenCorner>(std::clamp(VariantValue::Key("MiniPlayerCorner").TryGet<int>(m_config).value_or(3), 0, 3)), this);
    m_miniPlayer->SetRemoteControlAvailable(false);

    m_miniPlayer->PreviousButton()->setAccessibleName(GetString(StringID::ACCESSIBLE_PREV_TRACK));
    m_miniPlayer->NextButton()->setAccessibleName(GetString(StringID::ACCESSIBLE_NEXT_TRACK));

    connect(m_miniPlayer->PreviousButton(), &QAbstractButton::clicked, this, [this]() { SendDacpCommand("previtem"s); });
    connect(m_miniPlayer->NextButton(), &QAbstractButton::clicked, this, [this]() { SendDacpCommand("nextitem"s); });
    connect(m_miniPlayer->PlayPauseButton(), &QAbstractButton::clicked, this, [this]() { SendDacpCommand("playpause"s); });

    // back to the main window
    connect(m_miniPlayer, &ui::MiniPlayer::OpenRequested, this, [this]()
        {
            m_miniPlayerManual = false;
            OnActivateWindow();
        });

    // "Hide the mini player": until the main window is back
    connect(m_miniPlayer, &ui::MiniPlayer::HideRequested, this, [this]()
        {
            m_miniPlayerManual = false;
            m_miniPlayerDismissed = true;
            UpdateMiniPlayer();

            if (m_isHidden && !CanHideToTray())
            {
                // nothing would be left to bring Sonora Play back
                showMinimized();
            }
        });

    // dragged into another corner
    connect(m_miniPlayer, &ui::MiniPlayer::CornerChanged, this, [this](ui::ScreenCorner corner)
        {
            const int value = static_cast<int>(corner);
            VariantValue::Key("MiniPlayerCorner").Set(m_config, value);
            m_appliedSettings.miniPlayerCorner = value;

            if (m_settingsDlg)
            {
                m_settingsDlg->SetMiniPlayerCorner(value);
            }
            PersistSettings();
        });
    UpdateNowPlaying();
}

bool MainDlg::IsMiniPlayerEnabled() const
{
    return VariantValue::Key("MiniPlayer").TryGet<bool>(m_config).value_or(true);
}

// GUI thread: shows the mini player, or hides it
//  - the button "Mini player" (or the tray menu): until the main window is back
//  - by itself, while a sender is connected: when the main window is minimized (or in the tray), or always
void MainDlg::UpdateMiniPlayer()
{
    if (!m_miniPlayer)
    {
        return;
    }
    const bool enabled = IsMiniPlayerEnabled() && !m_dialogClosed && !m_shutdownDone;
    const auto mode = static_cast<MiniPlayerMode>(VariantValue::Key("MiniPlayerMode").TryGet<int>(m_config).value_or(0));
    const bool session = !m_connectedClient.isEmpty();
    const bool mainHidden = m_isHidden || isMinimized() || !isVisible();

    bool show = false;

    if (enabled)
    {
        if (m_miniPlayerManual)
        {
            show = true;
        }
        else if (session && !m_miniPlayerDismissed)
        {
            show = mode == MiniPlayerMode::Always || (mode == MiniPlayerMode::WhenMinimized && mainHidden);
        }
    }
    if (m_view)
    {
        m_view->MiniPlayerButton()->setVisible(IsMiniPlayerEnabled());
    }
    if (show && !m_miniPlayer->isVisible())
    {
        m_miniPlayer->PlaceInCorner(false);
        m_miniPlayer->show();
    }
    else if (!show && m_miniPlayer->isVisible())
    {
        m_miniPlayer->hide();
    }
}

// the button "Mini player": the main window goes, the mini player comes
void MainDlg::OnMiniPlayer()
{
    if (m_dialogClosed || !m_miniPlayer)
    {
        return;
    }
    if (!IsMiniPlayerEnabled())
    {
        // (the tray menu offers it anyway: the setting is switched on)
        VariantValue::Key("MiniPlayer").Set(m_config, true);
        m_appliedSettings.miniPlayer = true;
        PersistSettings();
    }
    m_miniPlayerManual = true;
    m_miniPlayerDismissed = false;
    ShowMiniPlayerInstead();
}

void MainDlg::ShowMiniPlayerInstead()
{
    StoreWindowGeometry(false);
    UpdateMiniPlayer();

    // (the mini player brings it back)
    hide();
    UpdateMiniPlayer();
}

// the menu of the window (right click, F10): everything that isn't a button, with the shortcuts
void MainDlg::CreateMoreMenu()
{
    m_moreMenu = new QMenu(this);

    const auto add = [this](ui::Glyph glyph, const QString& text, const QList<QKeySequence>& shortcuts, auto slot) -> QAction*
    {
        QAction* action = m_moreMenu->addAction(ui::Icons::Icon(glyph), text);
        action->setShortcuts(shortcuts);
        action->setShortcutContext(Qt::WindowShortcut);
        connect(action, &QAction::triggered, this, slot);

        // (the shortcuts work in the main window, also while the menu is closed)
        addAction(action);
        return action;
    };
    add(ui::Glyph::Gear, GetString(StringID::BUTTON_SETTINGS), { QKeySequence(Qt::CTRL | Qt::Key_Comma) }, &MainDlg::OnOptions);
    add(ui::Glyph::Equalizer, GetString(StringID::BUTTON_SOUND_EQ), { QKeySequence(Qt::CTRL | Qt::Key_E) }, &MainDlg::OnSound);
    add(ui::Glyph::MiniPlayer, GetString(StringID::BUTTON_MINI_PLAYER), { QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_M) }, &MainDlg::OnMiniPlayer);
    m_moreMenu->addSeparator();
    add(ui::Glyph::MinimizeToTray, GetString(StringID::MENU_MINIMIZE), { QKeySequence(Qt::CTRL | Qt::Key_M) }, &MainDlg::Minimize);
    add(ui::Glyph::Update, GetString(StringID::MENU_CHECK_UPDATES), {}, &MainDlg::OnCheckForUpdates);
    add(ui::Glyph::InfoCircle, GetString(StringID::MENU_ABOUT), { QKeySequence(Qt::Key_F1) }, &MainDlg::OnAbout);
    m_moreMenu->addSeparator();

    // (Ctrl+Q is shown in the menu, Ctrl+F4 and Ctrl+W work as before)
    QList<QKeySequence> quitShortcuts{ QKeySequence(Qt::CTRL | Qt::Key_Q) };
    quitShortcuts.append(QKeySequence::keyBindings(QKeySequence::StandardKey::Close));
    add(ui::Glyph::Power, GetString(StringID::MENU_QUIT), quitShortcuts, &MainDlg::OnQuit);

    // the menu bar is gone: F10 and the mnemonics of its menus ("&File", ...) open the menu
    const auto addOpener = [this](const QKeySequence& sequence)
    {
        if (!sequence.isEmpty())
        {
            auto* shortcut = new QShortcut(sequence, this);
            connect(shortcut, &QShortcut::activated, this, [this]()
                {
                    // below the button "Settings"
                    QWidget* anchor = m_view ? static_cast<QWidget*>(m_view->SettingsButton()) : this;
                    ShowMoreMenu(anchor->mapToGlobal(QPoint(0, anchor->height() + 4)), true);
                });
        }
    };
    addOpener(QKeySequence(Qt::Key_F10));

    for (const int id : { StringID::MENU_FILE, StringID::MENU_EDIT, StringID::MENU_HELP })
    {
        addOpener(QKeySequence::mnemonic(GetString(id)));
    }
}

void MainDlg::ShowMoreMenu(const QPoint& globalPos, bool byKeyboard)
{
    if (!m_moreMenu || m_dialogClosed)
    {
        return;
    }
    m_moreMenu->ensurePolished();

    if (byKeyboard)
    {
        const auto actions = m_moreMenu->actions();

        if (!actions.isEmpty())
        {
            m_moreMenu->setActiveAction(actions.front());
        }
    }
    // (the menu has a transparent margin for its shadow, except in high contrast mode)
    const int shadow = ui::Theme::Instance().IsHighContrast() ? 0 : ui::Style::MenuShadow;
    m_moreMenu->popup(globalPos - QPoint(shadow, shadow));
}

void MainDlg::contextMenuEvent(QContextMenuEvent* event)
{
    const bool byKeyboard = event->reason() == QContextMenuEvent::Keyboard;
    QPoint pos = event->globalPos();

    if (byKeyboard && m_view)
    {
        QWidget* anchor = m_view->SettingsButton();
        pos = anchor->mapToGlobal(QPoint(0, anchor->height() + 4));
    }
    ShowMoreMenu(pos, byKeyboard);
    event->accept();
}

void MainDlg::UpdateMultimediaControlAccessibleNames()
{
    const QString playPause = GetString(m_isPlaying.load() ? StringID::ACCESSIBLE_PAUSE : StringID::ACCESSIBLE_PLAY);

    if (m_view)
    {
        m_view->PreviousButton()->setAccessibleName(GetString(StringID::ACCESSIBLE_PREV_TRACK));
        m_view->NextButton()->setAccessibleName(GetString(StringID::ACCESSIBLE_NEXT_TRACK));
        m_view->PlayPauseButton()->setAccessibleName(playPause);
    }
    if (m_miniPlayer)
    {
        m_miniPlayer->PlayPauseButton()->setAccessibleName(playPause);
    }
}

// GUI thread: the status line ("Ready · Living room", "Playing from iPhone", ...)
void MainDlg::UpdateStatus()
{
    if (!m_view)
    {
        return;
    }
    using Status = ui::TurntableView::Status;

    if (!m_connectedClient.isEmpty())
    {
        if (m_isPlaying)
        {
            m_view->SetStatus(Status::Playing, GetString(StringID::STATUS_PLAYING_FROM).arg(m_connectedClient));
        }
        else
        {
            m_view->SetStatus(Status::Connected, GetString(StringID::STATUS_CONNECTED) + m_connectedClient);
        }
        return;
    }
    shared_ptr<RaopServer> raopServer;
    {
        const lock_guard<mutex> guard(m_mtx);
        raopServer = m_raopServer;
    }
    if (raopServer && raopServer->GetErrorCode() == ERROR_SUCCESS)
    {
        m_view->SetStatus(Status::Ready, GetString(StringID::STATUS_READY) + QStringLiteral(" \u00B7 ") +
            QString::fromStdString(VariantValue::Key("APname").Get<string>(m_config)));
    }
    else if (!raopServer)
    {
        m_view->SetStatus(Status::Starting, GetString(StringID::STATUS_STARTING));
    }
    else
    {
        m_view->SetStatus(Status::Error, QString::fromStdWString(ErrorToString(raopServer->GetErrorCode())));
    }
}

// GUI thread: the track (or the sender, without track info) and the album art, in the window and the mini player
void MainDlg::UpdateNowPlaying()
{
    const bool metaInfo = !VariantValue::Key("NoMetaInfo").TryGet<bool>(m_config).value_or(false);

    const lock_guard<recursive_mutex> guard(m_mtxTitleInfo);

    QString title;
    QString artist;
    QString album;

    if (metaInfo && (!m_strCurrentTrack.isEmpty() || !m_strCurrentArtist.isEmpty() || !m_strCurrentAlbum.isEmpty()))
    {
        title = m_strCurrentTrack;
        artist = m_strCurrentArtist;
        album = m_strCurrentAlbum;

        // without a title: the artist (or the album) moves up
        if (title.isEmpty())
        {
            title = !artist.isEmpty() ? std::exchange(artist, QString{}) : std::exchange(album, QString{});
        }
    }
    else
    {
        title = m_connectedClient.isEmpty() ? QStringLiteral("AirPlay") : m_connectedClient;
    }
    const QImage art = metaInfo ? m_currentArt : QImage{};

    if (m_view)
    {
        m_view->SetTrack(title, artist, album);
        m_view->SetArtwork(art);
    }
    if (m_miniPlayer)
    {
        if (m_connectedClient.isEmpty())
        {
            m_miniPlayer->SetTrack(GetString(StringID::NOW_PLAYING_WAITING), QString::fromStdString(VariantValue::Key("APname").Get<string>(m_config)));
        }
        else
        {
            QString subtitle = !artist.isEmpty() ? artist : album;

            if (subtitle.isEmpty() && title != m_connectedClient)
            {
                subtitle = m_connectedClient;
            }
            m_miniPlayer->SetTrack(title, subtitle);
        }
        m_miniPlayer->SetArtwork(art);
    }
}

// GUI thread: the level of the sender's volume ("Volume": -30000..0, -144000: muted)
void MainDlg::UpdateVolumeLevel()
{
    if (!m_view)
    {
        return;
    }
    if (m_connectedClient.isEmpty())
    {
        m_view->SetVolume({});
        return;
    }
    const auto volume = VariantValue::Key("Volume").TryGet<int64_t>(m_config);

    if (!volume.has_value())
    {
        m_view->SetVolume({});
        return;
    }
    const double level = volume.value() <= -144000 ? 0. : std::clamp((static_cast<double>(volume.value()) + 30000.) / 30000., 0., 1.);
    m_view->SetVolume(level);
}

void MainDlg::ConfigureSystemTray()
{
    // consider system which support a "tray", only
    if (QSystemTrayIcon::isSystemTrayAvailable())
    {
        if (!m_systemTray)
        {
            QPointer<QMenu> trayIconMenu = new QMenu(GetString(StringID::MENU_FILE), this);
            if (WinToast::isCompatible() && VariantValue::Key("UseWinToast").TryGet<bool>(m_config).value_or(true))
            {
                WinToast::instance()->setAppName(AppInfo::NameW);
                WinToast::instance()->setAppUserModelId(AppInfo::AppUserModelId);

                {
                    // Toasts of a desktop app need a Start menu shortcut with our AppUserModelID.
                    // The installer may have created it for all users already ("Sonora Play.lnk").
                    const auto expand = [](const wstring& pathTemplate) -> wstring
                    {
                        wstring path;
                        const DWORD size = ::ExpandEnvironmentStringsW(pathTemplate.c_str(), nullptr, 0);

                        if (size > 0)
                        {
                            path.resize(size);

                            if (::ExpandEnvironmentStringsW(pathTemplate.c_str(), path.data(), size) == size)
                            {
                                path.resize(size - 1); // drop terminating null
                            }
                            else
                            {
                                path.clear();
                            }
                        }
                        return path;
                    };
                    const wstring shortcutName = wstring(L"\\Microsoft\\Windows\\Start Menu\\Programs\\") + AppInfo::NameW + L".lnk";
                    const wstring userShortcut = expand(L"%APPDATA%" + shortcutName);
                    const wstring commonShortcut = expand(L"%ProgramData%" + shortcutName);

                    const auto exists = [](const wstring& path) -> bool
                    {
                        return !path.empty() && ::GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
                    };

                    if (!userShortcut.empty() && !exists(userShortcut) && !exists(commonShortcut))
                    {
                        WinToast::instance()->createShortcut();
                    }
                }
                // must be set after createShortcut(), which refuses to create a link unless the policy is SHORTCUT_POLICY_REQUIRE_CREATE
                WinToast::instance()->setShortcutPolicy(WinToast::SHORTCUT_POLICY_IGNORE);

                if (!WinToast::instance()->initialize())
                {
                    spdlog::error("failed to initialize WinToast");
                }
                else
                {
                    m_bUseWinToast = true;
                    spdlog::debug("WinToast successfully initialized");
                }
            }
            else
            {
                spdlog::info("WinToast is not compatible with your system");
            }
            connect(trayIconMenu, &QMenu::aboutToHide, [this]()
                {
                    m_timepointTrayContextMenuClosed = chrono::steady_clock::now();
                });

            trayIconMenu->addAction(ui::Icons::Icon(ui::Glyph::Window), GetString(StringID::MENU_SHOW_APP_WINDOW), [this]()
                {
                    PrepareShowWindow();
                    setWindowState(Qt::WindowNoState);
                    
                    // force a hide/show sequence
                    hide();
                    show();
                    activateWindow();
                });

            trayIconMenu->addAction(ui::Icons::Icon(ui::Glyph::MiniPlayer), GetString(StringID::BUTTON_MINI_PLAYER), this, &MainDlg::OnMiniPlayer);

            if (QSystemTrayIcon::supportsMessages())
            {
                m_trayTrackInfoAction = trayIconMenu->addAction(GetString(StringID::MENU_SHOW_TRACK_INFO_IN_TRAY), [this]()
                    {
                        const bool trayTrackInfo = !VariantValue::Key("TrayTrackInfo").TryGet<bool>(m_config).value_or(false);
                        VariantValue::Key("TrayTrackInfo").Set(m_config, trayTrackInfo);
                        m_appliedSettings.trayTrackInfo = trayTrackInfo;
                        m_trayTrackInfoAction->setChecked(trayTrackInfo);
                        UpdateTrayToolTip();
                        PersistSettings();
                    });
                m_trayTrackInfoAction->setCheckable(true);
                m_trayTrackInfoAction->setChecked(VariantValue::Key("TrayTrackInfo").TryGet<bool>(m_config).value_or(false));
            }
            trayIconMenu->addSeparator();
            trayIconMenu->addAction(ui::Icons::Icon(ui::Glyph::Equalizer), GetString(StringID::BUTTON_SOUND_EQ), this, &MainDlg::OnSound);
            trayIconMenu->addAction(ui::Icons::Icon(ui::Glyph::Gear), GetString(StringID::BUTTON_SETTINGS), this, &MainDlg::OnOptions);
            trayIconMenu->addSeparator();
            trayIconMenu->addAction(ui::Icons::Icon(ui::Glyph::Power), GetString(StringID::MENU_QUIT), this, &MainDlg::OnQuit);

            m_systemTray = new QSystemTrayIcon(this);
            m_systemTray->setContextMenu(trayIconMenu);
            m_systemTray->setIcon(m_iconApp);
            m_systemTray->setToolTip(ToQString(AppInfo::Name));
            trayIconMenu->setDefaultAction(trayIconMenu->actions().at(0));

            // a click on a tray message (without WinToast): e.g. "update available"
            connect(m_systemTray, &QSystemTrayIcon::messageClicked, this, [this]()
                {
                    if (!m_trayMessageUrl.isEmpty())
                    {
                        OnOpenUrl(m_trayMessageUrl);
                    }
                    else
                    {
                        OnActivateWindow();
                    }
                });

            connect(m_systemTray, &QSystemTrayIcon::activated, [this](QSystemTrayIcon::ActivationReason reason)
                {
                    // a "Trigger" toggles between "hidden" and "showing" state
                    if (reason == QSystemTrayIcon::Trigger)
                    {
                        const auto diff = chrono::steady_clock::now() - m_timepointTrayContextMenuClosed;

                        // Windows bug: dismissing the Tray-Context menu leads to a "QSystemTrayIcon::Trigger" (which is wrong).
                        // So, we're investigating the case "Tray-Context menu dismissed" ourselves.
                        if (diff > 0ms && diff <= 500ms)
                        {
                            // the tray context had been closed previously. So, it's likely
                            // that is *not* a valid "Trigger"
                            return;
                        }
                        if (!m_isHidden)
                        {
                            // hide the main dialog
                            hide();
                        }
                        else
                        {
                            PrepareShowWindow();

                            // show the main dialog
                            setWindowState(Qt::WindowNoState);
                            show();
                            activateWindow();
                        }
                    }
                });
        }
        if (VariantValue::Key("TrayIcon").TryGet<bool>(m_config).value_or(true))
        {
            m_systemTray->show();
        }
        else
        {
            m_systemTray->hide();
        }
    }
}

// runs on m_raopWorker (serialized with the RAOP service (re-)starts)
void MainDlg::ConfigureDacpBrowser()
{
     // enable/disable DACP browser according to config
    const bool enabled = !VariantValue::Key("NoMediaControl").TryGet<bool>(m_config).value_or(false);

    DnsHandlePtr dacpBrowser;
    bool hasBrowser = false;

    {
        const lock_guard<mutex> guard(m_mtx);

        if (m_dialogClosed)
        {
            return;
        }
        hasBrowser = static_cast<bool>(m_dacpBrowser);
    }

    if (enabled && !hasBrowser)
    {
        dacpBrowser = m_dnsSD->BrowseForService("_dacp._tcp", this);

        if (!dacpBrowser->Succeeded())
        {
            spdlog::error("Main Dialog: failed to start DACP Browser with code: {}", dacpBrowser->ErrorCode());

            if (!m_isHidden && !m_dialogClosed)
            {
                emit ShowMessage(StringID::FAILED_TO_START_DACP_BROWSER);
            }
        }
        else
        {
            spdlog::info("Main Dialog: succeeded to start DACP Browser");

            const lock_guard<mutex> guard(m_mtx);

            if (!m_dialogClosed)
            {
                dacpBrowser.swap(m_dacpBrowser);
            }
        }
        // (a browser which wasn't taken over is stopped when leaving)
    }
    else if (!enabled && hasBrowser)
    {
        map<uint64_t, DacpServicePtr> mapDacpService;

        {
            const lock_guard<mutex> guard(m_mtx);
            dacpBrowser.swap(m_dacpBrowser);
            mapDacpService.swap(m_mapDacpService);
        }
        dacpBrowser.reset();
        mapDacpService.clear();
        spdlog::info("Main Dialog: stopped DACP Browser");

        if (!m_dialogClosed)
        {
            emit UpdateMMState();
        }
    }
}

QString MainDlg::GetString(int id) const
{
    return GetLanguageManager(m_config)->GetString(id).c_str();
}

// Queues a remote command: returns immediately, the commands are sent in order on m_dacpCommandQueue.
// (May be called on any thread, e.g. the keyboard hook thread or a SMTC event thread.)
void MainDlg::SendDacpCommand(const string& cmd)
{
    if (m_dialogClosed)
    {
        return;
    }

    // don't let the commands pile up, if the sender doesn't respond
    if (m_dacpCommandQueue.size() >= 8)
    {
        spdlog::debug("Main Dialog: dropping remote command {}, too many pending commands", cmd);
        return;
    }
    m_dacpCommandQueue.emplace_back([this, cmd]() -> void
        {
            SendDacpCommandSync(cmd);
        });
}

//
// https://openairplay.github.io/airplay-spec/audio/remote_control.html
//
// Blocks for up to ~600ms: never call this on the GUI thread or the keyboard hook thread.
//
void MainDlg::SendDacpCommandSync(const string& cmd)
{
    unique_lock<mutex> sync(m_mtx);

    if (m_currentDacpID.airPlay2 && m_currentDacpID.id)
    {
        // AirPlay 2 senders are remote controlled through the session's event channel
        auto raopServer = m_raopServer;
        sync.unlock();

        if (!raopServer)
        {
            return;
        }
        try
        {
            auto asyncSendCommand = async(launch::async, [raopServer = std::move(raopServer), cmd]() -> void
                {
                    const bool ok = raopServer->SendAirPlay2Command(cmd);
                    spdlog::debug("SendAirPlay2Command({}) result: {}", cmd, ok);
                });
            if (asyncSendCommand.wait_for(300ms) == future_status::timeout)
            {
                sync.lock();
                m_listAsyncOperations.emplace_back(std::move(asyncSendCommand));
            }
        }
        catch (const exception& e)
        {
            spdlog::error("Main Dialog: failed to SendAirPlay2Command({}): {}", cmd, e.what());
        }
        return;
    }
    auto entry = m_mapDacpService.find(m_currentDacpID.id);

    if (entry != m_mapDacpService.end())
    {
        DacpID dacpID;

        try
        {
            dacpID = m_currentDacpID;
        }
        catch (...)
        {
            return;
        }
        auto dacpService = entry->second;
        sync.unlock();

        const uint16_t port = dacpService->GetPort(300);

        if (port)
        {
            dacpID.port = port;

            try
            {
                auto asyncSendDacpCommand = async(launch::async, [this, cmd, dacpID = std::move(dacpID),
                    dacpService = std::move(dacpService)]() -> void
                    {
                        int status = RaopServer::SendDacpCommand(dacpID, cmd);
                        spdlog::debug("SendDacpCommand({}) result: {}", cmd, status);

                        if (status == -1)
                        {
                            // connection error
                            try
                            {
                                // the DACP port may have changed so we
                                // try to re-resolve the service
                                dacpService->Resolve();

                                auto copyDacpID = dacpID;
                                copyDacpID.port = dacpService->GetPort(500);

                                if (copyDacpID.port)
                                {
                                    unique_lock<mutex> sync(m_mtx);

                                    if (copyDacpID.id != m_currentDacpID.id)
                                    {
                                        // current dacpID has changed meanwhile -> do nothing
                                        return;
                                    }
                                    sync.unlock();

                                    status = RaopServer::SendDacpCommand(copyDacpID, cmd);
                                    spdlog::debug("retried SendDacpCommand({}) result: {}", cmd, status);
                                }
                                else
                                {
                                    spdlog::debug("retried SendDacpCommand({}) timed out", cmd);
                                    return;
                                }
                            }
                            catch (...)
                            {
                                return;
                            }
                        }
                        // Forbidden?
                        else if (status == 403)
                        {
                            unique_lock<mutex> sync(m_mtx);

                            if (m_currentDacpID.id == dacpID.id)
                            {
                                // clear current DACP id and update MM status
                                m_currentDacpID.id = 0;
                                sync.unlock();

                                try
                                {
                                    emit UpdateMMState();
                                }
                                catch (const exception& e)
                                {
                                    spdlog::error("failed to emit UpdateMMState: {}", e.what());
                                }
                            }
                        }
                    });
                if (asyncSendDacpCommand.wait_for(300ms) == future_status::timeout)
                {
                    sync.lock();
                    m_listAsyncOperations.emplace_back(std::move(asyncSendDacpCommand));
                }
            }
            catch (const exception& e)
            {
                spdlog::error("Main Dialog: failed to SendDacpDommand({}): {}", cmd, e.what());
            }
        }
    }
    else
    {
        spdlog::info("Main Dialog: could not SendDacpDommand({}): found no remote DACP server for ID {}", cmd, m_currentDacpID.id);
    }
}

// Callback sent by RAOP service: "service created"
void MainDlg::OnCreateRaopService(bool success) noexcept
{
    try
    {
        if (!success)
        {
            // inform the user that we've failed to create the service
            spdlog::debug("Main Dialog: emitting RAOP Service check ShowMessage");

            if (!m_dialogClosed)
            {
                emit ShowMessage(StringID::TROUBLE_SHOOT_RAOP_SERVICE);
            }
        }
        else
        {
            ShowStatus(GetString(StringID::STATUS_READY));
        }
        spdlog::debug("Main Dialog: RAOP Service created: {}", success);
    }
    catch (const exception& e)
    {
        spdlog::error("failed show status: {}", e.what());
    }
}

// Callback sent by RAOP service: DMAP info arrived
void MainDlg::OnSetCurrentDmapInfo(DmapInfo&& dmapInfo) noexcept
{
    try
    {
        ShowDmapInfo(dmapInfo.album.c_str(), dmapInfo.track.c_str(), dmapInfo.artist.c_str());
    }
    catch (const exception& e)
    {
        spdlog::error("failed to ShowDmapInfo: {}", e.what());
    }
}

// Callback sent by RAOP service: image info arrived
void MainDlg::OnSetCurrentImage(const char* data, size_t dataLen, string&& imageType) noexcept
{
    try
    {
        spdlog::debug("OnSetCurrentImage: {}", imageType);
        
        ImageQueueItemPtr item;
        uint64_t timePointShowAlbumArt = 0;

        if (imageType == "NONE"s)
        {
            // show standard image with a slight delay (2 seconds)
            item = make_unique<ImageQueueItem>(QByteArray{}, std::move(imageType));
            
            // setup a delay timer
            timePointShowAlbumArt = ((uint64_t) ::time(NULL)) + 2ull;
        }
        else
        {
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
            item = make_unique<ImageQueueItem>(QByteArray{ data, (int)(dataLen) }, std::move(imageType));
#else
            item = make_unique<ImageQueueItem>(QByteArray{ data, (qsizetype)(dataLen) }, std::move(imageType));
#endif
        }
        {
            const lock_guard<mutex> guard(m_mtx);
            
            // queue the image item
            m_imageQueue.emplace_back(std::move(item));

            // set/reset the timer
            m_timePointShowAlbumArt = timePointShowAlbumArt;
        }
        if (timePointShowAlbumArt == 0)
        {
            // call Qt slot immediately, if we have a real album art image
            ShowAlbumArt();
        }
    }
    catch (const exception& e)
    {
        spdlog::error("failed to ShowAlbumArt: {}", e.what());
    }
}

// Callback sent by RAOP service: DACP remote control announced
void MainDlg::OnSetCurrentDacpID(DacpID&& dacpID) noexcept
{
    spdlog::info("Main Dialog: OnSetCurrentDacpID {:X}, {}. From IP: {}", dacpID.id, dacpID.activeRemote, dacpID.remoteIP);

    bool bPostNewState = false;
    
    {
        // store the announced id as "current DacpID"
        const lock_guard<mutex> guard(m_mtx);
        m_currentDacpID = std::move(dacpID);

        if (m_currentDacpID.id == 0 || m_currentDacpID.airPlay2 || m_mapDacpService.find(m_currentDacpID.id) != m_mapDacpService.end())
        {
            bPostNewState = true;
        }
    }
    if (bPostNewState && !m_dialogClosed)
    {
        try
        {
            emit UpdateMMState();
        }
        catch (const exception& e)
        {
            spdlog::error("failed to emit UpdateMMState: {}", e.what());
        }
    }
}

// Callback sent by DACP browser: a DACP server registered/unregistered
void MainDlg::OnDNSServiceBrowseReply(
    bool registered,
    uint32_t interfaceIndex,
    const char* servicename,
    const char* regtype,
    const char* replydomain) noexcept
{
    if (servicename)
    {
        try
        {
            string	serviceName{ servicename };
            const uint64_t dacpID = HexToInteger(serviceName);

            if (registered)
            {
                string	regType{ regtype ? regtype : ""s };
                string	replyDomain{ replydomain ? replydomain : ""s };

                spdlog::info("Main Dialog: OnDNSServiceBrowseReply registered: {}.{}{}", serviceName, regType, replydomain);

                // try to lookup an existing entry
                DacpServicePtr dacpService;

                {
                    const lock_guard<mutex> guard(m_mtx);
                    auto entry = m_mapDacpService.find(dacpID);

                    if (entry != m_mapDacpService.end())
                    {
                        dacpService = entry->second;
                    }
                }
                if (dacpService)
                {
                    if (!dacpService->IsResolved())
                    {
                        spdlog::debug("Main Dialog: {} is currently resolving, so we don't need to register a new entry", serviceName);
                        return;
                    }
                    dacpService.reset();
                }
                assert(!dacpService);

                // create new item which we will insert into the map
                dacpService = make_shared<DacpService>(m_dnsSD, interfaceIndex,
                    std::move(serviceName),
                    std::move(regType),
                    std::move(replyDomain));

                {
                    unique_lock<mutex> sync(m_mtx);

                    if (!m_dialogClosed)
                    {
                        dacpService.swap(m_mapDacpService[dacpID]);

                        if (dacpID == m_currentDacpID.id)
                        {
                            sync.unlock();

                            try
                            {
                                emit UpdateMMState();
                            }
                            catch (const exception& e)
                            {
                                spdlog::error("failed to emit UpdateMMState: {}", e.what());
                            }
                        }
                    }
                }
            }
            else
            {
                spdlog::info("Main Dialog: OnDNSServiceBrowseReply unregistered: {}", serviceName);

                auto asyncRemove = async(launch::async, [this](const uint64_t dacpID) -> void
                    {
                        DacpServicePtr	dacpService;

                        {
                            const lock_guard<mutex> guard(m_mtx);
                            auto e = m_mapDacpService.find(dacpID);

                            if (e != m_mapDacpService.end())
                            {
                                dacpService = std::move(e->second);
                                m_mapDacpService.erase(e);
                                spdlog::debug("removed DACP service {:X} from map", dacpID);
                            }
                        }
                        if (dacpService)
                        {
                            dacpService.reset();

                            if (!m_dialogClosed)
                            {
                                try
                                {
                                    emit UpdateMMState();
                                }
                                catch (const exception& e)
                                {
                                    spdlog::error("failed to emit UpdateMMState: {}", e.what());
                                }
                            }
                        }
                    }, dacpID);

                if (asyncRemove.wait_for(100ms) == future_status::timeout)
                {
                    const lock_guard<mutex> guard(m_mtx);
                    m_listAsyncOperations.emplace_back(std::move(asyncRemove));
                }
            }
        }
        catch (const exception& e)
        {
            spdlog::error("OnDNSServiceBrowseReply failed: {}", e.what());
        }
    }
}

// Widget slot: ShowMessage
void MainDlg::OnShowMessage(int text)
{
    if (text == StringID::RECONFIG_RAOP_SERVICE)
    {
        RestartRaopService();
    }
    else
    {
        spdlog::debug("Main Dialog: showing MessageBox: {}", GetLanguageManager(m_config)->GetString(text));
        ShowMessageBox(m_config, text, this);
    }
}

// GUI thread: requests a restart of the RAOP service with the current config
void MainDlg::RestartRaopService()
{
    if (m_dialogClosed)
    {
        return;
    }
    bool serviceWasStreaming = false;

    {
        // disable the RAOP service, so that no new clients can connect
        // while we're restarting the RAOP service
        shared_ptr<RaopServer> raopServer;
        {
            const lock_guard<mutex> guard(m_mtx);
            raopServer = m_raopServer;
        }
        serviceWasStreaming = raopServer && raopServer->EnableServer(false);
    }
    if (serviceWasStreaming)
    {
        // inform the user that the current playing stream will be interrupted
        ShowMessageBox(m_config, StringID::RECONFIG_RAOP_SERVICE, this);

        if (m_dialogClosed)
        {
            // the app has been closed while the message box was open
            return;
        }
    }
    spdlog::info("restarting the RAOP service...");

    // Coalesce the requests: a restart, which hasn't begun yet, picks up the current config anyway.
    // The restarts run on a single worker, so two services never publish the same name at once.
    if (!m_raopRestartPending.exchange(true))
    {
        m_raopWorker.emplace_back([this]() -> void
            {
                RunRaopServiceRestart();
            });
    }
}

// runs on m_raopWorker
void MainDlg::RunRaopServiceRestart() noexcept
{
    try
    {
        // requests from now on need another run
        m_raopRestartPending = false;

        shared_ptr<RaopServer> raopServer;

        {
            const lock_guard<mutex> guard(m_mtx);

            if (m_dialogClosed)
            {
                return;
            }
            raopServer.swap(m_raopServer);
        }
        // terminate the old service (unpublishes it)
        raopServer.reset();

        if (m_dialogClosed)
        {
            return;
        }

        // now, we can safely change the DnsSD method
        m_dnsSD->SetForceNative(VariantValue::Key("ForceNativeDnsSD").TryGet<bool>(m_config).value_or(false));

        // start new service with the current config
        raopServer = make_shared<RaopServer>(m_config, m_dnsSD, this);

        {
            const lock_guard<mutex> guard(m_mtx);

            if (!m_dialogClosed)
            {
                raopServer.swap(m_raopServer);
            }
        }
        // if we've been closed meanwhile, the new service is terminated right here
        raopServer.reset();
    }
    catch (const exception& e)
    {
        spdlog::error("failed to (re-)start the RAOP service: {}", e.what());
    }
    catch (...)
    {
        spdlog::error("failed to (re-)start the RAOP service");
    }
}

// Widget slot: UpdateMMState
bool MainDlg::IsRemoteControlAvailable() const
{
    // m_mtx must be held
    // (with media control switched off, the buttons stay disabled, also for AirPlay 2)
    return m_mediaControlEnabled && m_currentDacpID.id != 0 &&
        (m_currentDacpID.airPlay2 || m_mapDacpService.find(m_currentDacpID.id) != m_mapDacpService.end());
}

// true, if Windows routes the media keys to us via the SystemMediaTransportControls
bool MainDlg::IsSystemMediaControlActive() const noexcept
{
    return m_multimediaStateReceiver && m_multimediaStateReceiver->IsActive();
}

// a sender is connected (AirPlay 1 or 2)
bool MainDlg::HasActiveSession()
{
    shared_ptr<RaopServer> raopServer;
    {
        const lock_guard<mutex> guard(m_mtx);
        raopServer = m_raopServer;
    }
    int duration = 0;
    int position = 0;
    string clientID;

    return raopServer && raopServer->GetProgress(duration, position, clientID);
}

void MainDlg::OnUpdateMMState()
{
    unique_lock<mutex> sync(m_mtx);

    const bool enabled = IsRemoteControlAvailable() && !m_dialogClosed;
    m_remoteControlAvailable = enabled;

    sync.unlock();

    spdlog::debug("OnUpdateMMState {}", enabled);

    m_view->SetRemoteControlAvailable(enabled);

    if (m_miniPlayer)
    {
        m_miniPlayer->SetRemoteControlAvailable(enabled);
    }
    m_multimediaStateReceiver->OnUpdateMMState(enabled);
}

void MainDlg::OnPlayState(bool isPlaying)
{
    unique_lock<mutex> sync(m_mtx);

    const bool wasPlaying = m_isPlaying;
    m_isPlaying = isPlaying;

    const bool enabled = IsRemoteControlAvailable() && !m_dialogClosed;
    m_remoteControlAvailable = enabled;

    sync.unlock();

    m_view->PlayPauseButton()->SetGlyph(enabled && isPlaying ? ui::Glyph::Pause : ui::Glyph::Play, true);
    m_view->SetPlaying(isPlaying);

    if (m_miniPlayer)
    {
        m_miniPlayer->PlayPauseButton()->SetGlyph(enabled && isPlaying ? ui::Glyph::Pause : ui::Glyph::Play, true);
        m_miniPlayer->SetPlaying(isPlaying);
    }
    UpdateMultimediaControlAccessibleNames();
    UpdateStatus();

    if (wasPlaying != isPlaying)
    {
        m_multimediaStateReceiver->OnUpdatePlayState(isPlaying);
        OnUpdateTray();
    }
}

void MainDlg::OnDmapInfo(QString album, QString track, QString artist)
{
    const lock_guard<recursive_mutex> guard(m_mtxTitleInfo);

    m_strCurrentArtist = std::move(artist);
    m_strCurrentTrack = std::move(track);
    m_strCurrentAlbum = std::move(album);

    UpdateNowPlaying();
    OnUpdateTray();
}

void MainDlg::OnUpdateTray()
{
    {
        const lock_guard<recursive_mutex> guard(m_mtxTitleInfo);

        if (m_isPlaying)
        {
            if ((!m_strCurrentTrack.isEmpty() || !m_strCurrentArtist.isEmpty()) &&
                (m_strCurrentTrack != m_strCurrentTrackInTray || m_strCurrentArtist != m_strCurrentArtistInTray))
            {
                if (m_bUseWinToast)
                {
                    WinToast::instance()->clear();
                }
                m_strCurrentTrackInTray = m_strCurrentTrack;
                m_strCurrentArtistInTray = m_strCurrentArtist;

                if (m_isHidden)
                {
                    // wait 1000ms to be sure the album art has arrived as well
                    m_timePointShowToastMessage = (chrono::steady_clock::now() + 1000ms).time_since_epoch().count();
                }
            }
        }
        else
        {
            m_strCurrentTrackInTray.clear();
            m_strCurrentArtistInTray.clear();
            m_timePointShowToastMessage = 0;
        }
    }
    UpdateTrayToolTip();
    m_multimediaStateReceiver->OnUpdateTrackInfo();
}

// GUI thread: "Sonora Play", the track (if "Now Playing" is shown in the tray), the sender and the connection
void MainDlg::UpdateTrayToolTip()
{
    if (!m_systemTray)
    {
        return;
    }
    // (Windows cuts tooltips of tray icons after 127 characters)
    constexpr int maxLength = 127;
    QString toolTip = ToQString(AppInfo::Name);

    {
        const lock_guard<recursive_mutex> guard(m_mtxTitleInfo);

        if (m_isPlaying && QSystemTrayIcon::supportsMessages() &&
            VariantValue::Key("TrayTrackInfo").TryGet<bool>(m_config).value_or(false) &&
            (!m_strCurrentTrack.isEmpty() || !m_strCurrentArtist.isEmpty()))
        {
            QString track = m_strCurrentArtist;

            if (!m_strCurrentTrack.isEmpty())
            {
                track += (track.isEmpty() ? QString{} : QStringLiteral(" - ")) + m_strCurrentTrack;
            }
            if (track.length() > 70)
            {
                track = track.left(67) + QStringLiteral("...");
            }
            toolTip += QStringLiteral("\n") + track;
        }
    }
    if (!m_connectedClient.isEmpty())
    {
        toolTip += QStringLiteral("\n") + GetString(StringID::STATUS_CONNECTED) + m_connectedClient;
    }
    const QString connection = ShortConnectionInfo(m_connectionInfo);

    if (!connection.isEmpty() && toolTip.length() + 1 + connection.length() <= maxLength)
    {
        toolTip += QStringLiteral("\n") + connection;
    }
    if (toolTip.length() > maxLength)
    {
        toolTip = toolTip.left(maxLength - 3) + QStringLiteral("...");
    }
    if (m_systemTray->toolTip() != toolTip)
    {
        m_systemTray->setToolTip(toolTip);
    }
}

// Widget slot: ShowToastMessage
void MainDlg::OnShowToastMessage()
{
    if (m_isHidden &&
        m_systemTray && QSystemTrayIcon::supportsMessages() && VariantValue::Key("TrayTrackInfo").TryGet<bool>(m_config).value_or(false))
    {
        const lock_guard<recursive_mutex> guard(m_mtxTitleInfo);

        // show toast, if ...
        //    - there is information to show
        //    - no new information is pending
        if ((!m_strCurrentArtistInTray.isEmpty() || !m_strCurrentTrackInTray.isEmpty()) && m_timePointShowToastMessage.load() == 0)
        {
            QIcon ico;

            if (!m_currentArt.isNull())
            {
                ico.addPixmap(QPixmap::fromImage(m_currentArt));
            }
            else
            {
                ico = m_iconApp;
            }
            if (m_bUseWinToast)
            {
                // Note: the handler is owned by WinToast and may outlive this dialog,
                // its callbacks are invoked on a WinRT thread.
                class WinToastHandler
                    : public IWinToastHandler
                {
                private:
                    wstring m_pathImageFile;
                    const shared_ptr<ToastActivationTarget> m_target;

                public:
                    WinToastHandler(const vector<unsigned char>& imagePng, uint64_t imagePostFix,
                        shared_ptr<ToastActivationTarget> target)
                        : m_target{ std::move(target) }
                    {
                        if (!imagePng.empty())
                        {
                            // Unicode aware: the temp path contains the user name
                            wchar_t buf[MAX_PATH + 1]{};
                            const DWORD count = ::GetTempPathW(MAX_PATH + 1, buf);

                            if (count > 0 && count <= MAX_PATH)
                            {
                                try
                                {
                                    m_pathImageFile.assign(buf, count);
                                    m_pathImageFile += L"SonoraPlay_TempAlbumArt_" + to_wstring(imagePostFix) + L".png";

                                    QFile file(QString::fromStdWString(m_pathImageFile));
                                    const auto size = static_cast<qint64>(imagePng.size());

                                    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
                                        file.write(reinterpret_cast<const char*>(imagePng.data()), size) != size)
                                    {
                                        throw runtime_error("can not save image to file");
                                    }
                                }
                                catch(...)
                                {
                                    if (!m_pathImageFile.empty())
                                    {
                                        ::DeleteFileW(m_pathImageFile.c_str());
                                    }
                                    m_pathImageFile.clear();
                                }
                            }
                        }
                    }

                    ~WinToastHandler()
                    {
                        // (no logging: we might get destroyed after the logger during process exit)
                        if (!m_pathImageFile.empty())
                        {
                            ::DeleteFileW(m_pathImageFile.c_str());
                        }
                    }

                    bool HasImage() const noexcept
                    {
                        return !m_pathImageFile.empty();
                    }

                    const wstring& GetImagePath() const noexcept
                    {
                        return m_pathImageFile;
                    }

                protected:
                    // WinToast Events implementation
                    void toastActivated() const override
                    {
                        // a click on the toast brings up the main window
                        Activate();
                    }

                    void toastActivated(int) const override
                    {
                        Activate();
                    }

                    void toastActivated(std::wstring) const override
                    {
                        Activate();
                    }

                    void toastDismissed(WinToastDismissalReason) const override
                    {
                    }

                    void toastFailed() const override
                    {
                    }

                private:
                    void Activate() const noexcept
                    {
                        if (m_target)
                        {
                            m_target->Activate();
                        }
                    }
                };

                auto handler = make_unique<WinToastHandler>(!m_currentArt.isNull() ? m_currentArtPng : vector<unsigned char>{},
                    ++m_fileImagePostFix, m_toastActivationTarget);

                WinToastTemplate toastMessage = WinToastTemplate(handler->HasImage() ?
                    WinToastTemplate::ImageAndText02 : WinToastTemplate::Text02);

                if (handler->HasImage())
                {
                    toastMessage.setImagePath(handler->GetImagePath());
                }
                toastMessage.setTextField(m_strCurrentArtistInTray.toStdWString(), WinToastTemplate::FirstLine);
                toastMessage.setTextField(m_strCurrentTrackInTray.toStdWString(), WinToastTemplate::SecondLine);
                toastMessage.setAudioOption(WinToastTemplate::AudioOption::Silent);

                // if you don't see any toast messages ... notifications are probably disabled on your system!
                if (WinToast::instance()->showToast(toastMessage, handler.release()) < 0)
                {
                    spdlog::error("WinToast::showToast failed");
                    m_trayMessageUrl.clear();
                    m_systemTray->showMessage(m_strCurrentArtistInTray, m_strCurrentTrackInTray, ico);
                }
            }
            else
            {
                m_trayMessageUrl.clear();
                m_systemTray->showMessage(m_strCurrentArtistInTray, m_strCurrentTrackInTray, ico);
            }
        }
    }
    m_multimediaStateReceiver->OnUpdateTrackInfo();
}

// Widget slot: ShowAdArt
void MainDlg::OnShowAdArt()
{
    {
        const lock_guard<recursive_mutex> guard(m_mtxTitleInfo);

        m_currentArt = QImage{};
        UpdateAlbumArtCache();
    }
    UpdateNowPlaying();
    m_multimediaStateReceiver->OnUpdateTrackInfo();
}

// GUI thread, m_mtxTitleInfo must be held:
// encode the album art for GetTrackInfo, which is called on other threads
void MainDlg::UpdateAlbumArtCache()
{
    if (!m_currentArt.isNull())
    {
        // (thumbnails: toasts, the Windows media overlay)
        constexpr int maxSize = 300;
        const QImage art = m_currentArt.width() > maxSize || m_currentArt.height() > maxSize ?
            m_currentArt.scaled(maxSize, maxSize, Qt::KeepAspectRatio, Qt::SmoothTransformation) : m_currentArt;

        m_currentArtPng = EncodePng(art);
    }
    else
    {
        m_currentArtPng.clear();
    }
}

// Widget slot: show album art
void MainDlg::OnAlbumArt()
{
    ImageQueueItemPtr item;
    {
        const lock_guard<mutex> guard(m_mtx);

        if (!m_imageQueue.empty())
        {
            do
            {
                item = std::move(m_imageQueue.front());
                m_imageQueue.pop_front();
            } while (!m_imageQueue.empty());
        }
        else
        {
            return;
        }
    }
    assert(item);

    try
    {
        const lock_guard<recursive_mutex> guard(m_mtxTitleInfo);

        if (item->second == "NONE"s)
        {
            m_currentArt = QImage{};
            UpdateAlbumArtCache();
        }
        else
        {
            QImage albumArt;

            if (albumArt.loadFromData(item->first, item->second.c_str()))
            {
                m_currentArt = albumArt.convertToFormat(QImage::Format_ARGB32_Premultiplied);
                UpdateAlbumArtCache();
            }
        }
        UpdateNowPlaying();
    }
    catch (const exception& e)
    {
        spdlog::error("failed to show the album art: {}", e.what());
    }
    m_multimediaStateReceiver->OnUpdateTrackInfo();
}

// Widget slot: UpdateWidgets
void MainDlg::OnUpdateWidgets()
{
    if (!m_view)
    {
        return;
    }
    if (VariantValue::Key("ShowToolTips").TryGet<bool>(m_config).value_or(false))
    {
        m_view->PreviousButton()->setToolTip(GetString(StringID::TOOLTIP_PREV_TRACK));
        m_view->NextButton()->setToolTip(GetString(StringID::TOOLTIP_NEXT_TRACK));
        m_view->PlayPauseButton()->setToolTip(GetString(StringID::TOOLTIP_PLAY_PAUSE));
    }
    else
    {
        const QString emtpy;
        m_view->PreviousButton()->setToolTip(emtpy);
        m_view->NextButton()->setToolTip(emtpy);
        m_view->PlayPauseButton()->setToolTip(emtpy);
    }
    UpdateMultimediaControlAccessibleNames();

    // the AirPlay name: in the status and in the hint how to connect
    const QString name = QString::fromStdString(VariantValue::Key("APname").Get<string>(m_config));
    m_view->SetIdleTexts(GetString(StringID::NOW_PLAYING_WAITING), GetString(StringID::NOW_PLAYING_HINT).arg(name));
    UpdateStatus();
    UpdateNowPlaying();
}

// Widget slot: ShowStatus ("ready": the RAOP service has been created)
void MainDlg::OnShowStatus(QString status)
{
    if (m_connectedClient.isEmpty() && m_view)
    {
        m_view->SetStatus(ui::TurntableView::Status::Ready, status + QStringLiteral(" \u00B7 ") +
            QString::fromStdString(VariantValue::Key("APname").Get<string>(m_config)));
    }
}

// Widget slot: SetProgressInfo
void MainDlg::OnProgressInfo(int currentSeconds, int totalSeconds, QString connectedClient)
{
    m_labelTotalTimeTitleInfo->SetValue(currentSeconds, totalSeconds);

    QString elapsed;

    if (totalSeconds > 0 && currentSeconds >= 0 && currentSeconds <= totalSeconds)
    {
        elapsed = TimeLabel::FormatTimeInfo(currentSeconds);
    }
    else
    {
        elapsed = currentSeconds > 0 ? TimeLabel::FormatTimeInfo(currentSeconds) : TimeLabel::undefinedTimeLabel;
    }
    m_view->SetProgress(currentSeconds, totalSeconds, elapsed);

    const bool clientChanged = m_connectedClient != connectedClient;

    if (clientChanged)
    {
        m_connectedClient = connectedClient;

        // a new sender: the mini player may show up by itself again
        m_miniPlayerDismissed = false;
        UpdateTrayToolTip();
    }
    const bool session = !m_connectedClient.isEmpty();
    m_view->SetSession(session);

    if (m_miniPlayer)
    {
        m_miniPlayer->SetSession(session);
        m_miniPlayer->SetProgress(session && totalSeconds > 0 ?
            std::optional<qreal>(std::clamp(static_cast<qreal>(currentSeconds) / totalSeconds, 0., 1.)) : std::nullopt);
    }
    UpdateStatus();

    if (clientChanged)
    {
        UpdateNowPlaying();
        UpdateVolumeLevel();
        UpdateMiniPlayer();
    }
}

// the user's playback settings, as shown with the connection details
QString MainDlg::GetPlaybackInfo() const
{
    const auto preset = AppSettings::GetLatencyPreset(m_config);
    QString info = GetString(StringID::CONNECTION_LATENCY).arg(GetString(AppSettings::GetLatencyPresetNameId(preset)));

    if (AppSettings::IsExclusiveOutput(m_config))
    {
        info += QStringLiteral(", ") + GetString(StringID::CONNECTION_EXCLUSIVE);
    }
    return info;
}

// Widget slot: SetConnectionInfo
void MainDlg::OnConnectionInfo(QString info)
{
    const bool show = VariantValue::Key("ShowConnectionInfo").TryGet<bool>(m_config).value_or(true);

    if (m_connectionInfo != info)
    {
        m_connectionInfo = info;

        if (!info.isEmpty())
        {
            spdlog::info("Connection: {}", info.toStdString());
        }
        UpdateTrayToolTip();
    }
    // a short caption ("AirPlay 2 · ALAC 48 kHz · 24-bit"), the details as its tooltip:
    // protocol, codec, format, encryption + latency preset, output mode
    const QString details = info.isEmpty() ? QString{} : info + QStringLiteral(" | ") + GetPlaybackInfo();

    // "AirPlay 2" at the top, "ALAC 48 kHz · 24-bit" below the track
    const QString dot = QStringLiteral(" · ");
    const QString compact = CompactConnectionInfo(info);
    m_view->SetProtocol(compact.section(dot, 0, 0));
    m_view->SetCaption(show ? compact.section(dot, 1) : QString{}, details);
}

// Widget slot: "This process should end"
void MainDlg::OnQuit()
{
    // a real quit: the close events don't just hide the window
    m_quitRequested = true;

    if (m_systemTray)
    {
        m_systemTray->hide();
    }
    m_app->setQuitOnLastWindowClosed(true);
    close();
    m_app->quit();
}

// Widget override: the dialog is closing -> hide it in the tray, or end/shutdown
void MainDlg::closeEvent(QCloseEvent* event)
{
    // The close button, Alt+F4 and "Close window" of the taskbar hide the window, while the tray icon can
    // bring it back. Quitting (menu, tray) and the end of the Windows session close it for real.
    if (!m_quitRequested && !m_shutdownDone && !m_sessionEnding && !m_dialogClosed && CanHideToTray())
    {
        event->ignore();
        spdlog::info("closing the window: hidden in the tray");

        StoreWindowGeometry(false);
        hide();
        PersistSettings();
        ShowCloseToTrayHint();
        return;
    }
    {
        // apply a wait cursor, because shutting down the services may take a few seconds (in edge cases)
        QApplication::setOverrideCursor(Qt::WaitCursor);
        const ScopeContext restoreOverrideCursor([]() {
            QApplication::restoreOverrideCursor();
            });

        Shutdown();
    }
    QWidget::closeEvent(event);
}

// once: tells that Sonora Play goes on in the tray when its window is closed
void MainDlg::ShowCloseToTrayHint()
{
    if (VariantValue::Key("CloseToTrayHintShown").TryGet<bool>(m_config).value_or(false))
    {
        return;
    }
    VariantValue::Key("CloseToTrayHintShown").Set(m_config, true);
    PersistSettings();

    const QString title = ToQString(AppInfo::Name);
    const QString text = GetString(StringID::HINT_CLOSE_TO_TRAY);

    if (m_bUseWinToast)
    {
        // Note: the handler is owned by WinToast and may outlive this dialog,
        // its callbacks are invoked on a WinRT thread.
        class HintToastHandler
            : public IWinToastHandler
        {
        public:
            explicit HintToastHandler(shared_ptr<ToastActivationTarget> target)
                : m_target{ std::move(target) }
            {
            }

        protected:
            // a click on the hint brings up the window again
            void toastActivated() const override
            {
                Activate();
            }

            void toastActivated(int) const override
            {
                Activate();
            }

            void toastActivated(std::wstring) const override
            {
                Activate();
            }

            void toastDismissed(WinToastDismissalReason) const override
            {
            }

            void toastFailed() const override
            {
            }

        private:
            void Activate() const noexcept
            {
                if (m_target)
                {
                    m_target->Activate();
                }
            }

            const shared_ptr<ToastActivationTarget> m_target;
        };

        WinToastTemplate toastMessage(WinToastTemplate::Text02);

        toastMessage.setTextField(title.toStdWString(), WinToastTemplate::FirstLine);
        toastMessage.setTextField(text.toStdWString(), WinToastTemplate::SecondLine);
        toastMessage.setAudioOption(WinToastTemplate::AudioOption::Silent);

        // (WinToast owns the handler, also if it fails)
        if (WinToast::instance()->showToast(toastMessage, new HintToastHandler(m_toastActivationTarget)) >= 0)
        {
            return;
        }
        spdlog::error("WinToast::showToast failed");
    }
    if (m_systemTray && m_systemTray->isVisible() && QSystemTrayIcon::supportsMessages())
    {
        m_trayMessageUrl.clear();
        m_systemTray->showMessage(title, text, m_iconApp);
    }
}

// Widget override: native (Windows) messages
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
bool MainDlg::nativeEvent(const QByteArray& eventType, void* message, qintptr* result)
#else
bool MainDlg::nativeEvent(const QByteArray& eventType, void* message, long* result)
#endif
{
    if (message && eventType == "windows_generic_MSG")
    {
        const MSG* msg = static_cast<const MSG*>(message);

        if (msg->message == WM_QUERYENDSESSION || (msg->message == WM_ENDSESSION && msg->wParam))
        {
            // Windows ends the session (logoff, shutdown, restart, update):
            // the process may be terminated without any further notice
            spdlog::info("session end: saving the settings");

            // (closing the window ends the app now, it isn't hidden in the tray)
            m_sessionEnding = true;
            PersistSettings();
        }
        else if (msg->message == WM_ENDSESSION && !msg->wParam)
        {
            // the session goes on after all
            m_sessionEnding = false;
        }
    }
    // let Qt handle the message as well
    return QWidget::nativeEvent(eventType, message, result);
}

// Widget override: Window shows up
void MainDlg::showEvent(QShowEvent* event)
{
    m_isHidden = false;
    spdlog::debug("showEvent");

    // the main window is back: the mini player goes (unless it's shown always)
    m_miniPlayerManual = false;
    m_miniPlayerDismissed = false;
    UpdateMiniPlayer();

    if (m_volumeTimer)
    {
        UpdateVolumeLevel();
        m_volumeTimer->start();
    }

    const bool firstShowEvent = m_firstShowEvent;

    if (firstShowEvent)
    {
        // initialize System Integrated Multimedia Control
        InitializeSystemIntegration();

        // (with a tray icon, Start() doesn't even show the window)
        if (VariantValue::Key("StartMinimized").TryGet<bool>(m_config).value_or(false))
        {
            spdlog::info("start minimized");
            Minimize();
        }
    }
    else
    {
        if (m_ackShowEvent.load() == 0)
        {
            // this is an Event *not* issued by us
            // so we need to re-issue it correctly
            m_asyncTasks.emplace_back([this]{
                this_thread::sleep_for(10ms);
                spdlog::debug("re-issue ShowWindow Event");
                ActivateWindow();
            });
            return;
        }
    }
    emit UpdateWidgets();
    QWidget::showEvent(event);
}

// GUI thread: once, before the window is shown for the first time (or instead of it)
void MainDlg::InitializeSystemIntegration()
{
    if (!m_firstShowEvent.exchange(false))
    {
        return;
    }
    // (winId() creates the native window, also if it's never shown)
    m_multimediaStateReceiver->Initialize(this, this, reinterpret_cast<NativeWindowHandle>(this->winId()));
}

// the window can be hidden: the tray icon brings it back
bool MainDlg::CanHideToTray() const
{
    return QSystemTrayIcon::isSystemTrayAvailable() && m_systemTray &&
        VariantValue::Key("TrayIcon").TryGet<bool>(m_config).value_or(true);
}

// GUI thread, called once by main()
void MainDlg::Start()
{
    const bool startMinimized = VariantValue::Key("StartMinimized").TryGet<bool>(m_config).value_or(false);

    if ((m_startInBackground || startMinimized) && CanHideToTray())
    {
        // tray only: the window isn't shown at all
        spdlog::info("starting in the background");
        InitializeSystemIntegration();

        m_isHidden = true;
        emit UpdateWidgets();
        return;
    }
    if (m_startInBackground)
    {
        // no tray icon: the taskbar has to bring the window back
        showMinimized();
        return;
    }
    show();
}

void MainDlg::Minimize()
{
    setWindowState(Qt::WindowMinimized);

    // only hide Window, if we do have a tray icon
    // otherwise we won't be able to restore the Window again
    if (QSystemTrayIcon::isSystemTrayAvailable() && VariantValue::Key("TrayIcon").TryGet<bool>(m_config).value_or(true))
    {
        auto asyncHideWindow = async(launch::async, [this]() -> void
        {
            this_thread::sleep_for(100ms);
            HideWindow();
        });
        const lock_guard<mutex> guard(m_mtx);
        m_listAsyncOperations.emplace_back(std::move(asyncHideWindow));
    }
}

// Widget override: Window is collapsing
void MainDlg::hideEvent(QHideEvent* event)
{
    m_isHidden = true;

    if (m_volumeTimer)
    {
        m_volumeTimer->stop();
    }
    spdlog::debug("hideEvent");
    QWidget::hideEvent(event);
    UpdateMiniPlayer();
}

// Widget override: minimized, restored
void MainDlg::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);

    if (event->type() == QEvent::WindowStateChange)
    {
        if (m_view)
        {
            // (no turning record in a minimized window)
            m_view->RefreshAnimation();
        }
        if (!isMinimized() && isVisible())
        {
            m_miniPlayerManual = false;
            m_miniPlayerDismissed = false;
        }
        UpdateMiniPlayer();
    }
}

// Widget slot: HideWindow
void MainDlg::OnHideWindow()
{
    // show the main dialog
    hide();
}

// Widget slot: ActivateWindow
void MainDlg::OnActivateWindow()
{
    PrepareShowWindow();

    // show the main dialog
    setWindowState(Qt::WindowNoState);
    show();
    activateWindow();
}

void MainDlg::PrepareShowWindow()
{
    ++m_ackShowEvent;

    m_asyncTasks.emplace_back([this]{
        this_thread::sleep_for(1s);
        --m_ackShowEvent;
        assert(m_ackShowEvent.load() >= 0);
    });
}

void MainDlg::OnRequest(RtpEndpoint*, std::unique_ptr<RtpPacket>&& packet)
{
    try
    {
        if (packet && packet->size())
        {
            const auto command = string((const char*)packet->data(), packet->size());

            spdlog::info("instance command request: {}", command);

            if (command == "show"s)
            {
                if (m_isHidden)
                {
                    ActivateWindow();
                }
            }
        }
    }
    catch(...)
    { 
    }
}

// Keyboard-Hook implementation
// Called on the keyboard hook thread for each key-down: it must return immediately
// (no locks held for long, no I/O), the commands are sent asynchronously.
// Returns true to consume the key.
bool MainDlg::OnKeyPressed(KeyboardHook::Key key) noexcept
{
    try
    {
        if (m_dialogClosed || !m_mediaControlEnabled || !m_remoteControlAvailable)
        {
            // no sender to control -> pass the key on to Windows
            return false;
        }
        const char* command = nullptr;
        bool consume = false;

        switch (key)
        {
        case KeyboardHook::Key::PlayPause:
        case KeyboardHook::Key::MediaNextTrack:
        case KeyboardHook::Key::MediaPreviousTrack:
        {
            if (IsSystemMediaControlActive())
            {
                // Windows routes the media keys to our SMTC session, which forwards them to
                // the sender. Handling them here as well would e.g. toggle play/pause twice.
                return false;
            }
            command = key == KeyboardHook::Key::PlayPause ? "playpause" :
                key == KeyboardHook::Key::MediaNextTrack ? "nextitem" : "previtem";
        }
        break;

        case KeyboardHook::Key::PauseBreak:
        {
            // not a media key, so SMTC doesn't see it
            command = "playpause";
        }
        break;

        case KeyboardHook::Key::VolumeDown:
        {
            // The volume keys control the sender's volume. Consume them,
            // otherwise Windows lowers its master volume as well (GitHub issue #47).
            command = "volumedown";
            consume = true;
        }
        break;

        case KeyboardHook::Key::VolumeUp:
        {
            command = "volumeup";
            consume = true;
        }
        break;

        default:
            return false;
        }

        SendDacpCommand(command);
        return consume;
    }
    catch (...)
    {
    }
    return false;
}

void MainDlg::PlayPause() noexcept 
{
    try
    {
        SendDacpCommand("playpause"s);
    }
    catch(...)
    {
    }
}

void MainDlg::SkipNext() noexcept
{
    try
    {
        SendDacpCommand("nextitem"s);
    }
    catch(...)
    {
    }
}

void MainDlg::SkipPrevious() noexcept
{
    try
    {
        SendDacpCommand("previtem"s);
    }
    catch(...)
    {
    }
}

double MainDlg::GetVolume() const noexcept
{
    const double lfVolume = pow(10.0, VariantValue::Key("Volume").Get<int64_t>(m_config) * 0.00005);
    assert(lfVolume > 0. && lfVolume <= 1.);
    return lfVolume;
}

void MainDlg::SetVolume(double v) noexcept
{
    if (m_dialogClosed)
    {
        return;
    }
    try
    {
        m_threadSetVolume.emplace_back([this, targetVolume = v]() 
        {
            const ScopeContext determineCurrentVolume([this]() {
                m_currentVolume = VariantValue::Key("Volume").Get<int64_t>(m_config);
            });

            double currentVolume = pow(10.0, VariantValue::Key("Volume").Get<int64_t>(m_config) * 0.00005);

            if (targetVolume > currentVolume)
            {
                do
                {
                    if (m_dialogClosed)
                    {
                        return;
                    }
                    SendDacpCommandSync("volumeup"s);
                    
                    int tries = 0;
                    while (currentVolume == pow(10.0, VariantValue::Key("Volume").Get<int64_t>(m_config) * 0.00005))
                    {
                        // if the volume didn't change -> we wait here
                        this_thread::sleep_for(10ms);

                        if (tries++ > 20)
                        {
                            return;
                        }
                    }
                    currentVolume = pow(10.0, VariantValue::Key("Volume").Get<int64_t>(m_config) * 0.00005);
                } 
                while (targetVolume > currentVolume);
            }
            else if (targetVolume < currentVolume)
            {
                do
                {
                    if (m_dialogClosed)
                    {
                        return;
                    }
                    SendDacpCommandSync("volumedown"s);

                    int tries = 0;
                    while (currentVolume == pow(10.0, VariantValue::Key("Volume").Get<int64_t>(m_config) * 0.00005))
                    {
                        // if the volume didn't change -> we wait here
                        this_thread::sleep_for(10ms);

                        if (tries++ > 20)
                        {
                            return;
                        }
                    }
                    currentVolume = pow(10.0, VariantValue::Key("Volume").Get<int64_t>(m_config) * 0.00005);
                } 
                while (targetVolume < currentVolume);
            }
        });
    }
    catch (const exception& e)
    {
        spdlog::error("failed to set volume: {}", e.what());
    }
}

bool MainDlg::GetTrackInfo(wstring& track, wstring& album, wstring& artist, vector<unsigned char>& art) noexcept
{
    try
    {
        const lock_guard<recursive_mutex> guard(m_mtxTitleInfo);
        track = m_strCurrentTrackInTray.toStdWString();
        album = m_strCurrentAlbum.toStdWString();
        artist = m_strCurrentArtistInTray.toStdWString();

        if (track.empty() && !m_strCurrentTrack.isEmpty())
        {
            track = m_strCurrentTrack.toStdWString();
        }
        if (artist.empty() && !m_strCurrentArtist.isEmpty())
        {
            artist = m_strCurrentArtist.toStdWString();
        }
        // QPixmap must not be used off the GUI thread: the PNG has been encoded there already
        art = m_currentArtPng.empty() ? m_logoPng : m_currentArtPng;
        return true;
    }
    catch(...)
    {
    }
    return false;
}

// IMultimediaStateProvider implementation
void MainDlg::ShowWindow() noexcept
{
    try
    {
        ActivateWindow();
    }
    catch(...)
    {
    }
}

void MainDlg::QuitApp() noexcept
{
    try
    {
        // (set right away: the close events of the quit must not hide the window)
        m_quitRequested = true;
        Quit();
    }
    catch(...)
    {
    }
}

// Widget slot: About (a page of the settings)
void MainDlg::OnAbout()
{
    ShowSettings(SettingsDlg::Page::About);
}

// Widget slot: the settings
void MainDlg::OnOptions()
{
    // (where it was left the last time)
    ShowSettings(m_settingsDlg ? m_settingsDlg->CurrentPage() : SettingsDlg::Page::Receiver);
}

// Widget slot: the sound and the equalizer (a page of the settings)
void MainDlg::OnSound()
{
    ShowSettings(SettingsDlg::Page::Sound);
}

// the settings window: modeless, one instance; every change is applied right away
void MainDlg::ShowSettings(SettingsDlg::Page page)
{
    if (m_dialogClosed || m_shutdownDone)
    {
        return;
    }
    if (!m_settingsDlg)
    {
        m_appliedSettings = CollectSettings();

        // (no parent: a window of its own, with a button in the taskbar, also while the main window is in the tray)
        auto* dlg = new SettingsDlg(m_appliedSettings, [this](int id) { return GetString(id); }, m_config, nullptr);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->setWindowIcon(m_iconApp);

        connect(dlg, &SettingsDlg::Changed, this, [this]()
            {
                if (!m_settingsDlg || m_dialogClosed)
                {
                    return;
                }
                const SettingsValues values = m_settingsDlg->Values();
                const SettingsValues applied = std::exchange(m_appliedSettings, values);
                ApplySettings(applied, values);
            });
        connect(dlg, &SettingsDlg::CheckUpdatesRequested, this, &MainDlg::OnCheckForUpdates);
        connect(dlg, &SettingsDlg::OpenLogFolderRequested, this, &MainDlg::OnOpenLogFolder);
        m_settingsDlg = dlg;
    }
    m_settingsDlg->ShowPage(page);

    if (m_settingsDlg->isMinimized())
    {
        m_settingsDlg->setWindowState(m_settingsDlg->windowState() & ~Qt::WindowMinimized);
    }
    m_settingsDlg->show();
    m_settingsDlg->raise();
    m_settingsDlg->activateWindow();
}

// the current settings, as the settings window shows them
SettingsValues MainDlg::CollectSettings()
{
    const auto latencyValues = AppSettings::GetLatencyValues(m_config);
    const string audioDevice = VariantValue::Key("AudioDevice").TryGet<string>(m_config).value_or("default"s);

    SettingsValues values;

    // AirPlay
    values.apName = QString::fromStdString(VariantValue::Key("APname").Get<string>(m_config));
    values.password = QString::fromStdString(VariantValue::Key("Password").Get<string>(m_config));
    values.hasPassword = VariantValue::Key("HasPassword").Get<bool>(m_config);
    values.airPlay2 = VariantValue::Key("EnableAirPlay2").TryGet<bool>(m_config).value_or(true);
    // AirPlay 2 requires FFmpeg for audio decoding
    values.airPlay2Supported = AirPlay2::Service::IsSupported();
    values.forceNativeDnsSD = VariantValue::Key("ForceNativeDnsSD").TryGet<bool>(m_config).value_or(false);

    // Now Playing
    values.showTrackInfo = !VariantValue::Key("NoMetaInfo").TryGet<bool>(m_config).value_or(false);
    values.showConnectionInfo = VariantValue::Key("ShowConnectionInfo").TryGet<bool>(m_config).value_or(true);
    values.theme = std::clamp(VariantValue::Key("Theme").TryGet<int>(m_config).value_or(0), 0, 2);
    values.spinRecord = VariantValue::Key("SpinRecord").TryGet<bool>(m_config).value_or(true);
    values.miniPlayer = IsMiniPlayerEnabled();
    values.miniPlayerCorner = std::clamp(VariantValue::Key("MiniPlayerCorner").TryGet<int>(m_config).value_or(3), 0, 3);
    values.miniPlayerMode = std::clamp(VariantValue::Key("MiniPlayerMode").TryGet<int>(m_config).value_or(0), 0, 2);

    // Sound: "default" follows the Windows default device
    values.devices.emplace_back(QStringLiteral("default"), GetString(StringID::LABEL_DEFAULT_DEVICE));

    try
    {
        for (const auto& device : Audio::ListDevices())
        {
            if (device.first != "default"s)
            {
                values.devices.emplace_back(QString::fromStdString(device.first), QString::fromStdString(device.second));
            }
        }
    }
    catch (const exception& e)
    {
        spdlog::error("failed to list the audio devices: {}", e.what());
    }
    values.audioDevice = QString::fromStdString(audioDevice);

    if (std::none_of(values.devices.cbegin(), values.devices.cend(), [&values](const auto& device) { return device.first == values.audioDevice; }))
    {
        // the device of the settings isn't there right now (unplugged?): keep it, unless the user picks another one
        values.devices.emplace_back(values.audioDevice, values.audioDevice);
    }
    values.latencyPreset = AppSettings::GetLatencyPreset(m_config);
    values.startFillMs = latencyValues.startFillMs;
    values.customDeviceBufferMs = latencyValues.deviceBufferMs;
    values.exclusive = AppSettings::IsExclusiveOutput(m_config);

    // Control
    values.noMediaControl = VariantValue::Key("NoMediaControl").TryGet<bool>(m_config).value_or(false);
    values.sysMediaControl = VariantValue::Key("SystemIntegratedMultimediaControl").TryGet<bool>(m_config).value_or(true);

    // Window and startup
    values.trayAvailable = QSystemTrayIcon::isSystemTrayAvailable() && m_systemTray;
    values.trayIcon = VariantValue::Key("TrayIcon").TryGet<bool>(m_config).value_or(true);
    values.trayTrackInfo = VariantValue::Key("TrayTrackInfo").TryGet<bool>(m_config).value_or(false);
    values.startMinimized = VariantValue::Key("StartMinimized").Get<bool>(m_config);
    values.keepSticky = VariantValue::Key("KeepSticky").TryGet<bool>(m_config).value_or(false);
    values.autostart = AppSettings::IsAutostartEnabled(AppSettings::GetAutostartName(m_strConfigName));

    // General
    values.languages.emplace_back(GetString(StringID::LANGUAGE_AUTOMATIC), QString{});
    values.languageIndex = 0;
    const QString languageOverride = QString::fromStdString(AppSettings::GetLanguageOverride(m_config));

    for (const auto& entry : AppSettings::GetLanguages())
    {
        const QString code = QString::fromUtf8(entry.code);

        values.languages.emplace_back(QString::fromUtf8(entry.nativeName), code);

        // (compared by the language only: older versions stored e.g. "de-de")
        if (values.languageIndex == 0 && languageOverride.size() >= 2 &&
            code.left(2).compare(languageOverride.left(2), Qt::CaseInsensitive) == 0)
        {
            values.languageIndex = static_cast<int>(values.languages.size()) - 1;
        }
    }
    if (values.languageIndex == 0 && !languageOverride.isEmpty())
    {
        // a language of the settings we don't offer: keep it selectable
        values.languages.emplace_back(languageOverride, languageOverride);
        values.languageIndex = static_cast<int>(values.languages.size()) - 1;
    }
    values.checkForUpdates = VariantValue::Key("CheckForUpdates").TryGet<bool>(m_config).value_or(true);
    values.logToFile = VariantValue::Key("DebugLogFile").TryGet<bool>(m_config).value_or(false);

    return values;
}

// GUI thread: applies the changed settings
void MainDlg::ApplySettings(const SettingsValues& initial, const SettingsValues& values)
{
    using AppSettings::LatencyPreset;

    // all changes which need a restart of the RAOP service are collected: one restart only
    bool restartRaopService = false;
    bool languageChanged = false;

    //
    // window and startup
    //
    if (values.trayIcon != initial.trayIcon)
    {
        VariantValue::Key("TrayIcon").Set(m_config, values.trayIcon);
        ConfigureSystemTray();
    }
    if (values.keepSticky != initial.keepSticky)
    {
        VariantValue::Key("KeepSticky").Set(m_config, values.keepSticky);

        // (changing the flags hides the window)
        const bool visible = isVisible();
        setWindowFlag(Qt::WindowStaysOnTopHint, values.keepSticky);

        if (visible)
        {
            PrepareShowWindow();
            show();
        }
    }
    if (values.theme != initial.theme)
    {
        VariantValue::Key("Theme").Set(m_config, values.theme);
        ui::Theme::Instance().SetSchemePreference(static_cast<ui::SchemePreference>(std::clamp(values.theme, 0, 2)));
    }
    if (values.spinRecord != initial.spinRecord)
    {
        VariantValue::Key("SpinRecord").Set(m_config, values.spinRecord);
        m_view->SetSpinEnabled(values.spinRecord);

        if (m_miniPlayer)
        {
            m_miniPlayer->SetSpinEnabled(values.spinRecord);
        }
    }
    if (values.trayTrackInfo != initial.trayTrackInfo)
    {
        VariantValue::Key("TrayTrackInfo").Set(m_config, values.trayTrackInfo);

        if (m_trayTrackInfoAction)
        {
            m_trayTrackInfoAction->setChecked(values.trayTrackInfo);
        }
        UpdateTrayToolTip();
    }
    if (values.miniPlayer != initial.miniPlayer || values.miniPlayerMode != initial.miniPlayerMode ||
        values.miniPlayerCorner != initial.miniPlayerCorner)
    {
        VariantValue::Key("MiniPlayer").Set(m_config, values.miniPlayer);
        VariantValue::Key("MiniPlayerMode").Set(m_config, values.miniPlayerMode);
        VariantValue::Key("MiniPlayerCorner").Set(m_config, values.miniPlayerCorner);

        if (m_miniPlayer && values.miniPlayerCorner != initial.miniPlayerCorner)
        {
            m_miniPlayer->SetCorner(static_cast<ui::ScreenCorner>(values.miniPlayerCorner), this);
            m_miniPlayer->PlaceInCorner(m_miniPlayer->isVisible());
        }
        m_miniPlayerDismissed = false;
        UpdateMiniPlayer();
    }
    if (values.startMinimized != initial.startMinimized)
    {
        VariantValue::Key("StartMinimized").Set(m_config, values.startMinimized);
    }
    if (values.autostart != initial.autostart)
    {
        const wstring autostartName = AppSettings::GetAutostartName(m_strConfigName);
        bool autostartChanged = false;

        if (values.autostart)
        {
            // "<exe>" --background [-config=<name>]: just the tray icon after the logon
            const wstring autostartCommand = AppSettings::BuildAutostartCommand(m_strConfigName);

            if (autostartCommand.empty())
            {
                spdlog::error("could not get file path: {}", ::GetLastError());
            }
            else
            {
                autostartChanged = AppSettings::EnableAutostart(autostartName, autostartCommand);
            }
        }
        else
        {
            autostartChanged = AppSettings::DisableAutostart(autostartName);
        }

        if (!autostartChanged)
        {
            // never throw from a slot: just tell the user
            ShowMessageBox(m_config, StringID::AUTOSTART_FAILED, m_settingsDlg ? static_cast<QWidget*>(m_settingsDlg.data()) : this,
                MsgBoxType::Warning);
        }
    }

    //
    // AirPlay: name and password
    //
    if (values.apName != initial.apName || values.password != initial.password || values.hasPassword != initial.hasPassword)
    {
        VariantValue::Key("APname").Set(m_config, values.apName.toStdString());
        VariantValue::Key("Password").Set(m_config, values.password.toStdString());
        VariantValue::Key("HasPassword").Set(m_config, values.hasPassword);

        if (values.apName != initial.apName || values.hasPassword != initial.hasPassword ||
            (initial.hasPassword && values.password != initial.password))
        {
            restartRaopService = true;
        }
    }

    //
    // Now Playing: track info ("MetaInfo"), connection details
    //
    if (values.showTrackInfo != initial.showTrackInfo)
    {
        VariantValue::Key("NoMetaInfo").Set(m_config, !values.showTrackInfo);

        if (values.showTrackInfo)
        {
            shared_ptr<RaopServer> raopServer;
            {
                const lock_guard<mutex> guard(m_mtx);
                raopServer = m_raopServer;
            }
            if (raopServer && !raopServer->m_metaInfo)
            {
                restartRaopService = true;
            }
        }
        UpdateNowPlaying();
    }
    if (values.showConnectionInfo != initial.showConnectionInfo)
    {
        VariantValue::Key("ShowConnectionInfo").Set(m_config, values.showConnectionInfo);
        OnConnectionInfo(m_connectionInfo);
    }

    //
    // AirPlay: service discovery, AirPlay 2
    //
    if (values.forceNativeDnsSD != initial.forceNativeDnsSD)
    {
        VariantValue::Key("ForceNativeDnsSD").Set(m_config, values.forceNativeDnsSD);
        auto dnsSD = MakeShared<DnsSD>(initial.forceNativeDnsSD);

        if (dnsSD->SetForceNative(values.forceNativeDnsSD))
        {
            dnsSD.Clear();

            spdlog::info("Successfully changed DnsSD to {}", values.forceNativeDnsSD ? "native" : "bonjour");
            // restart the RAOP service
            restartRaopService = true;
        }
        else
        {
            spdlog::info("*Failed* to change DnsSD to {}", values.forceNativeDnsSD ? "native" : "bonjour");
        }
    }
    if (values.airPlay2 != initial.airPlay2)
    {
        VariantValue::Key("EnableAirPlay2").Set(m_config, values.airPlay2);

        // restart the RAOP service
        restartRaopService = true;
    }

    //
    // control
    //
    if (values.noMediaControl != initial.noMediaControl)
    {
        VariantValue::Key("NoMediaControl").Set(m_config, values.noMediaControl);
        m_mediaControlEnabled = !values.noMediaControl;
        UpdateMMState();

        // (serialized with the RAOP service (re-)starts)
        m_raopWorker.emplace_back([this]() -> void
            {
                try
                {
                    ConfigureDacpBrowser();
                }
                catch (const exception& e)
                {
                    spdlog::error("failed to configure the DACP browser: {}", e.what());
                }
            });
    }
    if (values.sysMediaControl != initial.sysMediaControl)
    {
        VariantValue::Key("SystemIntegratedMultimediaControl").Set(m_config, values.sysMediaControl);
        m_multimediaStateReceiver->Configure(values.sysMediaControl);

        if (values.sysMediaControl)
        {
            UpdateMMState();
            m_multimediaStateReceiver->OnUpdatePlayState(m_isPlaying);
            m_multimediaStateReceiver->OnUpdateTrackInfo();
        }
    }

    //
    // general
    //
    if (values.logToFile != initial.logToFile)
    {
        VariantValue::Key("DebugLogFile").Set(m_config, values.logToFile);
        EnableLogToFile(values.logToFile, LOG_FILE_NAME);
    }
    if (values.checkForUpdates != initial.checkForUpdates)
    {
        VariantValue::Key("CheckForUpdates").Set(m_config, values.checkForUpdates);

        if (m_updateChecker)
        {
            m_updateChecker->SetAutomatic(values.checkForUpdates);
        }
    }
    if (values.languageIndex != initial.languageIndex && values.languageIndex >= 0 &&
        values.languageIndex < static_cast<int>(values.languages.size()))
    {
        const string newLanguage = values.languages[static_cast<size_t>(values.languageIndex)].second.toStdString();

        if (newLanguage.empty())
        {
            // automatic: the Windows display language
            VariantValue::Key("Language").Remove(m_config);
        }
        else
        {
            VariantValue::Key("Language").Set(m_config, newLanguage);
        }
        languageChanged = true;
    }

    //
    // playback: used by the next session
    //
    bool playbackChanged = false;

    if (values.latencyPreset != initial.latencyPreset ||
        (values.latencyPreset == LatencyPreset::Custom && values.startFillMs != initial.startFillMs))
    {
        AppSettings::SetLatencyPreset(m_config, values.latencyPreset,
            values.latencyPreset == LatencyPreset::Custom ? optional<int>(values.startFillMs) : optional<int>{});
        playbackChanged = true;
    }
    if (values.exclusive != initial.exclusive)
    {
        AppSettings::SetExclusiveOutput(m_config, values.exclusive);
        playbackChanged = true;
    }
    if (values.audioDevice != initial.audioDevice)
    {
        VariantValue::Key("AudioDevice").Set(m_config, values.audioDevice.toStdString());
        playbackChanged = true;
    }
    if (playbackChanged)
    {
        AppSettings::ApplyOutputOptions(m_config);

        // a running session keeps its buffers and device: restart it to use the new ones
        if (HasActiveSession())
        {
            restartRaopService = true;
        }
        // the latency preset and the output mode are part of the connection details
        OnConnectionInfo(m_connectionInfo);
    }
    UpdateWidgets();
    PersistSettings();

    if (restartRaopService)
    {
        RestartRaopService();
    }
    if (languageChanged)
    {
        // (the settings window tells that it takes effect after a restart)
        spdlog::info("language changed: takes effect after a restart");
    }
}

// the folder of the log file (SonoraPlay.log) in the Explorer
void MainDlg::OnOpenLogFolder()
{
    // (where EnableLogToFile writes it: the user's home folder)
    const QString folder = QDir::fromNativeSeparators(QString::fromLocal8Bit(GetHomeDirectoryA().c_str()));
    const QString logFile = QDir(folder).filePath(QString::fromLocal8Bit(LOG_FILE_NAME));

    if (QFileInfo::exists(logFile))
    {
        // the folder, with the log file selected
        const QString argument = QStringLiteral("/select,\"%1\"").arg(QDir::toNativeSeparators(logFile));
        const wstring parameters = argument.toStdWString();

        if (reinterpret_cast<INT_PTR>(::ShellExecuteW(nullptr, L"open", L"explorer.exe", parameters.c_str(), nullptr, SW_SHOWNORMAL)) > 32)
        {
            return;
        }
    }
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(folder)))
    {
        spdlog::error("failed to open the folder {}", folder.toStdString());
    }
}

// Widget slot: Help -> Check for updates...
void MainDlg::OnCheckForUpdates()
{
    if (!m_updateChecker || m_dialogClosed)
    {
        return;
    }
    // a click while a check is running just waits for its result
    if (!m_manualUpdateCheck.exchange(true))
    {
        m_updateChecker->CheckNow();
    }
}

// Widget slot: result of a release check (queued from the checker's thread)
void MainDlg::OnUpdateCheckFinished(int status, QString version, QString url, bool manual)
{
    if (m_dialogClosed)
    {
        return;
    }
    const auto result = static_cast<UpdateChecker::Status>(status);

    if (url.isEmpty())
    {
        url = ToQString(AppInfo::ReleasesUrl);
    }

    if (manual)
    {
        m_manualUpdateCheck = false;

        // (on top of the settings, if they are open)
        QMessageBox msgBox(m_settingsDlg && m_settingsDlg->isVisible() ? static_cast<QWidget*>(m_settingsDlg.data()) : this);

        msgBox.setWindowIcon(m_iconApp);

        if (result == UpdateChecker::Status::UpdateAvailable)
        {
            msgBox.setIcon(QMessageBox::Information);
            msgBox.setText(GetString(StringID::UPDATE_AVAILABLE_QUESTION).arg(version, ToQString(AppInfo::Version)));

            QPushButton* downloadButton = msgBox.addButton(GetString(StringID::BUTTON_DOWNLOAD), QMessageBox::AcceptRole);
            msgBox.addButton(GetString(StringID::CLOSE), QMessageBox::RejectRole);
            msgBox.setDefaultButton(downloadButton);
            msgBox.exec();

            if (msgBox.clickedButton() == downloadButton && !m_dialogClosed)
            {
                OnOpenUrl(url);
            }
        }
        else
        {
            const bool failed = result == UpdateChecker::Status::Failed;

            msgBox.setIcon(failed ? QMessageBox::Warning : QMessageBox::Information);
            msgBox.setText(failed ? GetString(StringID::UPDATE_FAILED) :
                GetString(StringID::UPDATE_UP_TO_DATE).arg(ToQString(AppInfo::Version)));
            msgBox.addButton(GetString(StringID::OK), QMessageBox::AcceptRole);
            msgBox.exec();
        }
        return;
    }

    // automatic check: tell about a new version, but don't nag (once a week per version)
    if (result != UpdateChecker::Status::UpdateAvailable ||
        !VariantValue::Key("CheckForUpdates").TryGet<bool>(m_config).value_or(true))
    {
        return;
    }
    const string latestVersion = version.toStdString();
    const string notifiedVersion = VariantValue::Key("UpdateNotifiedVersion").TryGet<string>(m_config).value_or(string{});
    const int notifiedDay = VariantValue::Key("UpdateNotifiedDay").TryGet<int>(m_config).value_or(0);
    const int today = static_cast<int>(::time(nullptr) / (24 * 60 * 60));

    if (notifiedVersion == latestVersion && today >= notifiedDay && today - notifiedDay < 7)
    {
        spdlog::debug("Sonora Play {} is available (already notified)", latestVersion);
        return;
    }
    spdlog::info("Sonora Play {} is available: {}", latestVersion, url.toStdString());

    VariantValue::Key("UpdateNotifiedVersion").Set(m_config, latestVersion);
    VariantValue::Key("UpdateNotifiedDay").Set(m_config, today);
    PersistSettings();

    ShowUpdateNotification(version, url);
}

// toast (or tray message) "Update available", a click opens the release page
void MainDlg::ShowUpdateNotification(const QString& version, const QString& url)
{
    const QString title = GetString(StringID::UPDATE_AVAILABLE_TITLE);
    const QString text = GetString(StringID::UPDATE_AVAILABLE_TEXT).arg(version);

    if (m_bUseWinToast)
    {
        // Note: the handler is owned by WinToast and may outlive this dialog,
        // its callbacks are invoked on a WinRT thread.
        class UpdateToastHandler
            : public IWinToastHandler
        {
        public:
            UpdateToastHandler(const QString& releaseUrl, shared_ptr<ToastActivationTarget> target)
                : m_url{ releaseUrl }
                , m_target{ std::move(target) }
            {
            }

        protected:
            // WinToast Events implementation
            void toastActivated() const override
            {
                Open();
            }

            void toastActivated(int) const override
            {
                // the "Download" button
                Open();
            }

            void toastActivated(std::wstring) const override
            {
                Open();
            }

            void toastDismissed(WinToastDismissalReason) const override
            {
            }

            void toastFailed() const override
            {
            }

        private:
            void Open() const noexcept
            {
                if (m_target)
                {
                    m_target->OpenUrl(m_url);
                }
            }

        private:
            const QString m_url;
            const shared_ptr<ToastActivationTarget> m_target;
        };

        WinToastTemplate toastMessage(WinToastTemplate::Text02);

        toastMessage.setTextField(title.toStdWString(), WinToastTemplate::FirstLine);
        toastMessage.setTextField(text.toStdWString(), WinToastTemplate::SecondLine);
        toastMessage.addAction(GetString(StringID::BUTTON_DOWNLOAD).toStdWString());

        // (WinToast owns the handler, also if it fails)
        if (WinToast::instance()->showToast(toastMessage, new UpdateToastHandler(url, m_toastActivationTarget)) >= 0)
        {
            return;
        }
        spdlog::error("WinToast::showToast failed");
    }
    if (m_systemTray && m_systemTray->isVisible() && QSystemTrayIcon::supportsMessages())
    {
        // a click on the message opens the release page
        m_trayMessageUrl = url;
        m_systemTray->showMessage(title, text, m_iconApp);
    }
}

// Widget slot: opens a page of our GitHub repository in the browser
void MainDlg::OnOpenUrl(QString url)
{
    const QUrl link(url, QUrl::StrictMode);

    // the URL may come from the network: https://github.com only
    if (link.isValid() && link.scheme() == QStringLiteral("https") &&
        link.host().compare(QStringLiteral("github.com"), Qt::CaseInsensitive) == 0)
    {
        if (!QDesktopServices::openUrl(link))
        {
            spdlog::error("failed to open {}", url.toStdString());
        }
    }
    else
    {
        spdlog::warn("refusing to open the URL {}", url.toStdString());
    }
}
