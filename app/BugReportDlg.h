#pragma once

#include <QDialog>
#include <QString>
#include <QStringList>

#include <functional>

class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QWidget;

namespace ui
{
    class ChipGroup;
    class ToggleSwitch;
}

//
// "Report a problem": first what kind of problem it is (with the answer right away where there is one, e.g. video
// isn't supported, the network blocks AirPlay), then the user describes what happened. Sonora Play adds the
// details of the app and of Windows, what the sender is and the last lines of its log (no addresses, no names)
// and opens a new issue on GitHub with all of it filled in. Nothing is sent by Sonora Play itself: the user sees
// the issue in the browser and sends it there.
//
class BugReportDlg
    : public QDialog
{
    Q_OBJECT

public:
    enum class Kind
    {
        NotFound,       // not in the AirPlay list
        NoSound,
        Stutter,        // the sound stutters or drops
        Video,          // video or screen mirroring (not supported)
        Control,        // pause, the buttons, the media keys
        Crash,          // closes or freezes
        Other,
        Count
    };

    struct Input
    {
        QString     systemDetails;      // versions, settings, the network check (nothing personal)
        QStringList log;                // the last lines of the recent log, already sanitized
        QString     device;             // what the last sender is (fills in "device")
        bool        debugLog{ false };  // "Write a log file" is on: SonoraPlay.log can be attached
        QString     networkProblem;     // the current network problem (empty: none found)
        bool        canFixNetwork{ false };
        QString     crash;              // a crash to report (empty: none)
    };

    BugReportDlg(std::function<QString(int)> getString, Input input, QWidget* parent);

    // the URL of a new issue with the form "bug_report.yml" filled in (empty parts are left out); the log is cut
    // (its oldest lines first) to keep the URL short enough for GitHub
    static QString IssueUrl(Kind kind, const QString& what, const QString& device, const QString& details, const QStringList& log);
    static constexpr int MaxUrlLength = 7600;

    // the report as Markdown (for "Copy")
    QString Report() const;

    Kind CurrentKind() const;
    void SetKind(Kind kind);

    // (tests)
    QPlainTextEdit* WhatField() const noexcept;
    QLineEdit* DeviceField() const noexcept;
    QPushButton* OpenButton() const noexcept;
    ui::ToggleSwitch* DetailsSwitch() const noexcept;
    ui::ChipGroup* KindChoice() const noexcept;
    QLabel* TipLabel() const noexcept;
    QPushButton* TipButton() const noexcept;

signals:
    void OpenLogFolderRequested();
    void OpenCrashFolderRequested();
    void FixNetworkRequested();
    void OpenSoundSettingsRequested();
    void OpenReceiverSettingsRequested();   // (the AirPlay mode)

private:
    QString Details() const;
    QStringList Log() const;
    void UpdateButtons();
    void UpdateTip();

    const std::function<QString(int)>   m_getString;
    const Input                         m_input;
    ui::ChipGroup*                      m_kind;
    QWidget*                            m_tip;
    QLabel*                             m_tipText;
    QPushButton*                        m_tipButton;
    QPlainTextEdit*                     m_what;
    QLineEdit*                          m_device;
    ui::ToggleSwitch*                   m_addDetails;
    QLabel*                             m_detailsView;
    QLabel*                             m_logLink;
    QPlainTextEdit*                     m_logView;
    QPushButton*                        m_copy;
    QPushButton*                        m_open;
};
