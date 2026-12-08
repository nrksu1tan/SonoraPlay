#pragma once

#include <QDialog>
#include <QList>
#include <QPointer>
#include <QString>

#include <functional>
#include <utility>
#include <vector>

#include "AppSettings.h"
#include "MiniPlayerPolicy.h"
#include "LayerCake.h"

class QLabel;
class QAbstractButton;
class QLineEdit;
class QPushButton;
class QScrollArea;
class QStackedWidget;
class QVBoxLayout;
class SoundSettings;

namespace ui
{
    class Card;
    class ChoiceGroup;
    class ComboBox;
    class NavigationRow;
    class Row;
    class SegmentedControl;
    class Slider;
    class ToggleSwitch;
}

// the values the settings window shows and returns (MainDlg reads and applies them)
struct SettingsValues
{
    // receiver
    QString     apName;
    QString     password;
    bool        hasPassword{ false };
    bool        airPlay2{ true };
    bool        airPlay2Supported{ true };
    bool        forceNativeDnsSD{ false };

    // sound: devices are (id, name), "default" first
    std::vector<std::pair<QString, QString>> devices;
    QString     audioDevice;
    AppSettings::LatencyPreset latencyPreset{ AppSettings::LatencyPreset::Balanced };
    int         startFillMs{ 0 };
    int         customDeviceBufferMs{ 0 };
    bool        exclusive{ false };
    QString     exclusiveNote;              // instead of its subtitle while it's on: where it doesn't work

    // control
    bool        noMediaControl{ false };
    bool        sysMediaControl{ true };
    bool        trayAvailable{ true };
    bool        trayIcon{ true };
    bool        trayTrackInfo{ false };

    // window and mini player
    int         theme{ 0 };                 // ui::SchemePreference
    bool        keepSticky{ false };
    bool        spinRecord{ true };
    bool        showTrackInfo{ true };
    bool        showConnectionInfo{ true };
    bool        miniPlayer{ true };
    int         miniPlayerCorner{ 3 };      // ui::ScreenCorner
    int         miniPlayerMode{ 0 };        // MiniPlayerMode

    // system: languages are (name, code), "Automatic" (empty code) first
    bool        autostart{ false };
    bool        startMinimized{ false };
    std::vector<std::pair<QString, QString>> languages;
    int         languageIndex{ 0 };
    bool        checkForUpdates{ true };
    bool        logToFile{ false };
};

// when the mini player shows up by itself
using MiniPlayerMode = MiniPlayerPolicy::Mode;

//
// The settings window in the style of Windows 11: the sections on the left (with a search above them),
// cards with the settings on the right. There is no "OK": every change is reported right away (Changed),
// text fields when they are left. The equalizer and the effects are stored by SoundSettings itself.
//
class SettingsDlg
    : public QDialog
{
    Q_OBJECT

public:
    enum class Page
    {
        Receiver,
        Sound,
        Equalizer,
        Control,
        Window,
        System,
        About,
        Count
    };

    SettingsDlg(const SettingsValues& values, std::function<QString(int)> getString, const SharedPtr<IValueCollection>& config, QWidget* parent);

    SettingsValues Values() const;

    // shows other values (the window is kept and shown again: much faster than a new one); doesn't emit Changed
    void Reload(const SettingsValues& values);

    // the output devices, when they have been listed (in the background); keeps the selection
    void SetDevices(const std::vector<std::pair<QString, QString>>& devices, const QString& current);

    void ShowPage(Page page);
    Page CurrentPage() const noexcept;

    // the mini player has been dragged into another corner
    void SetMiniPlayerCorner(int corner);

    // an update is ready: the button of the About page says "Update to <version>" (empty: "Check for updates")
    void SetUpdateVersion(const QString& version);

    // (preview)
    QScrollArea* PageScrollArea(Page page) const;
    void SetSearchText(const QString& text);

signals:
    // a setting has changed: apply Values() now
    void Changed();

    void CheckUpdatesRequested();
    void ReportProblemRequested();

    // "Update to x" (see SetUpdateVersion)
    void InstallUpdateRequested();
    void OpenLogFolderRequested();

protected:
    void done(int result) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct Entry
    {
        Page                page;
        QString             title;
        QString             subtitle;
        QString             help;
        QPointer<QWidget>   row;
    };

    QScrollArea* AddPage(Page page, const QString& title, QVBoxLayout*& layout);
    ui::Card* AddGroup(QVBoxLayout* layout, const QString& header);
    ui::Row* AddRow(Page page, ui::Card* card, const QString& title, QWidget* control, const QString& subtitle = {},
        const QString& help = {});
    QString PageTitle(Page page) const;

    void CreateReceiverPage();
    void CreateSoundPage();
    void CreateEqualizerPage();
    void CreateControlPage();
    void CreateWindowPage();
    void CreateSystemPage();
    void CreateAboutPage();
    void CreateSearchPage();

    void UpdateDynamicParts();
    void UpdateSearch();
    void Reveal(const Entry& entry);
    void NotifyChanged();

    SettingsValues                      m_initial;
    const std::function<QString(int)>   m_getString;
    const SharedPtr<IValueCollection>   m_config;

    QPointer<SoundSettings>             m_sound;
    QPointer<QLineEdit>                 m_search;
    QList<QAbstractButton*>             m_navButtons;
    QPointer<QStackedWidget>            m_pages;
    QList<QScrollArea*>                 m_pageAreas;
    QPointer<QScrollArea>               m_searchArea;
    QPointer<QLabel>                    m_searchTitle;
    QPointer<QLabel>                    m_searchEmpty;
    QPointer<ui::Card>                  m_searchResults;
    QList<QWidget*>                     m_searchRows;
    std::vector<Entry>                  m_entries;
    Page                                m_page{ Page::Receiver };
    bool                                m_loading{ true };

    QPointer<QLineEdit>                 m_name;
    QPointer<ui::ToggleSwitch>          m_requirePassword;
    QPointer<ui::Row>                   m_passwordRow;
    QPointer<ui::Row>                   m_exclusiveRow;
    QPointer<QLineEdit>                 m_password;
    QPointer<ui::SegmentedControl>      m_airPlay2;                 // all sound (AirPlay 1) or AirPlay 2
    QPointer<ui::Row>                   m_airPlay2Row;
    QPointer<ui::ComboBox>              m_dnsSd;

    QPointer<ui::ComboBox>              m_device;
    QPointer<ui::ToggleSwitch>          m_exclusive;
    QPointer<ui::SegmentedControl>      m_latency;
    QPointer<ui::Row>                   m_latencyRow;
    QPointer<ui::Row>                   m_bufferRow;
    QPointer<ui::Slider>                m_buffer;
    QPointer<QLabel>                    m_bufferValue;
    QPointer<ui::NavigationRow>         m_equalizerRow;

    QPointer<ui::ToggleSwitch>          m_mediaControl;
    QPointer<ui::ToggleSwitch>          m_sysMediaControl;
    QPointer<ui::ToggleSwitch>          m_trayIcon;
    QPointer<ui::ToggleSwitch>          m_trayTrackInfo;

    QPointer<ui::SegmentedControl>      m_theme;
    QPointer<ui::ToggleSwitch>          m_keepSticky;
    QPointer<ui::ToggleSwitch>          m_spinRecord;
    QPointer<ui::ToggleSwitch>          m_trackInfo;
    QPointer<ui::ToggleSwitch>          m_connectionInfo;
    QPointer<ui::ToggleSwitch>          m_miniPlayer;
    QPointer<ui::ChoiceGroup>           m_miniCorner;
    QPointer<ui::Row>                   m_miniCornerRow;
    QPointer<ui::ComboBox>              m_miniMode;
    QPointer<ui::Row>                   m_miniModeRow;

    QPointer<ui::ToggleSwitch>          m_autostart;
    QPointer<ui::ToggleSwitch>          m_startMinimized;
    QPointer<ui::ToggleSwitch>          m_checkForUpdates;
    QPointer<ui::ComboBox>              m_language;
    QPointer<ui::ToggleSwitch>          m_logToFile;
    QPointer<QPushButton>               m_updatesButton;
    QString                             m_updateVersion;
};
