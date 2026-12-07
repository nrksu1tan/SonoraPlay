#pragma once

#include <QApplication>
#include <QLabel>
#include <QMenuBar>
#include <QGroupBox>
#include <QLineEdit>
#include <QPushButton>
#include <QCheckBox>
#include <QProgressBar>
#include <QPixmap>
#include <QString>
#include <QByteArray>
#include <QFormLayout>
#include <QPointer>
#include <QSystemTrayIcon>
#include <QAction>
#include <QSharedMemory>
#include <QTimer>
#include <QDialog>

#include <future>
#include <atomic>
#include <memory>
#include <thread>
#include <mutex>
#include <list>
#include <chrono>
#include <functional>
#include <vector>
#include <stdint.h>
#include <LayerCake.h>
#include "RaopServer.h"
#include "RaopEndpoint.h"
#include "Condition.h"
#include "dnssd.h"
#include "DacpService.h"
#include "KeyboardHook.h"
#include "IMultimediaStateReceiver.h"
#include "IMultimediaStateProvider.h"
#include "ThreadPool.h"

class TimeLabel;
class UpdateChecker;

//
// based on Qt example: https://doc.qt.io/qt-6/qtwidgets-layouts-basiclayouts-example.html
//
class MainDlg 
    : public QWidget
    , public IRaopEvents
    , public IDnsSDEvents
    , protected KeyboardHook::ICallback
    , public IRtpRequestHandler
    , protected IMultimediaStateProvider
{
    Q_OBJECT

public:
    MainDlg(QApplication* app,
        const SharedPtr<IValueCollection>& config,
        const std::string& configName,
        bool startInBackground,
        std::shared_ptr<IMultimediaStateReceiver>&& multimediaStateReceiver,
        std::function<bool()> saveConfig);
    ~MainDlg();

    // Shows the window, or (--background, "start minimized to tray") just the tray icon. GUI thread only.
    void Start();

    // Stops all services and threads, saves the settings. Idempotent, GUI thread only.
    // Used by closeEvent, QCoreApplication::aboutToQuit and the destructor.
    void Shutdown() noexcept;

    // Saves the settings (incl. window geometry), if anything has changed. GUI thread only.
    void PersistSettings() noexcept;

private:
    void RunScheduler() noexcept;

    void CreateMenuBar();
    void WidgetCreateStatusGroup();
    void WidgetCreateAirportGroup();
    void WidgetCreateTitleInfoGroup();
    void WidgetCreateMultimediaControlGroup();
    void UpdateMultimediaControlAccessibleNames();
    
    void ConfigureDacpBrowser();
    void ConfigureSystemTray();
    void SendDacpCommand(const std::string& cmd);       // asynchronous: queued to the DACP command worker
    void SendDacpCommandSync(const std::string& cmd);   // blocks for up to ~600ms: never call it on the GUI- or keyboard hook-thread
    bool IsRemoteControlAvailable() const;
    bool IsSystemMediaControlActive() const noexcept;
    bool HasActiveSession();
    bool CanHideToTray() const;
    void InitializeSystemIntegration();

    // (re-)start of the RAOP service, coalesced and serialized on m_raopWorker
    void RestartRaopService();
    void RunRaopServiceRestart() noexcept;

    void StoreWindowGeometry(bool force);
    void UpdateAlbumArtCache();

    void Minimize();
    
    QString GetString(int id) const;
    void PrepareShowWindow();

    void UpdateTrayToolTip();
    QString GetPlaybackInfo() const;
    void ShowUpdateNotification(const QString& version, const QString& url);

protected:
    // implemenation of IRaopEvents
    void OnCreateRaopService(bool success) noexcept override;
    void OnSetCurrentDacpID(DacpID&& dacpID) noexcept override;
    void OnSetCurrentDmapInfo(DmapInfo&& dmapInfo) noexcept override;
    void OnSetCurrentImage(const char* data, size_t dataLen, std::string&& imageType) noexcept override;

protected:
    // implemenation of IDnsSDEvents
    void OnDNSServiceBrowseReply(
        bool registered,
        uint32_t interfaceIndex,
        const char* serviceName,
        const char* regtype,
        const char* replyDomain) noexcept override;

protected:
    // QWidget overrides
    void closeEvent(QCloseEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    bool nativeEvent(const QByteArray& eventType, void* message, qintptr* result) override;
#else
    bool nativeEvent(const QByteArray& eventType, void* message, long* result) override;
#endif

    // Keyboard-Hook implementation (called on the keyboard hook thread)
    bool OnKeyPressed(KeyboardHook::Key key) noexcept override;

    // IRtpRequestHandler implementation
    void OnRequest(RtpEndpoint*, std::unique_ptr<RtpPacket>&& packet) override;

    // IMultimediaStateProvider implementation
    bool GetServiceName(std::string& name, std::string& subName) const noexcept override;
    void GetDesktopEntry(std::string& entry) const noexcept override;
    void PlayPause() noexcept override;
    void SkipNext() noexcept override;
    void SkipPrevious() noexcept override;
    double GetVolume() const noexcept override;
    void SetVolume(double v) noexcept override;
    bool GetTrackInfo(std::wstring& track, std::wstring& album, std::wstring& artist, std::vector<unsigned char>& art) noexcept override;
    void ShowWindow() noexcept override;
    void QuitApp() noexcept override;

signals:
    void ShowMessage(int text) const;
    void UpdateMMState() const;
    void UpdateWidgets() const;
    void SetProgressInfo(int currentSeconds, int totalSeconds, QString connectedClient);
    void SetConnectionInfo(QString info);
    void ShowStatus(QString status);
    void SetPlayState(bool isPlaying);
    void ShowDmapInfo(QString album, QString track, QString artist);
    void ShowAlbumArt();
    void ShowAdArt();
    void ShowToastMessage();
    void ActivateWindow();
    void HideWindow();
    void Quit();
    void UpdateCheckFinished(int status, QString version, QString url, bool manual);
    void OpenUrl(QString url);

private slots:
    void OnQuit();
    void OnShowMessage(int text);
    void OnUpdateMMState();
    void OnOptions();
    void OnAbout();
    void OnChangeAirport();
    void OnUpdateWidgets();
    void OnProgressInfo(int currentSeconds, int totalSeconds, QString connectedClient);
    void OnConnectionInfo(QString info);
    void OnShowStatus(QString status);
    void OnPlayState(bool isPlaying);
    void OnDmapInfo(QString album, QString track, QString artist);
    void OnAlbumArt();
    void OnShowAdArt();
    void OnUpdateTray();
    void OnShowToastMessage();
    void OnActivateWindow();
    void OnHideWindow();
    void OnSound();
    void OnCheckForUpdates();
    void OnUpdateCheckFinished(int status, QString version, QString url, bool manual);
    void OnOpenUrl(QString url);

#if QT_VERSION < QT_VERSION_CHECK(6, 7, 0)
    void OnSettingTitleInfoView(int state);
#else
    void OnSettingTitleInfoView(Qt::CheckState state);
#endif

private:
    using ImageQueueItem = std::pair<QByteArray, std::string>;
    using ImageQueueItemPtr = std::unique_ptr<ImageQueueItem>;
    using TimePoint = std::chrono::steady_clock::time_point;
#ifdef Q_OS_WIN
    class ToastActivationTarget;
#endif

    QApplication* const                 m_app;
    const SharedPtr<IValueCollection>  	m_config;
    const std::string                   m_strConfigName;
    const bool                          m_startInBackground;
    const SharedPtr<DnsSD>              m_dnsSD;
    const std::function<bool()>         m_saveConfig;
    KeyboardHook::Handle                m_handleKeyboardHook;
    std::mutex                          m_mtx;
    DacpID                              m_currentDacpID;
    std::map<uint64_t, DacpServicePtr>  m_mapDacpService;
    ShairportQT::Condition              m_condDatachange;
    std::list<ImageQueueItemPtr>        m_imageQueue;
    std::atomic_uint64_t                m_timePointShowAlbumArt{ 0 };
    std::atomic_int64_t                 m_timePointShowToastMessage{ 0 };    // steady_clock ticks, 0 = none pending
#ifdef Q_OS_WIN    
    bool                                m_bUseWinToast{ false };
    std::atomic_uint64_t                m_fileImagePostFix{ 0 };
    std::shared_ptr<ToastActivationTarget> m_toastActivationTarget;
#endif
    std::atomic_bool                    m_dialogClosed{ false };
    bool                                m_shutdownDone{ false };
    std::atomic_bool                    m_remoteControlAvailable{ false };
    std::atomic_bool                    m_mediaControlEnabled{ true };
    std::atomic_bool                    m_raopRestartPending{ false };
    QByteArray                          m_savedGeometry;
    QPointer<QTimer>                    m_persistTimer;
    std::atomic_bool                    m_firstShowEvent{ true };
    std::atomic_int                     m_ackShowEvent{ 0 };
    std::atomic_bool                    m_isHidden{ false };
    std::atomic_bool                    m_isPlaying{ false };
    std::atomic_bool                    m_manualUpdateCheck{ false };
    std::list<std::future<void>>        m_listAsyncOperations;
    DnsHandlePtr                        m_dacpBrowser;
    std::shared_ptr<RaopServer>         m_raopServer;
    std::unique_ptr<std::thread>        m_scheduler;
    std::string                         m_shade;

    // Qt Widgets
    // Menu
    // read about the Qt Object Model: https://doc.qt.io/qt-6/object.html
    QPointer<QMenuBar>                  m_menuBar;

    // Status Group
    QPointer<QGroupBox>                 m_groupBoxStatus;
    QPointer<QLabel>                    m_labelStatus;
    QPointer<QLabel>                    m_labelConnectionInfo;
    QPointer<QPushButton>               m_buttonMinimize;

    // Airport Group
    QPointer<QGroupBox>                 m_groupBoxAirport;
    QPointer<QPushButton>               m_buttonChangeAirport;
    QPointer<QLineEdit>                 m_editNameAirport;
    QPointer<QLineEdit>                 m_editPasswordAirport;

    // TitleInfo Group
    std::recursive_mutex                m_mtxTitleInfo;
    QPointer<QGroupBox>                 m_groupBoxTitleInfo;
    QPointer<QCheckBox>                 m_checkboxEnabledTitleInfo;
    QPointer<QLabel>                    m_imageAlbumArt;
    QPixmap                             m_pixmapShairport;
    QRect                               m_rectAlbumArt;
    std::unique_ptr<QPixmap>            m_currentAlbumArt;
    std::vector<unsigned char>          m_logoPng;          // PNG of m_pixmapShairport
    std::vector<unsigned char>          m_currentArtPng;    // PNG of m_currentAlbumArt (encoded on the GUI thread)

    QPointer<QVBoxLayout>               m_albumArtLayout;

    QPointer<QLabel>                    m_labelProgessTimeTitleInfo;
    QPointer<TimeLabel>                 m_labelTotalTimeTitleInfo;
    QPointer<QProgressBar>              m_progressBarTitleInfo;
    
    QPointer<QLabel>                    m_labelArtistTitleInfo;
    QString                             m_strCurrentArtist;
    QString                             m_strCurrentArtistInTray;

    QPointer<QLabel>                    m_labelTrackTitleInfo;
    QString                             m_strCurrentTrack;
    QString                             m_strCurrentTrackInTray;

    QPointer<QLabel>                    m_labelAlbumTitleInfo;
    QString                             m_strCurrentAlbum;

    QPointer<QVBoxLayout>               m_titleInfoLayout;

    // MultimediaControl Group
    QPointer<QGroupBox>                 m_groupBoxMultimediaControl;
    const QIcon                         m_iconShairportQt;
    const QIcon                         m_iconPlay;
    const QIcon                         m_iconPause;
    QPointer<QPushButton>               m_buttonPreviousTrack;
    QPointer<QPushButton>               m_buttonNextTrack;
    QPointer<QPushButton>               m_buttonVolumeDown;
    QPointer<QPushButton>               m_buttonVolumeUp;
    QPointer<QPushButton>               m_buttonPlayPauseTrack;

    // Tray
    QPointer<QSystemTrayIcon>           m_systemTray;
    TimePoint                           m_timepointTrayContextMenuClosed;
    QString                             m_trayMessageUrl;       // opened by a click on the tray message (no WinToast)
    QString                             m_connectedClient;      // GUI thread
    QString                             m_connectionInfo;       // GUI thread

    // Sound dialog (modeless)
    QPointer<QDialog>                   m_soundDlg;

    // global instance handling
    QPointer<QSharedMemory>             m_instance;
    std::unique_ptr<RtpEndpoint>        m_instanceEndpoint;

    // Multimedia State Receiver
    const std::shared_ptr<IMultimediaStateReceiver> m_multimediaStateReceiver;
    std::atomic_int64_t                 m_currentVolume{ 0 };

    // release check (stopped first by Shutdown)
    std::unique_ptr<UpdateChecker>      m_updateChecker;

    // the thread pools have to be the last members: their destructors join with
    // jobs, which access the members above
    ThreadPool                          m_raopWorker;           // RAOP service (re-)starts, DACP browser (1 thread, serialized)
    ThreadPool                          m_dacpCommandQueue;     // DACP/AirPlay 2 remote commands (1 thread, in order)
    ThreadPool                          m_threadSetVolume;
    ThreadPool                          m_asyncTasks;
};
