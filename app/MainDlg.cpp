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
#include <QStringList>
#include <QUrl>
#include <QBuffer>
#include <QFile>
#include <QCloseEvent>
#include <QScopeGuard>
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
#include "SoundDlg.h"
#include "UpdateChecker.h"
#include <time.h>
#include <algorithm>
#include <cstring>

#ifdef Q_OS_WIN
#include <wintoastlib.h>
#endif

using namespace std;
using namespace literals;

#ifdef Q_OS_WIN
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
#endif

namespace
{
    // GUI thread only (QPixmap)
    vector<unsigned char> EncodePng(const QPixmap& pixmap)
    {
        vector<unsigned char> result;

        if (!pixmap.isNull())
        {
            QByteArray array;
            QBuffer buffer(&array);

            if (buffer.open(QIODevice::WriteOnly) && pixmap.save(&buffer, "PNG", 100))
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

    QString EscapeHtml(const QString& text)
    {
        return text.toHtmlEscaped();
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
    , m_iconShairportQt{ ":/ShairportQt.ico" }
    , m_iconPlay{ ":/play.png" }
    , m_iconPause{ ":/pause.png" }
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

    {
        const QColor col = palette().color(QPalette::ColorRole::Window);
        int r = 0;
        int g = 0;
        int b = 0;
        col.getRgb(&r, &g, &b);

        if (r < 100 && g < 100 && b < 100)
        {
            m_shade = "_light"s;
        }
    }

    // pre-create pixmap logo
    {
        QImage surface(tr(":/AdShadow.png"));

        const QSize rectClient = surface.size();
        m_rectAlbumArt = QRect(3, 3, rectClient.width() - 11, rectClient.height() - 12);

        const QPixmap pm(":/ShairportQt.png");
        QPainter painter(&surface);

        painter.setRenderHint(QPainter::RenderHint::Antialiasing);
        painter.setBrush(palette().color(QPalette::ColorRole::Button));
        painter.drawRoundedRect(m_rectAlbumArt, 8, 8);
        painter.drawPixmap(m_rectAlbumArt, pm.scaled(m_rectAlbumArt.width(), m_rectAlbumArt.height()));
        painter.end();
        m_pixmapShairport = QPixmap::fromImage(surface);
        m_logoPng = EncodePng(m_pixmapShairport);
    }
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
    connect(m_app, &QGuiApplication::commitDataRequest, this, [this](QSessionManager&) { PersistSettings(); });
#endif

#ifdef Q_OS_WIN
    m_toastActivationTarget = make_shared<ToastActivationTarget>(this);
#endif

    setWindowIcon(QIcon(":/ShairportQt.png"));
    setWindowTitle(m_strConfigName.empty() ? ToQString(AppInfo::Name) :
        ToQString(AppInfo::Name) + QStringLiteral(" (") + QString::fromStdString(m_strConfigName) + QStringLiteral(")"));

    CreateMenuBar();
    WidgetCreateStatusGroup();
    WidgetCreateAirportGroup();
    WidgetCreateTitleInfoGroup();
    WidgetCreateMultimediaControlGroup();

    QPointer<QVBoxLayout> mainLayout = new QVBoxLayout;

    mainLayout->setMenuBar(m_menuBar);
    mainLayout->addWidget(m_groupBoxStatus);
    mainLayout->addWidget(m_groupBoxAirport);
    mainLayout->addWidget(m_groupBoxTitleInfo);
    mainLayout->addWidget(m_groupBoxMultimediaControl);

    setLayout(mainLayout);
    mainLayout->setParent(this);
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
    m_shutdownDone = true;

    spdlog::info("Main Dialog: shutting down");

    // no more release checks (cancels a running request)
    if (m_updateChecker)
    {
        m_updateChecker->Stop();
    }

    // the sound dialog stores a pending change when it's closed
    try
    {
        if (m_soundDlg)
        {
            m_soundDlg->close();
        }
    }
    catch (...)
    {
    }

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

#ifdef Q_OS_WIN
    if (m_toastActivationTarget)
    {
        m_toastActivationTarget->Detach();
    }
#endif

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

void MainDlg::CreateMenuBar()
{
    m_menuBar = new QMenuBar;
    
    QPointer<QMenu> fileMenu = new QMenu(GetString(StringID::MENU_FILE), this);

    const auto strQuit = GetString(StringID::MENU_QUIT);
    const auto strMinimize = GetString(StringID::MENU_MINIMIZE);

#ifdef Q_OS_WIN
    const QKeySequence quitShortcutSequence(QKeySequence::StandardKey::Close);
#else
    const QKeySequence quitShortcutSequence(QKeySequence::StandardKey::Quit);
#endif
    fileMenu->addAction(QIcon(QString::fromStdString(":/minimize"s + m_shade + "-16.ico"s)), strMinimize, this, &MainDlg::Minimize);
    fileMenu->addAction(QIcon(QString::fromStdString(":/exit"s + m_shade + "-16.ico"s)), strQuit, this, &MainDlg::OnQuit, quitShortcutSequence);

    QPointer<QMenu> editMenu = new QMenu(GetString(StringID::MENU_EDIT), this);
    editMenu->addAction(QIcon(QString::fromStdString(":/settings"s + m_shade + "-16.ico"s)), GetString(StringID::MENU_OPTIONS), this, &MainDlg::OnOptions);
    editMenu->addAction(GetString(StringID::MENU_SOUND), this, &MainDlg::OnSound);

    QPointer<QMenu> helpMenu = new QMenu(GetString(StringID::MENU_HELP), this);
    helpMenu->addAction(GetString(StringID::MENU_CHECK_UPDATES), this, &MainDlg::OnCheckForUpdates);
    helpMenu->addSeparator();
    helpMenu->addAction(QIcon(QString::fromStdString(":/info"s + m_shade + "-16.ico"s)),GetString( StringID::MENU_ABOUT), this, &MainDlg::OnAbout);

    m_menuBar->addMenu(fileMenu);
    m_menuBar->addMenu(editMenu);
    m_menuBar->addMenu(helpMenu);
}

void MainDlg::WidgetCreateStatusGroup()
{
    const QColor col = palette().color(QPalette::ColorRole::Highlight);
    int r = 0;
    int g = 0;
    int b = 0;
    col.getRgb(&r, &g, &b);

    QPointer<QHBoxLayout> layout = new QHBoxLayout;

    QPointer<QVBoxLayout> statusLayout = new QVBoxLayout;
    statusLayout->setSpacing(2);

    m_labelStatus = new QLabel;
    statusLayout->addWidget(m_labelStatus);

    // optional details about the current connection (AirPlay version, codec, ...)
    m_labelConnectionInfo = new QLabel;
    m_labelConnectionInfo->setWordWrap(true);
    m_labelConnectionInfo->setTextInteractionFlags(Qt::TextSelectableByMouse);
    QFont infoFont = m_labelConnectionInfo->font();
    infoFont.setPointSizeF(infoFont.pointSizeF() * 0.9);
    m_labelConnectionInfo->setFont(infoFont);
    m_labelConnectionInfo->setForegroundRole(QPalette::ColorRole::PlaceholderText);
    m_labelConnectionInfo->setVisible(false);
    statusLayout->addWidget(m_labelConnectionInfo);

    layout->addLayout(statusLayout, 2);

    m_buttonMinimize = new QPushButton(QIcon(":/minimize.png"), tr(""));
    m_buttonMinimize->setFlat(true);
    
    m_buttonMinimize->setStyleSheet(QString::fromStdString("QPushButton { background-color: transparent; border: 0px }"s +
        "QPushButton:hover { background-color: rgba("s + 
        to_string(r) + ","s +
        to_string(g) + ","s +
        to_string(b) + ",0.2) }"s));

    m_buttonMinimize->setToolTip(GetString(StringID::LABEL_MINIMIZE));

    connect(m_buttonMinimize, &QPushButton::clicked, [this]() { Minimize(); });

    layout->addWidget(m_buttonMinimize);

    m_groupBoxStatus = new QGroupBox;
    m_groupBoxStatus->setSizePolicy(QSizePolicy::Policy::Expanding, QSizePolicy::Policy::Fixed);
    m_groupBoxStatus->setLayout(layout);
}

void MainDlg::WidgetCreateAirportGroup()
{
    QPointer<QFormLayout> formLayout = new QFormLayout;

    m_editNameAirport = new QLineEdit;
    m_editNameAirport->setReadOnly(true);
    formLayout->addRow(new QLabel(GetString(StringID::LABEL_AIRPORT_NAME)), m_editNameAirport);

    m_editPasswordAirport = new QLineEdit;
    m_editPasswordAirport->setReadOnly(true);
    m_editPasswordAirport->setEchoMode(QLineEdit::Password);
    formLayout->addRow(new QLabel(GetString(StringID::LABEL_AIRPORT_PASSWORD)), m_editPasswordAirport);

    QPointer<QHBoxLayout> layout = new QHBoxLayout;
    layout->addLayout(formLayout);

    m_buttonChangeAirport = new QPushButton(GetString(StringID::LABEL_AIRPORT_CHANGE));
    connect(m_buttonChangeAirport, &QPushButton::clicked, this, &MainDlg::OnChangeAirport);

    m_buttonChangeAirport->setSizePolicy(QSizePolicy::Policy::Fixed, QSizePolicy::Policy::Expanding);
    layout->addWidget(m_buttonChangeAirport);

    m_groupBoxAirport = new QGroupBox;
    m_groupBoxAirport->setSizePolicy(QSizePolicy::Policy::Expanding, QSizePolicy::Policy::Fixed);
    m_groupBoxAirport->setLayout(layout);
}

void MainDlg::WidgetCreateTitleInfoGroup()
{
    const bool metaInfo = !VariantValue::Key("NoMetaInfo").TryGet<bool>(m_config).value_or(false);

    const lock_guard<recursive_mutex> guard(m_mtxTitleInfo);

    if (!m_albumArtLayout)
    {
        m_albumArtLayout = new QVBoxLayout;

        // checkbox and cover image
        m_checkboxEnabledTitleInfo = new QCheckBox(GetString(StringID::LABEL_TITLE_INFO));
#if QT_VERSION < QT_VERSION_CHECK(6, 7, 0)
        connect(m_checkboxEnabledTitleInfo, &QCheckBox::stateChanged, this, &MainDlg::OnSettingTitleInfoView);
#else
        connect(m_checkboxEnabledTitleInfo, &QCheckBox::checkStateChanged, this, &MainDlg::OnSettingTitleInfoView);
#endif
        m_albumArtLayout->addWidget(m_checkboxEnabledTitleInfo);
        m_albumArtLayout->addStretch(1);
    }

    if (metaInfo)
    {
        if (!m_imageAlbumArt)
        {
            m_imageAlbumArt = new QLabel;

            if (m_currentAlbumArt)
            {
                m_imageAlbumArt->setPixmap(*m_currentAlbumArt);
            }
            else
            {
                m_imageAlbumArt->setPixmap(m_pixmapShairport);
            }
            m_albumArtLayout->insertWidget(1, m_imageAlbumArt);
        }
    }
    else
    {
        if (m_imageAlbumArt)
        {
            m_imageAlbumArt->setVisible(false);
            m_albumArtLayout->removeWidget(m_imageAlbumArt);
            m_imageAlbumArt.clear();
            
            m_albumArtLayout->update();
        }
    }

    // progress bar and time
    if (!m_titleInfoLayout)
    {
        m_titleInfoLayout = new QVBoxLayout;
        m_titleInfoLayout->setAlignment(Qt::AlignTop);

        m_labelProgessTimeTitleInfo = new QLabel(TimeLabel::undefinedTimeLabel);
        m_labelTotalTimeTitleInfo = new TimeLabel(m_config, TimeLabel::undefinedTimeLabel);

        m_progressBarTitleInfo = new QProgressBar;

        m_progressBarTitleInfo->setMinimum(0);
        m_progressBarTitleInfo->setMaximum(100);
        m_progressBarTitleInfo->setValue(0);
        m_progressBarTitleInfo->setTextVisible(false);

        QPointer<QHBoxLayout> progressLayout = new QHBoxLayout;
        progressLayout->addWidget(m_labelProgessTimeTitleInfo);
        progressLayout->addWidget(m_progressBarTitleInfo);
        progressLayout->addWidget(m_labelTotalTimeTitleInfo);

        progressLayout->setAlignment(Qt::AlignTop);
        m_titleInfoLayout->addLayout(progressLayout);

        QPointer<QHBoxLayout> outerLayout = new QHBoxLayout;

        outerLayout->addLayout(m_albumArtLayout);
        outerLayout->addLayout(m_titleInfoLayout);

        m_groupBoxTitleInfo = new QGroupBox;
        m_groupBoxTitleInfo->setSizePolicy(QSizePolicy::Policy::Expanding, QSizePolicy::Policy::Expanding);
        m_groupBoxTitleInfo->setLayout(outerLayout);
    }

    if (metaInfo)
    {
        if (!m_labelArtistTitleInfo)
        {
            assert(!m_labelTrackTitleInfo);
            assert(!m_labelAlbumTitleInfo);

            // track info
            m_labelArtistTitleInfo = new QLabel;
            m_labelTrackTitleInfo = new QLabel;
            m_labelAlbumTitleInfo = new QLabel;

            m_labelArtistTitleInfo->setWordWrap(true);
            m_labelTrackTitleInfo->setWordWrap(true);
            m_labelAlbumTitleInfo->setWordWrap(true);

            m_labelArtistTitleInfo->setAlignment(Qt::AlignTop);
            m_labelTrackTitleInfo->setAlignment(Qt::AlignTop);
            m_labelAlbumTitleInfo->setAlignment(Qt::AlignTop);

            m_labelArtistTitleInfo->setSizePolicy(QSizePolicy::Policy::Expanding, QSizePolicy::Policy::Expanding);
            m_labelTrackTitleInfo->setSizePolicy(QSizePolicy::Policy::Expanding, QSizePolicy::Policy::Expanding);
            m_labelAlbumTitleInfo->setSizePolicy(QSizePolicy::Policy::Expanding, QSizePolicy::Policy::Expanding);

            m_titleInfoLayout->addWidget(m_labelArtistTitleInfo);
            m_titleInfoLayout->addWidget(m_labelTrackTitleInfo);
            m_titleInfoLayout->addWidget(m_labelAlbumTitleInfo);

            if (!m_strCurrentArtist.isEmpty())
            {
                m_labelArtistTitleInfo->setText(m_strCurrentArtist);
            }
            if (!m_strCurrentTrack.isEmpty())
            {
                m_labelTrackTitleInfo->setText(m_strCurrentTrack);
            }
            if (!m_strCurrentAlbum.isEmpty())
            {
                m_labelAlbumTitleInfo->setText(m_strCurrentAlbum);
            }
        }
    }
    else
    {
        if (m_labelArtistTitleInfo)
        {
            assert(m_labelTrackTitleInfo);
            assert(m_labelAlbumTitleInfo);

            m_labelArtistTitleInfo->setVisible(false);
            m_labelTrackTitleInfo->setVisible(false);
            m_labelAlbumTitleInfo->setVisible(false);

            m_titleInfoLayout->removeWidget(m_labelArtistTitleInfo);
            m_titleInfoLayout->removeWidget(m_labelTrackTitleInfo);
            m_titleInfoLayout->removeWidget(m_labelAlbumTitleInfo);

            m_labelArtistTitleInfo.clear();
            m_labelTrackTitleInfo.clear();
            m_labelAlbumTitleInfo.clear();

            m_titleInfoLayout->update();
            m_groupBoxTitleInfo->layout()->update();
        }
    }
}


void MainDlg::WidgetCreateMultimediaControlGroup()
{
    //
    // https://openairplay.github.io/airplay-spec/audio/remote_control.html
    //
    m_buttonPreviousTrack   = new QPushButton(QIcon(":/skip_to_prev.png"), tr(""));
    connect(m_buttonPreviousTrack, &QPushButton::clicked, [this]() { SendDacpCommand("previtem"s); });
    
    m_buttonNextTrack       = new QPushButton(QIcon(":/skip_to_next.png"), tr(""));
    connect(m_buttonNextTrack, &QPushButton::clicked, [this]() { SendDacpCommand("nextitem"s); });

    m_buttonPlayPauseTrack  = new QPushButton(m_iconPlay, tr(""));
    connect(m_buttonPlayPauseTrack, &QPushButton::clicked, [this]() { SendDacpCommand("playpause"s); });

    m_buttonVolumeDown = new QPushButton(QIcon(":/volume_down.png"), tr(""));
    connect(m_buttonVolumeDown, &QPushButton::clicked, [this]() { SendDacpCommand("volumedown"s); });
    
    m_buttonVolumeUp = new QPushButton(QIcon(":/volume_up.png"), tr(""));
    connect(m_buttonVolumeUp, &QPushButton::clicked, [this]() { SendDacpCommand("volumeup"s); });

    m_buttonPreviousTrack->setEnabled(false);
    m_buttonNextTrack->setEnabled(false);
    m_buttonVolumeDown->setEnabled(false);
    m_buttonVolumeUp->setEnabled(false);
    m_buttonPlayPauseTrack->setEnabled(false);
    UpdateMultimediaControlAccessibleNames();

    QPointer<QHBoxLayout> mmLayout = new QHBoxLayout;
    QPointer<QHBoxLayout> skipLayout = new QHBoxLayout;

    skipLayout->addWidget(m_buttonPreviousTrack);
    skipLayout->addWidget(m_buttonNextTrack);

    mmLayout->addLayout(skipLayout);
    mmLayout->addWidget(m_buttonPlayPauseTrack);

    QPointer<QHBoxLayout> volLayout = new QHBoxLayout;

    volLayout->addWidget(m_buttonVolumeDown);
    volLayout->addWidget(m_buttonVolumeUp);
    mmLayout->addLayout(volLayout);

    m_groupBoxMultimediaControl = new QGroupBox;
    m_groupBoxMultimediaControl->setSizePolicy(QSizePolicy::Policy::Expanding, QSizePolicy::Policy::Fixed);
    m_groupBoxMultimediaControl->setLayout(mmLayout);
}

void MainDlg::UpdateMultimediaControlAccessibleNames()
{
    m_buttonPreviousTrack->setAccessibleName(GetString(StringID::ACCESSIBLE_PREV_TRACK));
    m_buttonNextTrack->setAccessibleName(GetString(StringID::ACCESSIBLE_NEXT_TRACK));
    m_buttonPlayPauseTrack->setAccessibleName(GetString(m_isPlaying.load() ? StringID::ACCESSIBLE_PAUSE : StringID::ACCESSIBLE_PLAY));
    m_buttonVolumeDown->setAccessibleName(GetString(StringID::ACCESSIBLE_VOLUME_DOWN));
    m_buttonVolumeUp->setAccessibleName(GetString(StringID::ACCESSIBLE_VOLUME_UP));
}

void MainDlg::ConfigureSystemTray()
{
    // consider system which support a "tray", only
    if (QSystemTrayIcon::isSystemTrayAvailable())
    {
        if (!m_systemTray)
        {
            QPointer<QMenu> trayIconMenu = new QMenu(GetString(StringID::MENU_FILE), this);
#ifdef Q_OS_WIN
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
#endif

            trayIconMenu->addAction(GetString(StringID::MENU_SHOW_APP_WINDOW), [this]()
                {
                    PrepareShowWindow();
                    setWindowState(Qt::WindowNoState);
                    
                    // force a hide/show sequence
                    hide();
                    show();
                    activateWindow();
                });

            if (QSystemTrayIcon::supportsMessages())
            {
                trayIconMenu->addAction(GetString(StringID::MENU_SHOW_TRACK_INFO_IN_TRAY), [this]()
                    {
                        const bool trayTrackInfo = !VariantValue::Key("TrayTrackInfo").TryGet<bool>(m_config).value_or(false);
                        VariantValue::Key("TrayTrackInfo").Set(m_config, trayTrackInfo);
                        m_systemTray->contextMenu()->actions().at(1)->setChecked(trayTrackInfo);
                        PersistSettings();
                    });
                trayIconMenu->actions().at(1)->setCheckable(true);
                trayIconMenu->actions().at(1)->setChecked(VariantValue::Key("TrayTrackInfo").TryGet<bool>(m_config).value_or(false));
            }
            trayIconMenu->addAction(GetString(StringID::MENU_SOUND), this, &MainDlg::OnSound);
            trayIconMenu->addSeparator();
            trayIconMenu->addAction(QIcon(QString::fromStdString(":/exit"s + m_shade + "-16.ico"s)), GetString(StringID::MENU_QUIT), this, &MainDlg::OnQuit);

            m_systemTray = new QSystemTrayIcon(this);
            m_systemTray->setContextMenu(trayIconMenu);
            m_systemTray->setIcon(m_iconShairportQt);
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
#ifdef Q_OS_WIN
                        const auto diff = chrono::steady_clock::now() - m_timepointTrayContextMenuClosed;

                        // Windows bug: dismissing the Tray-Context menu leads to a "QSystemTrayIcon::Trigger" (which is wrong).
                        // So, we're investigating the case "Tray-Context menu dismissed" ourselves.
                        if (diff > 0ms && diff <= 500ms)
                        {
                            // the tray context had been closed previously. So, it's likely
                            // that is *not* a valid "Trigger"
                            return;
                        }
#endif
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
#ifdef Q_OS_WIN
    return m_multimediaStateReceiver && m_multimediaStateReceiver->IsActive();
#else
    return false;
#endif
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

    m_buttonPreviousTrack->setEnabled(enabled);
    m_buttonNextTrack->setEnabled(enabled);
    m_buttonVolumeDown->setEnabled(enabled);
    m_buttonVolumeUp->setEnabled(enabled);
    m_buttonPlayPauseTrack->setEnabled(enabled);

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

    if (enabled)
    {
        m_buttonPlayPauseTrack->setIcon(isPlaying ? m_iconPause : m_iconPlay);
    }
    else
    {
        m_buttonPlayPauseTrack->setIcon(m_iconPlay);
    }
    UpdateMultimediaControlAccessibleNames();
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

    if (m_labelArtistTitleInfo)
    {
        assert(m_labelAlbumTitleInfo);
        assert(m_labelTrackTitleInfo);

        m_labelAlbumTitleInfo->setText(m_strCurrentAlbum);
        m_labelTrackTitleInfo->setText(m_strCurrentTrack);
        m_labelArtistTitleInfo->setText(m_strCurrentArtist);
    }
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
#ifdef Q_OS_WIN
                if (m_bUseWinToast)
                {
                    WinToast::instance()->clear();
                }
#endif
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

            if (m_currentAlbumArt)
            {
                ico.addPixmap(*m_currentAlbumArt);
            }
            else
            {
                ico = m_iconShairportQt;
            }
#ifdef Q_OS_WIN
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

                auto handler = make_unique<WinToastHandler>(m_currentAlbumArt ? m_currentArtPng : vector<unsigned char>{},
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
#else
            m_trayMessageUrl.clear();
            m_systemTray->showMessage(m_strCurrentArtistInTray, m_strCurrentTrackInTray, ico);
#endif            
        }
    }
    m_multimediaStateReceiver->OnUpdateTrackInfo();
}

// Widget slot: state of CheckBox "Title Info" changed
#if QT_VERSION < QT_VERSION_CHECK(6, 7, 0)
void MainDlg::OnSettingTitleInfoView(int state)
#else
void MainDlg::OnSettingTitleInfoView(Qt::CheckState state)
#endif
{
    // setting of "MetaInfo"
    const bool metaInfo = state == Qt::CheckState::Checked;
    const bool currentMetaInfo = !VariantValue::Key("NoMetaInfo").TryGet<bool>(m_config).value_or(false);

    if (metaInfo != currentMetaInfo)
    {
        VariantValue::Key("NoMetaInfo").Set(m_config, !metaInfo);

        if (metaInfo)
        {
            shared_ptr<RaopServer> raopServer;
            {
                const lock_guard<mutex> guard(m_mtx);
                raopServer = m_raopServer;
            }
            if (raopServer && !raopServer->m_metaInfo)
            {
                raopServer.reset();
                RestartRaopService();
            }
        }
        WidgetCreateTitleInfoGroup();
    }
}

// Widget slot: ShowAdArt
void MainDlg::OnShowAdArt()
{
    {
        const lock_guard<recursive_mutex> guard(m_mtxTitleInfo);

        if (m_imageAlbumArt)
        {
            m_imageAlbumArt->setPixmap(m_pixmapShairport);
        }
        m_currentAlbumArt.reset();
        UpdateAlbumArtCache();
    }
    m_multimediaStateReceiver->OnUpdateTrackInfo();
}

// GUI thread, m_mtxTitleInfo must be held:
// encode the album art for GetTrackInfo, which is called on other threads (QPixmap is GUI thread only)
void MainDlg::UpdateAlbumArtCache()
{
    if (m_currentAlbumArt)
    {
        m_currentArtPng = EncodePng(*m_currentAlbumArt);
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
            if (m_imageAlbumArt)
            {
                m_imageAlbumArt->setPixmap(m_pixmapShairport);
            }
            m_currentAlbumArt.reset();
            UpdateAlbumArtCache();
        }
        else
        {
            QPixmap albumArt;

            if (albumArt.loadFromData(item->first, item->second.c_str()))
            {
                {
                    QImage surface(tr(":/ArtShadow.png"));
                    QPainter painter(&surface);

                    painter.drawPixmap(m_rectAlbumArt, albumArt.scaled(m_rectAlbumArt.width(), m_rectAlbumArt.height()));
                    painter.end();

                    m_currentAlbumArt = make_unique<QPixmap>(QPixmap::fromImage(surface));
                }
                UpdateAlbumArtCache();

                if (m_imageAlbumArt)
                {
                    m_imageAlbumArt->setPixmap(*m_currentAlbumArt);
                }
            }
        }
    }
    catch (const exception& e)
    {
        spdlog::error("failed to setPixmap: {}", e.what());
    }
    m_multimediaStateReceiver->OnUpdateTrackInfo();
}

// Widget slot: UpdateWidgets
void MainDlg::OnUpdateWidgets()
{
    if (VariantValue::Key("ShowToolTips").TryGet<bool>(m_config).value_or(false))
    {
        m_buttonPreviousTrack->setToolTip(GetString(StringID::TOOLTIP_PREV_TRACK));
        m_buttonNextTrack->setToolTip(GetString(StringID::TOOLTIP_NEXT_TRACK));
        m_buttonVolumeDown->setToolTip(GetString(StringID::TOOLTIP_VOLUME_DOWN));
        m_buttonVolumeUp->setToolTip(GetString(StringID::TOOLTIP_VOLUME_UP));
        m_buttonPlayPauseTrack->setToolTip(GetString(StringID::TOOLTIP_PLAY_PAUSE));
    }
    else
    {
        const QString emtpy;
        m_buttonPreviousTrack->setToolTip(emtpy);
        m_buttonNextTrack->setToolTip(emtpy);
        m_buttonVolumeDown->setToolTip(emtpy);
        m_buttonVolumeUp->setToolTip(emtpy);
        m_buttonPlayPauseTrack->setToolTip(emtpy);
    }
    UpdateMultimediaControlAccessibleNames();
    m_editNameAirport->setText(VariantValue::Key("APname").Get<string>(m_config).c_str());
    m_editPasswordAirport->setText(VariantValue::Key("Password").Get<string>(m_config).c_str());
    m_checkboxEnabledTitleInfo->setChecked(!VariantValue::Key("NoMetaInfo").TryGet<bool>(m_config).value_or(false));
}

// Widget slot: ShowStatus
void MainDlg::OnShowStatus(QString status)
{
    m_labelStatus->setText(status);
}

// Widget slot: SetProgressInfo
void MainDlg::OnProgressInfo(int currentSeconds, int totalSeconds, QString connectedClient)
{
    m_labelTotalTimeTitleInfo->SetValue(currentSeconds, totalSeconds);

    if (totalSeconds > 0 && currentSeconds >= 0 && currentSeconds <= totalSeconds)
    {
        m_labelProgessTimeTitleInfo->setText(TimeLabel::FormatTimeInfo(currentSeconds));

        if (m_progressBarTitleInfo->maximum() != totalSeconds)
        {
            m_progressBarTitleInfo->setMaximum(totalSeconds);
        }
        m_progressBarTitleInfo->setValue(currentSeconds);
    }
    else
    {
        if (currentSeconds > 0)
        {
            m_labelProgessTimeTitleInfo->setText(TimeLabel::FormatTimeInfo(currentSeconds));
        }
        else
        {
            m_labelProgessTimeTitleInfo->setText(TimeLabel::undefinedTimeLabel);
        }
        m_progressBarTitleInfo->setValue(0);
    }

    if (connectedClient.isEmpty())
    {
        shared_ptr<RaopServer> raopServer;
        {
            const lock_guard<mutex> guard(m_mtx);
            raopServer = m_raopServer;
        }
        if (raopServer && raopServer->GetErrorCode() == ERROR_SUCCESS)
        {
            m_labelStatus->setText(GetString(StringID::STATUS_READY));
        }
        else
        {
            if (!raopServer)
            {
                m_labelStatus->setText(QString::fromStdWString(L"..."s));
            }
            else
            {
                m_labelStatus->setText(
                    QString::fromStdWString(ErrorToString(raopServer->GetErrorCode())));
            }
        }
    }
    else
    {
        const QString strStatus = GetString(StringID::STATUS_CONNECTED) + connectedClient;
        m_labelStatus->setText(strStatus);
    }

    if (m_connectedClient != connectedClient)
    {
        m_connectedClient = connectedClient;
        UpdateTrayToolTip();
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
    // protocol, codec, format, encryption + latency preset, output mode
    const QString text = info.isEmpty() ? QString{} : info + QStringLiteral(" | ") + GetPlaybackInfo();

    if (m_labelConnectionInfo->text() != text)
    {
        m_labelConnectionInfo->setText(text);
    }
    m_labelConnectionInfo->setVisible(show && !text.isEmpty());
}

// Widget slot: "This process should end"
void MainDlg::OnQuit()
{
    if (m_systemTray)
    {
        m_systemTray->hide();
    }
    m_app->setQuitOnLastWindowClosed(true);
    close();
    m_app->quit();
}

// Widget override: the dialog is closing -> end/shtutdown
void MainDlg::closeEvent(QCloseEvent* event)
{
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

// Widget override: native (Windows) messages
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
bool MainDlg::nativeEvent(const QByteArray& eventType, void* message, qintptr* result)
#else
bool MainDlg::nativeEvent(const QByteArray& eventType, void* message, long* result)
#endif
{
#ifdef Q_OS_WIN
    if (message && eventType == "windows_generic_MSG")
    {
        const MSG* msg = static_cast<const MSG*>(message);

        if (msg->message == WM_QUERYENDSESSION || (msg->message == WM_ENDSESSION && msg->wParam))
        {
            // Windows ends the session (logoff, shutdown, restart, update):
            // the process may be terminated without any further notice
            spdlog::info("session end: saving the settings");
            PersistSettings();
        }
    }
#endif
    // let Qt handle the message as well
    return QWidget::nativeEvent(eventType, message, result);
}

// Widget override: Window shows up
void MainDlg::showEvent(QShowEvent* event)
{
    m_isHidden = false;
    spdlog::debug("showEvent");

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

    // only hide Window, if we do have a tray icon (or MPRIS on Linux)
    // otherwise we won't be able to restore the Window again
    if (QSystemTrayIcon::isSystemTrayAvailable() &&
            (VariantValue::Key("TrayIcon").TryGet<bool>(m_config).value_or(true)
 #ifdef Q_OS_UNIX
             || VariantValue::Key("SystemIntegratedMultimediaControl").TryGet<bool>(m_config).value_or(true)
 #endif
            )
       )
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
    spdlog::debug("hideEvent");
    QWidget::hideEvent(event);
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

bool MainDlg::GetServiceName(std::string& name, std::string& subName) const noexcept
{
    try
    {
        name    = "SonoraPlay"s;
        subName = EncodeToHex(VariantValue::Key("HWaddress").Get<vector<uint8_t>>(m_config));
        return true;
    }
    catch(...)
    {
    }
    return false;
}

void MainDlg::GetDesktopEntry(std::string& entry) const noexcept
{
    try
    {
        entry = "org.shairport.ShairportQt"s;
    }
    catch(...)
    {
    }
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
        Quit();
    }
    catch(...)
    {
    }
}

// Widget slot: show about dialog
void MainDlg::OnAbout()
{
    QPointer<QDialog> dlg = new QDialog(this);

    dlg->setWindowTitle(GetString(StringID::DIALOG_ABOUT));

    QPointer<QVBoxLayout> groupLayout = new QVBoxLayout;
    QPointer<QPushButton> closeButton = new QPushButton(GetString(StringID::CLOSE));

    closeButton->setDefault(true);
    closeButton->setSizePolicy(QSizePolicy::Policy::Fixed, QSizePolicy::Policy::Fixed);
    dlg->connect(closeButton, &QPushButton::clicked, dlg, &QDialog::close);

    QPointer<QLabel> labelPixmap = new QLabel;

    QPixmap pixmap(":/ShairportQt.ico");
    labelPixmap->setPixmap(pixmap.scaled(64, 64, Qt::KeepAspectRatio, Qt::SmoothTransformation));

    const QString repositoryUrl = ToQString(AppInfo::RepositoryUrl);
    const QString repositoryText = QString(repositoryUrl).remove(QStringLiteral("https://"));

    // name, version, links
    QPointer<QLabel> versionLabel = new QLabel(
        QStringLiteral("<p style=\"font-size:large\"><b>") + EscapeHtml(ToQString(AppInfo::Name)) + QStringLiteral("</b></p>") +
        QStringLiteral("<p>") + EscapeHtml(GetString(StringID::ABOUT_VERSION).arg(ToQString(AppInfo::Version))) + QStringLiteral("<br>") +
        EscapeHtml(GetString(StringID::ABOUT_TAGLINE)) + QStringLiteral("<br>") +
        EscapeHtml(GetString(StringID::ABOUT_FORMERLY)) + QStringLiteral("</p>") +
        QStringLiteral("<p><a href=\"") + repositoryUrl + QStringLiteral("\">") + EscapeHtml(repositoryText) + QStringLiteral("</a></p>"));
    versionLabel->setAlignment(Qt::AlignmentFlag::AlignHCenter);
    versionLabel->setTextFormat(Qt::TextFormat::RichText);

    // credits (names and projects aren't translated)
    const auto credit = [](const QString& name, const QString& role) -> QString
    {
        return QStringLiteral("<li><b>") + EscapeHtml(name) + QStringLiteral("</b> &ndash; ") + EscapeHtml(role) + QStringLiteral("</li>");
    };
    const QString credits =
        QStringLiteral("<p><b>") + EscapeHtml(GetString(StringID::ABOUT_CREDITS)) + QStringLiteral("</b></p><ul style=\"margin-left:-20px\">") +
        credit(QStringLiteral("Frank Friemel"), QStringLiteral("ShairportQt")) +
        credit(QStringLiteral("James Laird"), GetString(StringID::ABOUT_CREDIT_SHAIRPORT)) +
        credit(QStringLiteral("Adrien Toubiana"), GetString(StringID::ABOUT_CREDIT_AIRPLAY2)) +
        credit(QStringLiteral("Mike Brady"), GetString(StringID::ABOUT_CREDIT_SHAIRPORT_SYNC)) +
        credit(QStringLiteral("David Hammerton"), GetString(StringID::ABOUT_CREDIT_ALAC)) +
        credit(QStringLiteral("maboroshin"), GetString(StringID::ABOUT_CREDIT_JAPANESE)) +
        QStringLiteral("</ul><p><b>") + EscapeHtml(GetString(StringID::ABOUT_LIBRARIES)) + QStringLiteral("</b><br>") +
        QStringLiteral("Qt, OpenSSL, FFmpeg, spdlog, sockpp, WinToast, cpp-httplib, RapidJSON</p>") +
        QStringLiteral("<p>") + EscapeHtml(GetString(StringID::ABOUT_LICENSE)) + QStringLiteral("</p>");

    QPointer<QLabel> infoLabel = new QLabel(credits);
    infoLabel->setTextFormat(Qt::TextFormat::RichText);
    infoLabel->setWordWrap(true);
    infoLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);

    // the links are opened by the browser
    versionLabel->setOpenExternalLinks(true);

    groupLayout->addWidget(labelPixmap);
    groupLayout->addWidget(versionLabel);
    groupLayout->addWidget(infoLabel);
    groupLayout->addWidget(closeButton);

    groupLayout->setAlignment(labelPixmap, Qt::AlignmentFlag::AlignHCenter);
    groupLayout->setAlignment(versionLabel, Qt::AlignmentFlag::AlignHCenter);
    groupLayout->setAlignment(closeButton, Qt::AlignmentFlag::AlignHCenter);

    QPointer<QGroupBox> group = new QGroupBox;
    group->setLayout(groupLayout);

    QPointer<QVBoxLayout> mainLayout = new QVBoxLayout(dlg);

    mainLayout->addWidget(group);

    dlg->setLayout(mainLayout);

    // the dialog (and all its children) is deleted when leaving
    const auto deleteDialog = qScopeGuard([&dlg]() { delete dlg.data(); });

    dlg->exec();
}

// Widget slot: change airport name/password
void MainDlg::OnChangeAirport()
{
    const auto apName           = VariantValue::Key("APname").Get<string>(m_config);
    const auto password         = VariantValue::Key("Password").Get<string>(m_config);
    const auto hasPassword      = VariantValue::Key("HasPassword").Get<bool>(m_config);
    const auto startMinimized   = VariantValue::Key("StartMinimized").Get<bool>(m_config);
    const auto keepSticky       = VariantValue::Key("KeepSticky").TryGet<bool>(m_config).value_or(false);
    const auto trayIcon         = VariantValue::Key("TrayIcon").TryGet<bool>(m_config).value_or(true);

#ifdef Q_OS_WIN
    const wstring autostartName = AppSettings::GetAutostartName(m_strConfigName);
    const bool autostart = AppSettings::IsAutostartEnabled(autostartName);
#endif

    QPointer<QDialog> dlg = new QDialog(this);

    dlg->setWindowTitle(GetString(StringID::DIALOG_CHANGE_NAME_PASSWORD));

    QPointer<QFormLayout> formLayout = new QFormLayout;
    QPointer<QDialogButtonBox> buttonBox = new QDialogButtonBox;

    QPointer<QPushButton> okButton = buttonBox->addButton(GetString(StringID::OK), QDialogButtonBox::ButtonRole::AcceptRole);
    buttonBox->addButton(GetString(StringID::CANCEL), QDialogButtonBox::ButtonRole::RejectRole);

    QPointer<QLineEdit> editNameAirport = new QLineEdit;
    formLayout->addRow(new QLabel(GetString(StringID::LABEL_AIRPORT_NAME)), editNameAirport);

    formLayout->addItem(new QSpacerItem(1, 2));

    QPointer<QCheckBox> checkHasPassword = new QCheckBox;
    formLayout->addRow(new QLabel(GetString(StringID::LABEL_AIRPORT_PASSWORD)), checkHasPassword);

    QPointer<QLineEdit> editPasswordAirport = new QLineEdit;
    formLayout->addRow(tr(""), editPasswordAirport);

    formLayout->addItem(new QSpacerItem(1, 2));

    QPointer<QCheckBox> trayIconOption = new QCheckBox(GetString(StringID::LABEL_TRAY_ICON));
    formLayout->addWidget(trayIconOption);

    if (QSystemTrayIcon::isSystemTrayAvailable() && m_systemTray)
    {
        trayIconOption->setCheckState(trayIcon ? Qt::CheckState::Checked : Qt::CheckState::Unchecked);
    }
    else
    {
        trayIconOption->setCheckState(Qt::CheckState::Unchecked);
        trayIconOption->setEnabled(false);
    }
    QPointer<QCheckBox> startMinimizedOption = new QCheckBox(GetString(StringID::OPTION_MINIMIZED));
    formLayout->addWidget(startMinimizedOption);
    startMinimizedOption->setCheckState(startMinimized ? Qt::CheckState::Checked : Qt::CheckState::Unchecked);

    QPointer<QCheckBox> keepStickyOption = new QCheckBox(GetString(StringID::LABEL_KEEP_STICKY));
    formLayout->addWidget(keepStickyOption);
    keepStickyOption->setCheckState(keepSticky ? Qt::CheckState::Checked : Qt::CheckState::Unchecked);

#ifdef Q_OS_WIN
    QPointer<QCheckBox> autoStartOption = new QCheckBox(GetString(StringID::OPTION_AUTOSTART));
    formLayout->addWidget(autoStartOption);
    autoStartOption->setCheckState(autostart ? Qt::CheckState::Checked : Qt::CheckState::Unchecked);
#endif

    editNameAirport->setText(apName.c_str());
    editPasswordAirport->setText(password.c_str());
    editPasswordAirport->setReadOnly(!hasPassword);
    editPasswordAirport->setToolTip(GetString(StringID::LABEL_AIRPORT_PASSWORD));
    checkHasPassword->setChecked(hasPassword);

    dlg->connect(editPasswordAirport, &QLineEdit::textChanged, [&okButton](QString text)
        {
            okButton->setEnabled(!text.isEmpty());
        });

    dlg->connect(checkHasPassword,
#if QT_VERSION < QT_VERSION_CHECK(6, 7, 0)
        &QCheckBox::stateChanged
#else
        &QCheckBox::checkStateChanged
#endif
        , [&editPasswordAirport, &okButton](int checkState)
        {
            const bool hasPassword = checkState == Qt::CheckState::Checked;

            editPasswordAirport->setReadOnly(!hasPassword);

            if (hasPassword)
            {
                editPasswordAirport->setFocus(Qt::FocusReason::ShortcutFocusReason);
                okButton->setEnabled(!editPasswordAirport->text().isEmpty());
            }
            else
            {
                okButton->setEnabled(true);
            }
        });

    QPointer<QGroupBox> group = new QGroupBox;
    group->setLayout(formLayout);

    dlg->connect(buttonBox, &QDialogButtonBox::accepted, dlg, &QDialog::accept);
    dlg->connect(buttonBox, &QDialogButtonBox::rejected, dlg, &QDialog::reject);

    QPointer<QVBoxLayout> mainLayout = new QVBoxLayout(dlg);

    mainLayout->addWidget(group);
    mainLayout->addWidget(buttonBox);

    dlg->setLayout(mainLayout);

    // the dialog (and all its children) is deleted when leaving
    const auto deleteDialog = qScopeGuard([&dlg]() { delete dlg.data(); });

    if (QDialog::Accepted == dlg->exec() && !m_dialogClosed)
    {
        spdlog::debug("OnChangeAirport accepted");

        const auto newApName            = editNameAirport->text().toStdString();
        const auto newPassword          = editPasswordAirport->text().toStdString();
        const auto newHasPassword       = checkHasPassword->checkState() == Qt::CheckState::Checked;
        const auto newStartMinimized    = startMinimizedOption->checkState() == Qt::CheckState::Checked;
        const auto newKeepSticky        = keepStickyOption->checkState() == Qt::CheckState::Checked;
        const auto newTrayIcon          = trayIconOption->checkState() == Qt::CheckState::Checked;

        if (newTrayIcon != trayIcon)
        {
            VariantValue::Key("TrayIcon").Set(m_config, newTrayIcon);
            ConfigureSystemTray();
        }
        if (newKeepSticky != keepSticky)
        {
            VariantValue::Key("KeepSticky").Set(m_config, newKeepSticky);

            if (newKeepSticky)
            {
                setWindowFlags(windowFlags() | Qt::WindowStaysOnTopHint);
            }
            else
            {
                setWindowFlags(windowFlags() & ~Qt::WindowStaysOnTopHint);
            }
            show();
        }
        if (newStartMinimized != startMinimized)
        {
            VariantValue::Key("StartMinimized").Set(m_config, newStartMinimized);
        }

#ifdef Q_OS_WIN
        const auto newAutostart = autoStartOption->checkState() == Qt::CheckState::Checked;

        if (newAutostart != autostart)
        {
            bool autostartChanged = false;

            if (newAutostart)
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
                ShowMessageBox(m_config, StringID::AUTOSTART_FAILED, this, MsgBoxType::Warning);
            }
        }
#endif

        if (newApName != apName || newPassword != password || newHasPassword != hasPassword)
        {
            VariantValue::Key("APname").Set(m_config, newApName);
            VariantValue::Key("Password").Set(m_config, newPassword);
            VariantValue::Key("HasPassword").Set(m_config, newHasPassword);

            if (newApName != apName || newHasPassword != hasPassword || (hasPassword && newPassword != password))
            {
                // restart the RAOP service
                RestartRaopService();
            }
        }
        UpdateWidgets();
        PersistSettings();
    }
    else
    {
        spdlog::debug("OnChangeAirport dismissed");
    }
}

// Widget slot: show options dialog
void MainDlg::OnOptions()
{
    using AppSettings::LatencyPreset;

    const auto latencyPreset        = AppSettings::GetLatencyPreset(m_config);
    const auto latencyValues        = AppSettings::GetLatencyValues(m_config);
    const bool exclusive            = AppSettings::IsExclusiveOutput(m_config);
    const auto audioDevice          = VariantValue::Key("AudioDevice").TryGet<string>(m_config).value_or("default"s);
    const auto logToFile            = VariantValue::Key("DebugLogFile").TryGet<bool>(m_config).value_or(false);
    const auto noMediaControl       = VariantValue::Key("NoMediaControl").TryGet<bool>(m_config).value_or(false);
    const auto sysMediaControl      = VariantValue::Key("SystemIntegratedMultimediaControl").TryGet<bool>(m_config).value_or(true);
    const bool airPlay2             = VariantValue::Key("EnableAirPlay2").TryGet<bool>(m_config).value_or(true);
    const bool hasPassword          = VariantValue::Key("HasPassword").TryGet<bool>(m_config).value_or(false);
    const bool showConnectionInfo   = VariantValue::Key("ShowConnectionInfo").TryGet<bool>(m_config).value_or(true);
    const bool checkForUpdates      = VariantValue::Key("CheckForUpdates").TryGet<bool>(m_config).value_or(true);
    const string language           = AppSettings::GetLanguageOverride(m_config);
#ifdef Q_OS_WIN
    const bool forceNativeDnsSD     = VariantValue::Key("ForceNativeDnsSD").TryGet<bool>(m_config).value_or(false);
#endif

    QPointer<QDialog> dlg = new QDialog(this);

    dlg->setWindowTitle(GetString(StringID::DIALOG_OPTIONS));

    // (installed on the dialog right away: every widget below gets a parent before it is shown or hidden)
    QPointer<QVBoxLayout> mainLayout = new QVBoxLayout(dlg);

    QPointer<QDialogButtonBox> buttonBox = new QDialogButtonBox;

    buttonBox->addButton(GetString(StringID::OK), QDialogButtonBox::ButtonRole::AcceptRole);
    buttonBox->addButton(GetString(StringID::CANCEL), QDialogButtonBox::ButtonRole::RejectRole);

    dlg->connect(buttonBox, &QDialogButtonBox::accepted, dlg, &QDialog::accept);
    dlg->connect(buttonBox, &QDialogButtonBox::rejected, dlg, &QDialog::reject);

    //
    // Playback: latency, output device, exclusive mode
    //
    QPointer<QFormLayout> playbackLayout = new QFormLayout;

    QPointer<QComboBox> latencyDropList = new QComboBox;
    latencyDropList->setToolTip(GetString(StringID::TOOLTIP_LATENCY));

    for (const auto preset : { LatencyPreset::Minimal, LatencyPreset::Balanced, LatencyPreset::Stable, LatencyPreset::Custom })
    {
        latencyDropList->addItem(GetString(AppSettings::GetLatencyPresetNameId(preset)), static_cast<int>(preset));
    }
    latencyDropList->setCurrentIndex(max(0, latencyDropList->findData(static_cast<int>(latencyPreset))));
    playbackLayout->addRow(GetString(StringID::LABEL_LATENCY), latencyDropList);

    // the start buffer can be set by hand with "Custom" only
    QPointer<QSlider> bufferingSlider = new QSlider(Qt::Orientation::Horizontal);

    bufferingSlider->setMinimum(MIN_FILL_MS);
    bufferingSlider->setMaximum(MAX_FILL_MS);
    bufferingSlider->setSingleStep(10);
    bufferingSlider->setPageStep(100);
    bufferingSlider->setValue(clamp(latencyValues.startFillMs, MIN_FILL_MS, MAX_FILL_MS));
    bufferingSlider->setAccessibleName(GetString(StringID::LABEL_DATA_BUFFER));

    QPointer<QLabel> bufferingValue = new QLabel;
    bufferingValue->setMinimumWidth(bufferingValue->fontMetrics().horizontalAdvance(QStringLiteral("0000 ms")));

    QPointer<QWidget> bufferingRow = new QWidget;
    QPointer<QHBoxLayout> bufferingLayout = new QHBoxLayout(bufferingRow);

    bufferingLayout->setContentsMargins(0, 0, 0, 0);
    bufferingLayout->addWidget(new QLabel(GetString(StringID::LABEL_DATA_BUFFER)));
    bufferingLayout->addWidget(bufferingSlider, 1);
    bufferingLayout->addWidget(bufferingValue);
    playbackLayout->addRow(bufferingRow);

    QPointer<QLabel> latencyDetails = new QLabel;
    playbackLayout->addRow(QString{}, latencyDetails);

    // output device: "default" follows the Windows default device
    QPointer<QComboBox> soundDeviceDropList = new QComboBox;

    soundDeviceDropList->addItem(GetString(StringID::LABEL_DEFAULT_DEVICE), QStringLiteral("default"));

    try
    {
        for (const auto& device : AlsaAudio::ListDevices())
        {
            if (device.first != "default"s)
            {
                soundDeviceDropList->addItem(QString::fromStdString(device.second), QString::fromStdString(device.first));
            }
        }
    }
    catch (const exception& e)
    {
        spdlog::error("failed to list the audio devices: {}", e.what());
    }
    int currentDevice = soundDeviceDropList->findData(QString::fromStdString(audioDevice));

    if (currentDevice < 0)
    {
        // the device of the settings isn't there right now (unplugged?): keep it, unless the user picks another one
        soundDeviceDropList->addItem(QString::fromStdString(audioDevice), QString::fromStdString(audioDevice));
        currentDevice = soundDeviceDropList->count() - 1;
    }
    soundDeviceDropList->setCurrentIndex(currentDevice);
    playbackLayout->addRow(GetString(StringID::LABEL_SOUND_DEVICE), soundDeviceDropList);

    QPointer<QCheckBox> exclusiveOption = new QCheckBox(GetString(StringID::LABEL_EXCLUSIVE_MODE));
    exclusiveOption->setToolTip(GetString(StringID::TOOLTIP_EXCLUSIVE_MODE));
    exclusiveOption->setChecked(exclusive);
    playbackLayout->addRow(exclusiveOption);

    QPointer<QGroupBox> playbackGroup = new QGroupBox(GetString(StringID::GROUP_PLAYBACK));
    playbackGroup->setLayout(playbackLayout);

    //
    // AirPlay: AirPlay 2, service discovery
    //
    QPointer<QFormLayout> airPlayLayout = new QFormLayout;

    QPointer<QCheckBox> airPlay2Option = new QCheckBox(GetString(StringID::LABEL_ENABLE_AIRPLAY2));
    airPlay2Option->setChecked(airPlay2);
    // AirPlay 2 requires FFmpeg for audio decoding
    airPlay2Option->setEnabled(AirPlay2::Service::IsSupported());
    airPlayLayout->addRow(airPlay2Option);

    QPointer<QLabel> passwordNote = new QLabel(GetString(StringID::LABEL_AIRPLAY2_PASSWORD_NOTE));
    passwordNote->setWordWrap(true);
    airPlayLayout->addRow(passwordNote);

#ifdef Q_OS_WIN
    QPointer<QComboBox> dnsSdDropList = new QComboBox;

    dnsSdDropList->addItem(GetString(StringID::LABEL_BONJOUR_IF_AVAILABLE), "bonjour");
    dnsSdDropList->addItem(GetString(StringID::LABEL_SYSTEM), "system");
    dnsSdDropList->setCurrentIndex(forceNativeDnsSD ? 1 : 0);
    airPlayLayout->addRow(GetString(StringID::LABEL_DNS_SD), dnsSdDropList);
#endif

    QPointer<QGroupBox> airPlayGroup = new QGroupBox(QStringLiteral("AirPlay"));
    airPlayGroup->setLayout(airPlayLayout);

    //
    // General: language, updates, display and system integration
    //
    QPointer<QFormLayout> generalLayout = new QFormLayout;

    QPointer<QComboBox> languageDropList = new QComboBox;
    languageDropList->addItem(GetString(StringID::LANGUAGE_AUTOMATIC), QString{});

    int currentLanguage = 0;
    const QString languageOverride = QString::fromStdString(language);

    for (const auto& entry : AppSettings::GetLanguages())
    {
        const QString code = QString::fromUtf8(entry.code);

        languageDropList->addItem(QString::fromUtf8(entry.nativeName), code);

        // (compared by the language only: older versions stored e.g. "de-de")
        if (currentLanguage == 0 && languageOverride.size() >= 2 &&
            code.left(2).compare(languageOverride.left(2), Qt::CaseInsensitive) == 0)
        {
            currentLanguage = languageDropList->count() - 1;
        }
    }
    if (currentLanguage == 0 && !languageOverride.isEmpty())
    {
        // a language of the settings we don't offer: keep it selectable
        languageDropList->addItem(languageOverride, languageOverride);
        currentLanguage = languageDropList->count() - 1;
    }
    languageDropList->setCurrentIndex(currentLanguage);
    generalLayout->addRow(GetString(StringID::LABEL_LANGUAGE), languageDropList);

    QPointer<QCheckBox> checkForUpdatesOption = new QCheckBox(GetString(StringID::LABEL_CHECK_UPDATES));
    checkForUpdatesOption->setChecked(checkForUpdates);
    generalLayout->addRow(checkForUpdatesOption);

    QPointer<QCheckBox> connectionInfoOption = new QCheckBox(GetString(StringID::LABEL_SHOW_CONNECTION_DETAILS));
    connectionInfoOption->setChecked(showConnectionInfo);
    generalLayout->addRow(connectionInfoOption);

    QPointer<QCheckBox> mediaControlOption = new QCheckBox(GetString(StringID::LABEL_DISABLE_MM_CONTROL));
    mediaControlOption->setChecked(noMediaControl);
    generalLayout->addRow(mediaControlOption);

    QPointer<QCheckBox> sysMMControlOption = new QCheckBox(GetString(StringID::LABEL_ENABLE_SYS_MM_CONTROL));
    sysMMControlOption->setChecked(sysMediaControl);
    generalLayout->addRow(sysMMControlOption);

    QPointer<QCheckBox> logToFileOption = new QCheckBox(GetString(StringID::LABEL_LOG_TO_FILE));
    logToFileOption->setChecked(logToFile);
    generalLayout->addRow(logToFileOption);

    QPointer<QGroupBox> generalGroup = new QGroupBox(GetString(StringID::GROUP_GENERAL));
    generalGroup->setLayout(generalLayout);

    mainLayout->addWidget(playbackGroup);
    mainLayout->addWidget(airPlayGroup);
    mainLayout->addWidget(generalGroup);
    mainLayout->addWidget(buttonBox);

    //
    // dynamic parts (all widgets have their parent by now)
    //
    const int customDeviceBufferMs = latencyValues.deviceBufferMs;

    const auto updateLatencyWidgets = [this, latencyDropList, bufferingSlider, bufferingValue, bufferingRow, latencyDetails, customDeviceBufferMs]()
    {
        if (!latencyDropList || !bufferingSlider || !bufferingValue || !bufferingRow || !latencyDetails)
        {
            return;
        }
        const auto preset = static_cast<LatencyPreset>(latencyDropList->currentData().toInt());
        const bool custom = preset == LatencyPreset::Custom;
        const auto presetValues = AppSettings::GetPresetValues(preset);

        // "Custom" keeps the device buffer of the settings
        const int startFillMs = custom ? bufferingSlider->value() : presetValues.startFillMs;
        const int deviceBufferMs = custom ? customDeviceBufferMs : presetValues.deviceBufferMs;

        bufferingValue->setText(QString::number(bufferingSlider->value()) + QStringLiteral(" ms"));
        bufferingRow->setVisible(custom);
        latencyDetails->setText(GetString(StringID::LATENCY_DETAILS).arg(startFillMs).arg(deviceBufferMs));
    };
    dlg->connect(latencyDropList, &QComboBox::currentIndexChanged, dlg.data(), [updateLatencyWidgets](int)
        {
            updateLatencyWidgets();
        });
    dlg->connect(bufferingSlider, &QSlider::valueChanged, dlg.data(), [updateLatencyWidgets](int)
        {
            updateLatencyWidgets();
        });
    updateLatencyWidgets();

    // a password turns AirPlay 2 off (see RaopServer)
    const auto updatePasswordNote = [passwordNote, airPlay2Option, hasPassword]()
    {
        if (passwordNote && airPlay2Option)
        {
            passwordNote->setVisible(hasPassword && airPlay2Option->isChecked());
        }
    };
    dlg->connect(airPlay2Option, &QCheckBox::toggled, dlg.data(), [updatePasswordNote](bool)
        {
            updatePasswordNote();
        });
    updatePasswordNote();

    // the dialog (and all its children) is deleted when leaving
    const auto deleteDialog = qScopeGuard([&dlg]() { delete dlg.data(); });

    if (QDialog::Accepted == dlg->exec() && !m_dialogClosed)
    {
        // all changes which need a restart of the RAOP service are collected: one restart only
        bool restartRaopService = false;
        bool languageChanged = false;

        const auto newLatencyPreset     = static_cast<LatencyPreset>(latencyDropList->currentData().toInt());
        const int newStartFill          = bufferingSlider->value();
        const bool newExclusive         = exclusiveOption->isChecked();
        const string newAudioDevice     = soundDeviceDropList->currentData().toString().toStdString();
        const bool newLogToFile         = logToFileOption->isChecked();
        const bool newNoMediaControl    = mediaControlOption->isChecked();
        const bool newSysMediaControl   = sysMMControlOption->isChecked();
        const bool newAirPlay2          = airPlay2Option->isChecked();
        const bool newShowConnectionInfo = connectionInfoOption->isChecked();
        const bool newCheckForUpdates   = checkForUpdatesOption->isChecked();
#ifdef Q_OS_WIN 
        const bool newForceNativeDnsSD  = dnsSdDropList->currentData().toString().toStdString() == "system"s;

        if (newForceNativeDnsSD != forceNativeDnsSD)
        {
            VariantValue::Key("ForceNativeDnsSD").Set(m_config, newForceNativeDnsSD);
            auto dnsSD = MakeShared<DnsSD>(forceNativeDnsSD);
            
            if (dnsSD->SetForceNative(newForceNativeDnsSD))
            {
                dnsSD.Clear();

                spdlog::info("Successfully changed DnsSD to {}", newForceNativeDnsSD ? "native" : "bonjour");
                // restart the RAOP service
                restartRaopService = true;
            }
            else
            {
                spdlog::info("*Failed* to change DnsSD to {}", newForceNativeDnsSD ? "native" : "bonjour");
            }
        }
#endif
        if (newNoMediaControl != noMediaControl)
        {
            VariantValue::Key("NoMediaControl").Set(m_config, newNoMediaControl);
            m_mediaControlEnabled = !newNoMediaControl;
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
        if (newSysMediaControl != sysMediaControl)
        {
            VariantValue::Key("SystemIntegratedMultimediaControl").Set(m_config, newSysMediaControl);
            m_multimediaStateReceiver->Configure(newSysMediaControl);

            if (newSysMediaControl)
            {
                UpdateMMState();
                m_multimediaStateReceiver->OnUpdatePlayState(m_isPlaying);
                m_multimediaStateReceiver->OnUpdateTrackInfo();
            }
        }
        if (newAirPlay2 != airPlay2)
        {
            VariantValue::Key("EnableAirPlay2").Set(m_config, newAirPlay2);

            // restart the RAOP service
            restartRaopService = true;
        }
        if (newShowConnectionInfo != showConnectionInfo)
        {
            VariantValue::Key("ShowConnectionInfo").Set(m_config, newShowConnectionInfo);
            m_labelConnectionInfo->setVisible(newShowConnectionInfo && !m_labelConnectionInfo->text().isEmpty());
        }
        if (newLogToFile != logToFile)
        {
            VariantValue::Key("DebugLogFile").Set(m_config, newLogToFile);
            EnableLogToFile(newLogToFile, LOG_FILE_NAME);
        }
        if (newCheckForUpdates != checkForUpdates)
        {
            VariantValue::Key("CheckForUpdates").Set(m_config, newCheckForUpdates);

            if (m_updateChecker)
            {
                m_updateChecker->SetAutomatic(newCheckForUpdates);
            }
        }
        if (languageDropList->currentIndex() != currentLanguage)
        {
            const string newLanguage = languageDropList->currentData().toString().toStdString();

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

        // playback: used by the next session
        bool playbackChanged = false;

        if (newLatencyPreset != latencyPreset ||
            (newLatencyPreset == LatencyPreset::Custom && newStartFill != latencyValues.startFillMs))
        {
            AppSettings::SetLatencyPreset(m_config, newLatencyPreset,
                newLatencyPreset == LatencyPreset::Custom ? optional<int>(newStartFill) : optional<int>{});
            playbackChanged = true;
        }
        if (newExclusive != exclusive)
        {
            AppSettings::SetExclusiveOutput(m_config, newExclusive);
            playbackChanged = true;
        }
        if (newAudioDevice != audioDevice)
        {
            VariantValue::Key("AudioDevice").Set(m_config, newAudioDevice);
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
        PersistSettings();

        if (restartRaopService)
        {
            RestartRaopService();
        }
        if (languageChanged)
        {
            ShowMessageBox(m_config, StringID::LANGUAGE_RESTART, this);
        }
    }
    else
    {
        spdlog::debug("OnOptions dismissed");
    }
}

// Widget slot: Edit -> Sound... (modeless, one instance)
void MainDlg::OnSound()
{
    if (m_dialogClosed)
    {
        return;
    }
    if (!m_soundDlg)
    {
        auto* soundDlg = new SoundDlg(this, m_config);

        soundDlg->setAttribute(Qt::WA_DeleteOnClose);
        m_soundDlg = soundDlg;
    }
    m_soundDlg->show();
    m_soundDlg->raise();
    m_soundDlg->activateWindow();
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

        QMessageBox msgBox(this);

        msgBox.setWindowIcon(m_iconShairportQt);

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

#ifdef Q_OS_WIN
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
#endif
    if (m_systemTray && m_systemTray->isVisible() && QSystemTrayIcon::supportsMessages())
    {
        // a click on the message opens the release page
        m_trayMessageUrl = url;
        m_systemTray->showMessage(title, text, m_iconShairportQt);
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
