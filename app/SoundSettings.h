#pragma once

#include <QObject>
#include <QPointer>
#include <QString>

#include "LayerCake.h"
#include "dsp/DspChain.h"

class QLabel;
class QTimer;
class QWidget;

namespace ui
{
    class Card;
    class ComboBox;
    class SegmentedControl;
    class Slider;
    class ToggleSwitch;
}

//
// The sound processing settings of the settings window: volume leveling and crossfeed (page "Sound"),
// the equalizer with its presets and the preamp (page "Equalizer").
// Every change is applied right away (throttled while a slider is dragged) and stored in the config.
// GUI thread only.
//
class SoundSettings
    : public QObject
{
    Q_OBJECT

public:
    SoundSettings(const SharedPtr<IValueCollection>& config, QObject* parent);
    ~SoundSettings() override;

    // the card with volume leveling and crossfeed
    ui::Card* CreateProcessingCard(QWidget* parent);

    // the equalizer: on/off, the preset, the bands and the preamp
    QWidget* CreateEqualizer(QWidget* parent);

    // "Loudness", "Custom" or "Off": the state of the equalizer in a few words
    QString Summary() const;

    // applies and stores a pending change right away
    void Flush();

    // shows the settings of the config again (e.g. when the settings window is shown again)
    void Reload();

signals:
    // anything has changed (e.g. the summary)
    void Changed();

private:
    QString GetString(int id) const;
    static QString FormatGain(int tenthDb);

    void LoadToWidgets(const Dsp::Settings& settings);
    Dsp::Settings ReadFromWidgets() const;

    void OnSliderChanged(int band, int value);   // band -1: preamp
    void OnPresetSelected(int index);
    void OnReset();
    void UpdateEnabledState();
    void UpdateResponse();              // the curve, and how far the level is lowered automatically
    void SelectPresetForGains();
    void ScheduleApply();
    void Apply();

private:
    const SharedPtr<IValueCollection>   m_config;
    Dsp::Settings                       m_settings;         // the values while a part isn't created yet
    QPointer<ui::ToggleSwitch>          m_checkNormalize;
    QPointer<ui::SegmentedControl>      m_crossfeed;        // off, light, medium, strong
    QPointer<ui::ToggleSwitch>          m_checkEqualizer;
    QPointer<ui::ComboBox>              m_presets;
    QPointer<QWidget>                   m_bandsPanel;
    QPointer<QWidget>                   m_curve;            // the response above the bands
    QPointer<QWidget>                   m_presetRow;
    QPointer<QWidget>                   m_preampRow;
    QPointer<ui::Slider>                m_sliderPreamp;
    QPointer<QLabel>                    m_labelPreamp;
    QPointer<ui::Slider>                m_sliders[Dsp::EqBands];
    QPointer<QLabel>                    m_labels[Dsp::EqBands];
    QPointer<QTimer>                    m_applyTimer;
    bool                                m_updatingWidgets{ false };
    bool                                m_pendingChange{ false };
    bool                                m_customGainsChanged{ false };
};
