#pragma once

#include <QDialog>
#include <QPointer>
#include <QString>

#include "LayerCake.h"
#include "dsp/DspChain.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QSlider;
class QTimer;
class QPushButton;

//
// "Sound" dialog: equalizer (10 bands + preamp, presets), crossfeed and volume normalization.
// Modeless; every change is applied right away (throttled while a slider is dragged) and stored in the config.
// GUI thread only.
//
class SoundDlg
    : public QDialog
{
public:
    SoundDlg(QWidget* parent, const SharedPtr<IValueCollection>& config);
    ~SoundDlg() override;

    // applies and stores a pending change right away
    void Flush();

protected:
    void done(int result) override;

private:
    QString GetString(int id) const;
    QString FormatGain(int tenthDb) const;

    void LoadToWidgets(const Dsp::Settings& settings);
    Dsp::Settings ReadFromWidgets() const;

    void OnSliderChanged(int band, int value);   // band -1: preamp
    void OnPresetSelected(int index);
    void OnReset();
    void UpdateEnabledState();
    void SelectPresetForGains();
    void ScheduleApply();
    void Apply();

private:
    const SharedPtr<IValueCollection>   m_config;
    QPointer<QCheckBox>                 m_checkEqualizer;
    QPointer<QComboBox>                 m_comboPreset;
    QPointer<QSlider>                   m_sliderPreamp;
    QPointer<QLabel>                    m_labelPreamp;
    QPointer<QSlider>                   m_sliders[Dsp::EqBands];
    QPointer<QLabel>                    m_labels[Dsp::EqBands];
    QPointer<QCheckBox>                 m_checkCrossfeed;
    QPointer<QComboBox>                 m_comboCrossfeed;
    QPointer<QCheckBox>                 m_checkNormalize;
    QPointer<QTimer>                    m_applyTimer;
    bool                                m_updatingWidgets{ false };
    bool                                m_pendingChange{ false };
    bool                                m_customGainsChanged{ false };
};
