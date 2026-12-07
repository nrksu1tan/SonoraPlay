#include "SoundDlg.h"

#include <cmath>

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QTimer>
#include <QVBoxLayout>

#include <spdlog/spdlog.h>

#include "AppSettings.h"
#include "localization/StringIDs.h"

using namespace std;

namespace
{
    // the sliders work in tenths of a dB
    constexpr int SliderRange = 120;            // +-12 dB
    constexpr int SliderStep = 5;               // 0.5 dB
    constexpr int ApplyIntervalMs = 50;         // at most 20 updates per second while dragging

    constexpr int BandFrequencies[Dsp::EqBands] = { 31, 62, 125, 250, 500, 1000, 2000, 4000, 8000, 16000 };

    int ToSlider(float db) noexcept
    {
        const int value = static_cast<int>(std::lround(db * 10.f));
        return value < -SliderRange ? -SliderRange : (value > SliderRange ? SliderRange : value);
    }

    float FromSlider(int value) noexcept
    {
        return static_cast<float>(value) / 10.f;
    }

    QSlider* CreateGainSlider()
    {
        QSlider* slider = new QSlider(Qt::Orientation::Vertical);

        slider->setRange(-SliderRange, SliderRange);
        slider->setSingleStep(SliderStep);
        slider->setPageStep(SliderStep * 6);
        slider->setTickPosition(QSlider::TickPosition::TicksBothSides);
        slider->setTickInterval(SliderRange / 2);
        slider->setMinimumHeight(150);
        return slider;
    }
}

SoundDlg::SoundDlg(QWidget* parent, const SharedPtr<IValueCollection>& config)
    : QDialog(parent)
    , m_config{ config }
{
    setWindowTitle(GetString(StringID::DIALOG_SOUND));

    m_applyTimer = new QTimer(this);
    m_applyTimer->setSingleShot(true);
    m_applyTimer->setInterval(ApplyIntervalMs);
    connect(m_applyTimer, &QTimer::timeout, this, [this]() { Apply(); });

    //
    // equalizer
    //
    m_checkEqualizer = new QCheckBox(GetString(StringID::LABEL_EQUALIZER));

    m_comboPreset = new QComboBox;
    const auto& presets = AppSettings::GetEqPresets();

    for (size_t i = 0; i < presets.size(); ++i)
    {
        m_comboPreset->addItem(GetString(presets[i].nameId), static_cast<int>(i));
    }
    m_comboPreset->addItem(GetString(StringID::EQ_PRESET_CUSTOM), -1);

    QLabel* presetLabel = new QLabel(GetString(StringID::LABEL_EQ_PRESET));
    presetLabel->setBuddy(m_comboPreset);

    QHBoxLayout* headerLayout = new QHBoxLayout;
    headerLayout->addWidget(m_checkEqualizer);
    headerLayout->addStretch(1);
    headerLayout->addWidget(presetLabel);
    headerLayout->addWidget(m_comboPreset);

    QGridLayout* bandsLayout = new QGridLayout;
    bandsLayout->setHorizontalSpacing(6);

    const int valueLabelWidth = fontMetrics().horizontalAdvance(QStringLiteral("+12.0")) + 4;
    const QString dB = GetString(StringID::LABEL_DB);

    // scale
    {
        QVBoxLayout* scaleLayout = new QVBoxLayout;

        QLabel* top = new QLabel(QStringLiteral("+12 ") + dB);
        QLabel* middle = new QLabel(QStringLiteral("0 ") + dB);
        QLabel* bottom = new QLabel(QStringLiteral("-12 ") + dB);

        top->setAlignment(Qt::AlignRight | Qt::AlignTop);
        middle->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        bottom->setAlignment(Qt::AlignRight | Qt::AlignBottom);

        scaleLayout->addWidget(top);
        scaleLayout->addStretch(1);
        scaleLayout->addWidget(middle);
        scaleLayout->addStretch(1);
        scaleLayout->addWidget(bottom);
        bandsLayout->addLayout(scaleLayout, 1, 0);
    }

    const auto addColumn = [&](int column, QSlider* slider, QLabel* valueLabel, const QString& name, const QString& toolTip)
    {
        valueLabel->setAlignment(Qt::AlignHCenter);
        valueLabel->setMinimumWidth(valueLabelWidth);

        QLabel* nameLabel = new QLabel(name);
        nameLabel->setAlignment(Qt::AlignHCenter);

        slider->setToolTip(toolTip);
        slider->setAccessibleName(toolTip);
        nameLabel->setToolTip(toolTip);

        bandsLayout->addWidget(valueLabel, 0, column, Qt::AlignHCenter);
        bandsLayout->addWidget(slider, 1, column, Qt::AlignHCenter);
        bandsLayout->addWidget(nameLabel, 2, column, Qt::AlignHCenter);
    };

    // preamp
    m_sliderPreamp = CreateGainSlider();
    m_labelPreamp = new QLabel;
    addColumn(1, m_sliderPreamp, m_labelPreamp, GetString(StringID::LABEL_PREAMP), GetString(StringID::LABEL_PREAMP));
    connect(m_sliderPreamp, &QSlider::valueChanged, this, [this](int value) { OnSliderChanged(-1, value); });

    {
        QFrame* separator = new QFrame;
        separator->setFrameShape(QFrame::Shape::VLine);
        separator->setFrameShadow(QFrame::Shadow::Sunken);
        bandsLayout->addWidget(separator, 0, 2, 3, 1);
    }

    // bands
    for (int band = 0; band < Dsp::EqBands; ++band)
    {
        const int frequency = BandFrequencies[band];
        const QString name = frequency < 1000 ? QString::number(frequency) : QString::number(frequency / 1000) + QStringLiteral("k");
        const QString toolTip = frequency < 1000 ?
            QString::number(frequency) + QStringLiteral(" ") + GetString(StringID::LABEL_HZ) :
            QString::number(frequency / 1000) + QStringLiteral(" ") + GetString(StringID::LABEL_KHZ);

        m_sliders[band] = CreateGainSlider();
        m_labels[band] = new QLabel;
        addColumn(3 + band, m_sliders[band], m_labels[band], name, toolTip);

        connect(m_sliders[band], &QSlider::valueChanged, this, [this, band](int value) { OnSliderChanged(band, value); });
    }

    QVBoxLayout* equalizerLayout = new QVBoxLayout;
    equalizerLayout->addLayout(headerLayout);
    equalizerLayout->addLayout(bandsLayout);

    QGroupBox* equalizerGroup = new QGroupBox;
    equalizerGroup->setLayout(equalizerLayout);

    //
    // crossfeed and leveler
    //
    m_checkCrossfeed = new QCheckBox(GetString(StringID::LABEL_CROSSFEED));
    m_checkCrossfeed->setToolTip(GetString(StringID::TOOLTIP_CROSSFEED));

    m_comboCrossfeed = new QComboBox;
    m_comboCrossfeed->addItem(GetString(StringID::CROSSFEED_LIGHT));
    m_comboCrossfeed->addItem(GetString(StringID::CROSSFEED_MEDIUM));
    m_comboCrossfeed->addItem(GetString(StringID::CROSSFEED_STRONG));
    m_comboCrossfeed->setAccessibleName(GetString(StringID::LABEL_CROSSFEED));

    QHBoxLayout* crossfeedLayout = new QHBoxLayout;
    crossfeedLayout->addWidget(m_checkCrossfeed);
    crossfeedLayout->addWidget(m_comboCrossfeed);
    crossfeedLayout->addStretch(1);

    m_checkNormalize = new QCheckBox(GetString(StringID::LABEL_NORMALIZE_VOLUME));
    m_checkNormalize->setToolTip(GetString(StringID::TOOLTIP_NORMALIZE_VOLUME));

    QVBoxLayout* effectsLayout = new QVBoxLayout;
    effectsLayout->addLayout(crossfeedLayout);
    effectsLayout->addWidget(m_checkNormalize);

    QGroupBox* effectsGroup = new QGroupBox;
    effectsGroup->setLayout(effectsLayout);

    //
    // footer
    //
    QLabel* hint = new QLabel(GetString(StringID::SOUND_HINT));
    hint->setForegroundRole(QPalette::ColorRole::PlaceholderText);

    QDialogButtonBox* buttonBox = new QDialogButtonBox;
    QPushButton* resetButton = buttonBox->addButton(GetString(StringID::BUTTON_RESET), QDialogButtonBox::ButtonRole::ResetRole);
    QPushButton* closeButton = buttonBox->addButton(GetString(StringID::CLOSE), QDialogButtonBox::ButtonRole::RejectRole);
    closeButton->setDefault(true);

    connect(resetButton, &QPushButton::clicked, this, [this]() { OnReset(); });
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);

    QHBoxLayout* footerLayout = new QHBoxLayout;
    footerLayout->addWidget(hint, 1);
    footerLayout->addWidget(buttonBox);

    QVBoxLayout* mainLayout = new QVBoxLayout(this);
    mainLayout->addWidget(equalizerGroup);
    mainLayout->addWidget(effectsGroup);
    mainLayout->addLayout(footerLayout);
    mainLayout->setSizeConstraint(QLayout::SizeConstraint::SetFixedSize);

    //
    // reactions
    //
    connect(m_checkEqualizer, &QCheckBox::toggled, this, [this](bool)
        {
            if (!m_updatingWidgets)
            {
                UpdateEnabledState();
                ScheduleApply();
            }
        });
    connect(m_comboPreset, QOverload<int>::of(&QComboBox::activated), this, [this](int index) { OnPresetSelected(index); });
    connect(m_checkCrossfeed, &QCheckBox::toggled, this, [this](bool)
        {
            if (!m_updatingWidgets)
            {
                UpdateEnabledState();
                ScheduleApply();
            }
        });
    connect(m_comboCrossfeed, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int)
        {
            if (!m_updatingWidgets)
            {
                ScheduleApply();
            }
        });
    connect(m_checkNormalize, &QCheckBox::toggled, this, [this](bool)
        {
            if (!m_updatingWidgets)
            {
                ScheduleApply();
            }
        });

    LoadToWidgets(AppSettings::LoadSoundSettings(m_config));
}

SoundDlg::~SoundDlg()
{
    // (the child widgets still exist here)
    try
    {
        Flush();
    }
    catch (...)
    {
    }
}

void SoundDlg::done(int result)
{
    Flush();
    QDialog::done(result);
}

QString SoundDlg::GetString(int id) const
{
    return QString::fromStdString(GetLanguageManager(m_config)->GetString(id));
}

QString SoundDlg::FormatGain(int tenthDb) const
{
    if (tenthDb == 0)
    {
        return QStringLiteral("0");
    }
    const QString value = QString::number(static_cast<double>(tenthDb) / 10., 'f', 1);
    return tenthDb > 0 ? QStringLiteral("+") + value : value;
}

void SoundDlg::LoadToWidgets(const Dsp::Settings& settings)
{
    m_updatingWidgets = true;

    m_checkEqualizer->setChecked(settings.eqEnabled);
    m_sliderPreamp->setValue(ToSlider(settings.preampDb));
    m_labelPreamp->setText(FormatGain(m_sliderPreamp->value()));

    for (int band = 0; band < Dsp::EqBands; ++band)
    {
        m_sliders[band]->setValue(ToSlider(settings.eqGainDb[band]));
        m_labels[band]->setText(FormatGain(m_sliders[band]->value()));
    }
    m_checkCrossfeed->setChecked(settings.crossfeedEnabled);
    m_comboCrossfeed->setCurrentIndex(settings.crossfeedLevel < 0 ? 0 : (settings.crossfeedLevel > 2 ? 2 : settings.crossfeedLevel));
    m_checkNormalize->setChecked(settings.levelerEnabled);

    SelectPresetForGains();
    UpdateEnabledState();

    m_updatingWidgets = false;
}

Dsp::Settings SoundDlg::ReadFromWidgets() const
{
    Dsp::Settings settings;

    settings.eqEnabled = m_checkEqualizer->isChecked();
    settings.preampDb = FromSlider(m_sliderPreamp->value());

    for (int band = 0; band < Dsp::EqBands; ++band)
    {
        settings.eqGainDb[band] = FromSlider(m_sliders[band]->value());
    }
    settings.crossfeedEnabled = m_checkCrossfeed->isChecked();
    settings.crossfeedLevel = m_comboCrossfeed->currentIndex() < 0 ? 1 : m_comboCrossfeed->currentIndex();
    settings.levelerEnabled = m_checkNormalize->isChecked();
    return settings;
}

void SoundDlg::OnSliderChanged(int band, int value)
{
    QLabel* label = band < 0 ? m_labelPreamp.data() : m_labels[band].data();

    if (label)
    {
        label->setText(FormatGain(value));
    }
    if (m_updatingWidgets)
    {
        return;
    }
    // changed by hand: remembered as "Custom"
    m_customGainsChanged = true;
    SelectPresetForGains();
    ScheduleApply();
}

void SoundDlg::OnPresetSelected(int index)
{
    const int presetIndex = m_comboPreset->itemData(index).toInt();
    Dsp::Settings settings = ReadFromWidgets();

    if (presetIndex >= 0 && presetIndex < static_cast<int>(AppSettings::GetEqPresets().size()))
    {
        const auto& preset = AppSettings::GetEqPresets()[static_cast<size_t>(presetIndex)];

        settings.preampDb = preset.preampDb;

        for (int band = 0; band < Dsp::EqBands; ++band)
        {
            settings.eqGainDb[band] = preset.gainsDb[band];
        }
    }
    else if (!AppSettings::LoadCustomEq(m_config, settings))
    {
        // nothing set by hand yet: just leave the gains as they are
        SelectPresetForGains();
        return;
    }
    // picking a preset means: use the equalizer
    settings.eqEnabled = true;

    LoadToWidgets(settings);
    ScheduleApply();
}

void SoundDlg::OnReset()
{
    LoadToWidgets(Dsp::Settings{});
    ScheduleApply();
}

void SoundDlg::UpdateEnabledState()
{
    const bool equalizer = m_checkEqualizer->isChecked();

    m_sliderPreamp->setEnabled(equalizer);
    m_labelPreamp->setEnabled(equalizer);

    for (int band = 0; band < Dsp::EqBands; ++band)
    {
        m_sliders[band]->setEnabled(equalizer);
        m_labels[band]->setEnabled(equalizer);
    }
    m_comboCrossfeed->setEnabled(m_checkCrossfeed->isChecked());
}

void SoundDlg::SelectPresetForGains()
{
    const int presetIndex = AppSettings::FindEqPreset(ReadFromWidgets());
    const int comboIndex = m_comboPreset->findData(presetIndex);

    if (comboIndex >= 0 && comboIndex != m_comboPreset->currentIndex())
    {
        // (doesn't emit "activated")
        m_comboPreset->setCurrentIndex(comboIndex);
    }
}

void SoundDlg::ScheduleApply()
{
    m_pendingChange = true;

    // throttled, not debounced: the sound follows a dragged slider
    if (m_applyTimer && !m_applyTimer->isActive())
    {
        m_applyTimer->start();
    }
}

void SoundDlg::Flush()
{
    if (m_applyTimer)
    {
        m_applyTimer->stop();
    }
    Apply();
}

void SoundDlg::Apply()
{
    if (!m_pendingChange)
    {
        return;
    }
    m_pendingChange = false;

    try
    {
        const Dsp::Settings settings = ReadFromWidgets();

        Dsp::SetSettings(settings);
        AppSettings::StoreSoundSettings(m_config, settings);

        if (m_customGainsChanged)
        {
            m_customGainsChanged = false;
            AppSettings::StoreCustomEq(m_config, settings);
        }
    }
    catch (const exception& e)
    {
        spdlog::error("failed to apply the sound settings: {}", e.what());
    }
}
