#include "SoundSettings.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

#include <spdlog/spdlog.h>

#include "AppSettings.h"
#include "localization/StringIDs.h"
#include "ui/Controls.h"
#include "ui/Grouped.h"
#include "ui/Theme.h"

using namespace std;

namespace
{
    // the sliders work in tenths of a dB
    constexpr int SliderRange = 120;            // +-12 dB
    constexpr int SliderStep = 5;               // 0.5 dB
    constexpr int ApplyIntervalMs = 50;         // at most 20 updates per second while dragging
    constexpr int BandSliderHeight = 150;
    constexpr int ColumnWidth = 44;
    constexpr int CurveHeight = 96;
    constexpr double CurveRangeDb = 15.;        // (neighbouring bands add up to more than 12 dB)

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

    void SetSecondary(QLabel* label)
    {
        if (!ui::Theme::Instance().IsHighContrast())
        {
            QPalette p = label->palette();
            p.setColor(QPalette::Active, QPalette::WindowText, ui::Palette().textSecondary);
            p.setColor(QPalette::Inactive, QPalette::WindowText, ui::Palette().textSecondary);
            p.setColor(QPalette::Disabled, QPalette::WindowText, ui::Palette().textTertiary);
            label->setPalette(p);
        }
    }

    QLabel* SmallLabel(const QString& text = {})
    {
        auto* label = new QLabel(text);
        QFont font = ui::Theme::Font(ui::TextStyle::Footnote);
        font.setFeature(QFont::Tag("tnum"), 1);
        label->setFont(font);
        label->setAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
        SetSecondary(label);
        return label;
    }

    // The response of the equalizer above its sliders: what the bands do together, computed with the filters which play.
    // Its frequency axis is the one of the sliders below (a band's center is above its slider).
    class EqCurve
        : public QWidget
    {
    public:
        explicit EqCurve(QWidget* parent = nullptr)
            : QWidget(parent)
        {
            setObjectName(QStringLiteral("eqCurve"));
            setFixedHeight(CurveHeight);
            setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        }

        void SetSettings(const Dsp::Settings& settings)
        {
            m_settings = settings;
            update();
        }

        // the frequency at a position, the position of a gain (for the painting, and for the tests)
        double FrequencyAt(double x) const
        {
            const double octave = (std::max)(1.0, (width() - ColumnWidth) / static_cast<double>(Dsp::EqBands - 1));
            return 31.25 * std::pow(2.0, (x - ColumnWidth / 2.0) / octave);
        }

        double YOf(double db) const
        {
            const double half = height() / 2.0;
            return half - (std::max)(-CurveRangeDb, (std::min)(CurveRangeDb, db)) * (half - 2.0) / CurveRangeDb;
        }

    protected:
        void paintEvent(QPaintEvent*) override
        {
            QPainter painter(this);
            painter.setRenderHint(QPainter::Antialiasing);

            const bool highContrast = ui::Theme::Instance().IsHighContrast();
            const ui::Colors& colors = ui::Palette();
            const bool enabled = isEnabled();
            const QColor grid = highContrast ? palette().color(QPalette::WindowText) : colors.separator;
            const QColor text = highContrast ? palette().color(QPalette::WindowText) : colors.textTertiary;
            const QColor line = !enabled ? (highContrast ? palette().color(QPalette::Disabled, QPalette::WindowText) : colors.textTertiary) :
                (highContrast ? palette().color(QPalette::Highlight) : colors.accent);
            const double w = width();

            // the grid: 0 dB, and every 6 dB
            QFont font = ui::Theme::Font(ui::TextStyle::Footnote);
            font.setPixelSize(10);
            painter.setFont(font);

            for (const int db : { -12, -6, 0, 6, 12 })
            {
                const double y = std::round(YOf(db)) + 0.5;
                QColor color = grid;

                if (db != 0 && !highContrast)
                {
                    color.setAlphaF(color.alphaF() * 0.55f);
                }
                painter.setPen(QPen(color, 1));
                painter.drawLine(QPointF(0, y), QPointF(w, y));
            }
            painter.setPen(text);
            painter.drawText(QRectF(0, YOf(12) + 1, 30, 12), Qt::AlignLeft | Qt::AlignTop, QStringLiteral("+12"));
            painter.drawText(QRectF(0, YOf(-12) - 13, 30, 12), Qt::AlignLeft | Qt::AlignBottom, QStringLiteral("\u221212"));

            // the curve, a point every 2 px
            const int count = (std::max)(2, static_cast<int>(w / 2) + 1);
            std::vector<double> frequencies(static_cast<size_t>(count));
            std::vector<double> response(static_cast<size_t>(count));

            for (int i = 0; i < count; ++i)
            {
                const double x = i * (w - 1) / (count - 1);
                frequencies[static_cast<size_t>(i)] = (std::max)(10.0, (std::min)(20000.0, FrequencyAt(x)));
            }
            Dsp::EqResponse(m_settings, frequencies.data(), response.data(), response.size());

            QPainterPath path;

            for (int i = 0; i < count; ++i)
            {
                const QPointF point(i * (w - 1) / (count - 1), YOf(response[static_cast<size_t>(i)]));

                if (i == 0)
                {
                    path.moveTo(point);
                }
                else
                {
                    path.lineTo(point);
                }
            }
            if (enabled && !highContrast)
            {
                // filled towards 0 dB: raised and lowered ranges at a glance
                QPainterPath area = path;
                area.lineTo(w - 1, YOf(0));
                area.lineTo(0, YOf(0));
                area.closeSubpath();

                QColor fill = colors.accent;
                fill.setAlphaF(0.16f);
                painter.fillPath(area, fill);
            }
            painter.setPen(QPen(line, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.setBrush(Qt::NoBrush);
            painter.drawPath(path);
        }

    private:
        Dsp::Settings m_settings;
    };
}

SoundSettings::SoundSettings(const SharedPtr<IValueCollection>& config, QObject* parent)
    : QObject(parent)
    , m_config{ config }
    , m_settings{ AppSettings::LoadSoundSettings(config) }
{
    m_applyTimer = new QTimer(this);
    m_applyTimer->setSingleShot(true);
    m_applyTimer->setInterval(ApplyIntervalMs);
    connect(m_applyTimer, &QTimer::timeout, this, [this]() { Apply(); });
}

SoundSettings::~SoundSettings()
{
    try
    {
        Flush();
    }
    catch (...)
    {
    }
}

QString SoundSettings::GetString(int id) const
{
    return QString::fromStdString(GetLanguageManager(m_config)->GetString(id));
}

// "+5", "−2.5", "0"
QString SoundSettings::FormatGain(int tenthDb)
{
    if (tenthDb == 0)
    {
        return QStringLiteral("0");
    }
    const int magnitude = std::abs(tenthDb);
    const QString value = magnitude % 10 == 0 ? QString::number(magnitude / 10) : QString::number(magnitude / 10., 'f', 1);
    return (tenthDb > 0 ? QStringLiteral("+") : QStringLiteral("−")) + value;
}

ui::Card* SoundSettings::CreateProcessingCard(QWidget* parent)
{
    auto* card = new ui::Card(parent);

    m_checkNormalize = new ui::ToggleSwitch;
    auto* normalizeRow = new ui::Row(GetString(StringID::LABEL_NORMALIZE_VOLUME), m_checkNormalize, GetString(StringID::TOOLTIP_NORMALIZE_VOLUME));
    normalizeRow->SetHelp(GetString(StringID::HELP_NORMALIZE));
    card->AddRow(normalizeRow);

    // crossfeed: off or one of the levels
    m_crossfeed = new ui::SegmentedControl;
    m_crossfeed->AddItem(GetString(StringID::CROSSFEED_OFF), -1);
    m_crossfeed->AddItem(GetString(StringID::CROSSFEED_LIGHT), 0);
    m_crossfeed->AddItem(GetString(StringID::CROSSFEED_MEDIUM), 1);
    m_crossfeed->AddItem(GetString(StringID::CROSSFEED_STRONG), 2);
    m_crossfeed->SetGroupName(GetString(StringID::LABEL_CROSSFEED));
    auto* crossfeedRow = new ui::Row(GetString(StringID::LABEL_CROSSFEED), m_crossfeed,
        GetString(StringID::TOOLTIP_CROSSFEED).replace(QLatin1Char('\n'), QLatin1Char(' ')));
    crossfeedRow->SetHelp(GetString(StringID::HELP_CROSSFEED));
    card->AddRow(crossfeedRow);

    connect(m_checkNormalize, &QAbstractButton::toggled, this, [this](bool)
        {
            if (!m_updatingWidgets)
            {
                ScheduleApply();
            }
        });
    connect(m_crossfeed, &ui::ChoiceGroup::Activated, this, [this](int)
        {
            if (!m_updatingWidgets)
            {
                ScheduleApply();
            }
        });
    LoadToWidgets(m_settings);
    return card;
}

QWidget* SoundSettings::CreateEqualizer(QWidget* parent)
{
    auto* card = new ui::Card(parent);

    // on/off
    m_checkEqualizer = new ui::ToggleSwitch;
    auto* equalizerRow = new ui::Row(GetString(StringID::LABEL_EQUALIZER), m_checkEqualizer, GetString(StringID::SUBTITLE_EQUALIZER));
    equalizerRow->SetHelp(GetString(StringID::HELP_EQUALIZER));
    card->AddRow(equalizerRow);

    // the preset and "Reset"
    {
        m_presetRow = new QWidget;
        auto* layout = new QHBoxLayout(m_presetRow);
        layout->setContentsMargins(16, 12, 16, 12);
        layout->setSpacing(12);

        auto* label = new QLabel(GetString(StringID::LABEL_EQ_PRESET));
        layout->addWidget(label);
        layout->addWidget(new ui::HelpButton(label->text(), GetString(StringID::HELP_EQ_PRESET)));

        m_presets = new ui::ComboBox;
        const auto& presets = AppSettings::GetEqPresets();

        for (size_t i = 0; i < presets.size(); ++i)
        {
            m_presets->addItem(GetString(presets[i].nameId), static_cast<int>(i));
        }
        m_presets->addItem(GetString(StringID::EQ_PRESET_CUSTOM), -1);
        m_presets->setMinimumWidth(240);
        m_presets->setAccessibleName(GetString(StringID::LABEL_EQ_PRESET));
        label->setBuddy(m_presets);
        layout->addWidget(m_presets);
        layout->addStretch(1);

        auto* reset = new QPushButton(GetString(StringID::BUTTON_RESET));
        reset->setAutoDefault(false);
        layout->addWidget(reset);
        connect(reset, &QPushButton::clicked, this, [this]() { OnReset(); });

        card->AddRow(m_presetRow);
    }

    // the bands: the gain above, the frequency below each slider
    {
        m_bandsPanel = new QWidget;
        auto* panelLayout = new QVBoxLayout(m_bandsPanel);
        panelLayout->setContentsMargins(20, 14, 20, 12);
        panelLayout->setSpacing(10);

        m_curve = new EqCurve;
        panelLayout->addWidget(m_curve);

        auto* layout = new QHBoxLayout;
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);
        panelLayout->addLayout(layout);

        for (int band = 0; band < Dsp::EqBands; ++band)
        {
            const int frequency = BandFrequencies[band];
            const QString kilo = GetString(StringID::LABEL_KHZ).left(1);
            const QString name = frequency < 1000 ? QString::number(frequency) : QString::number(frequency / 1000) + kilo;
            const QString toolTip = frequency < 1000 ?
                QString::number(frequency) + QStringLiteral(" ") + GetString(StringID::LABEL_HZ) :
                QString::number(frequency / 1000) + QStringLiteral(" ") + GetString(StringID::LABEL_KHZ);

            auto* column = new QVBoxLayout;
            column->setSpacing(6);

            m_labels[band] = SmallLabel();
            m_labels[band]->setFixedWidth(ColumnWidth);
            column->addWidget(m_labels[band], 0, Qt::AlignHCenter);

            auto* slider = new ui::Slider(Qt::Vertical);
            slider->SetBipolar(true);
            slider->setRange(-SliderRange, SliderRange);
            slider->setSingleStep(SliderStep);
            slider->setPageStep(SliderStep * 6);
            slider->setFixedSize(ColumnWidth - 12, BandSliderHeight);
            slider->setToolTip(toolTip);
            slider->setAccessibleName(toolTip);
            m_sliders[band] = slider;
            column->addWidget(slider, 0, Qt::AlignHCenter);

            QLabel* nameLabel = SmallLabel(name);
            nameLabel->setToolTip(toolTip);
            column->addWidget(nameLabel, 0, Qt::AlignHCenter);

            layout->addLayout(column);

            if (band + 1 < Dsp::EqBands)
            {
                layout->addStretch(1);
            }
            connect(slider, &QSlider::valueChanged, this, [this, band](int value) { OnSliderChanged(band, value); });
        }
        card->AddRow(m_bandsPanel);
    }

    // the preamp
    {
        auto* box = new QWidget;
        auto* layout = new QHBoxLayout(box);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(14);

        m_sliderPreamp = new ui::Slider(Qt::Horizontal);
        m_sliderPreamp->SetBipolar(true);
        m_sliderPreamp->setRange(-SliderRange, SliderRange);
        m_sliderPreamp->setSingleStep(SliderStep);
        m_sliderPreamp->setPageStep(SliderStep * 6);
        m_sliderPreamp->setFixedWidth(200);
        layout->addWidget(m_sliderPreamp);

        m_labelPreamp = new QLabel;
        QFont font = m_labelPreamp->font();
        font.setFeature(QFont::Tag("tnum"), 1);
        m_labelPreamp->setFont(font);
        m_labelPreamp->setFixedWidth(64);
        m_labelPreamp->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        layout->addWidget(m_labelPreamp);

        auto* row = new ui::Row(GetString(StringID::LABEL_PREAMP), box, GetString(StringID::SUBTITLE_PREAMP));
        row->SetHelp(GetString(StringID::HELP_PREAMP));
        m_sliderPreamp->setAccessibleName(GetString(StringID::LABEL_PREAMP));
        m_preampRow = row;
        card->AddRow(row);

        connect(m_sliderPreamp, &QSlider::valueChanged, this, [this](int value) { OnSliderChanged(-1, value); });
    }

    connect(m_checkEqualizer, &QAbstractButton::toggled, this, [this](bool)
        {
            if (!m_updatingWidgets)
            {
                UpdateEnabledState();
                UpdateResponse();
                ScheduleApply();
            }
        });
    connect(m_presets, qOverload<int>(&QComboBox::activated), this, [this](int index) { OnPresetSelected(index); });

    LoadToWidgets(m_settings);
    return card;
}

QString SoundSettings::Summary() const
{
    const Dsp::Settings settings = ReadFromWidgets();

    if (!settings.eqEnabled)
    {
        return GetString(StringID::EQ_DISABLED);
    }
    const int preset = AppSettings::FindEqPreset(settings);
    const auto& presets = AppSettings::GetEqPresets();
    return preset >= 0 && preset < static_cast<int>(presets.size()) ?
        GetString(presets[static_cast<size_t>(preset)].nameId) : GetString(StringID::EQ_PRESET_CUSTOM);
}

void SoundSettings::LoadToWidgets(const Dsp::Settings& settings)
{
    m_settings = settings;
    m_updatingWidgets = true;

    if (m_checkEqualizer)
    {
        m_checkEqualizer->setChecked(settings.eqEnabled);
    }
    if (m_sliderPreamp)
    {
        m_sliderPreamp->setValue(ToSlider(settings.preampDb));
        m_labelPreamp->setText(FormatGain(m_sliderPreamp->value()) + QStringLiteral(" ") + GetString(StringID::LABEL_DB));
    }
    for (int band = 0; band < Dsp::EqBands; ++band)
    {
        if (m_sliders[band])
        {
            m_sliders[band]->setValue(ToSlider(settings.eqGainDb[band]));
            m_labels[band]->setText(FormatGain(m_sliders[band]->value()));
        }
    }
    if (m_crossfeed)
    {
        const int level = settings.crossfeedLevel < 0 ? 0 : (settings.crossfeedLevel > 2 ? 2 : settings.crossfeedLevel);
        m_crossfeed->SetCurrentIndex(m_crossfeed->FindData(settings.crossfeedEnabled ? level : -1));
    }
    if (m_checkNormalize)
    {
        m_checkNormalize->setChecked(settings.levelerEnabled);
    }
    SelectPresetForGains();
    UpdateEnabledState();
    UpdateResponse();

    m_updatingWidgets = false;
}

Dsp::Settings SoundSettings::ReadFromWidgets() const
{
    Dsp::Settings settings = m_settings;

    if (m_checkEqualizer)
    {
        settings.eqEnabled = m_checkEqualizer->isChecked();
    }
    if (m_sliderPreamp)
    {
        settings.preampDb = FromSlider(m_sliderPreamp->value());
    }
    for (int band = 0; band < Dsp::EqBands; ++band)
    {
        if (m_sliders[band])
        {
            settings.eqGainDb[band] = FromSlider(m_sliders[band]->value());
        }
    }
    if (m_crossfeed)
    {
        const int level = m_crossfeed->CurrentData().toInt();
        settings.crossfeedEnabled = level >= 0;

        if (level >= 0)
        {
            settings.crossfeedLevel = level;
        }
    }
    if (m_checkNormalize)
    {
        settings.levelerEnabled = m_checkNormalize->isChecked();
    }
    return settings;
}

void SoundSettings::OnSliderChanged(int band, int value)
{
    QLabel* label = band < 0 ? m_labelPreamp.data() : m_labels[band].data();

    if (label)
    {
        label->setText(band < 0 ? FormatGain(value) + QStringLiteral(" ") + GetString(StringID::LABEL_DB) : FormatGain(value));
    }
    if (m_updatingWidgets)
    {
        return;
    }
    UpdateResponse();

    // changed by hand: remembered as "Custom"
    m_customGainsChanged = true;
    SelectPresetForGains();
    ScheduleApply();
}

void SoundSettings::OnPresetSelected(int index)
{
    const int presetIndex = m_presets->itemData(index).toInt();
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

void SoundSettings::OnReset()
{
    // the equalizer flat, its state and the effects as they are
    Dsp::Settings settings = ReadFromWidgets();
    const Dsp::Settings flat{};

    settings.preampDb = flat.preampDb;

    for (int band = 0; band < Dsp::EqBands; ++band)
    {
        settings.eqGainDb[band] = flat.eqGainDb[band];
    }
    LoadToWidgets(settings);
    ScheduleApply();
}

void SoundSettings::UpdateEnabledState()
{
    const bool equalizer = !m_checkEqualizer || m_checkEqualizer->isChecked();

    for (QWidget* part : { m_presetRow.data(), m_bandsPanel.data(), m_preampRow.data() })
    {
        if (part)
        {
            part->setEnabled(equalizer);
        }
    }
}

void SoundSettings::UpdateResponse()
{
    const Dsp::Settings settings = ReadFromWidgets();

    if (m_curve)
    {
        static_cast<EqCurve*>(m_curve.data())->SetSettings(settings);
    }
    if (auto* row = qobject_cast<ui::Row*>(m_preampRow.data()))
    {
        // how far the level is lowered on top of the preamp (which is told as long as the equalizer is on)
        const double automatic = static_cast<double>(settings.preampDb) - Dsp::EqResponse(settings, nullptr, nullptr, 0);

        row->SetSubtitle(settings.eqEnabled && automatic >= 0.05 ?
            GetString(StringID::SUBTITLE_PREAMP_AUTO).arg(QString::number(automatic, 'f', 1)) : GetString(StringID::SUBTITLE_PREAMP));
    }
}

void SoundSettings::SelectPresetForGains()
{
    if (!m_presets)
    {
        return;
    }
    const int presetIndex = AppSettings::FindEqPreset(ReadFromWidgets());
    const int itemIndex = m_presets->findData(presetIndex);

    if (itemIndex >= 0 && itemIndex != m_presets->currentIndex())
    {
        const QSignalBlocker blocker(m_presets);
        m_presets->setCurrentIndex(itemIndex);
    }
}

void SoundSettings::ScheduleApply()
{
    m_pendingChange = true;

    // throttled, not debounced: the sound follows a dragged slider
    if (m_applyTimer && !m_applyTimer->isActive())
    {
        m_applyTimer->start();
    }
}

void SoundSettings::Reload()
{
    Flush();
    LoadToWidgets(AppSettings::LoadSoundSettings(m_config));
    emit Changed();
}

void SoundSettings::Flush()
{
    if (m_applyTimer)
    {
        m_applyTimer->stop();
    }
    Apply();
}

void SoundSettings::Apply()
{
    if (!m_pendingChange)
    {
        return;
    }
    m_pendingChange = false;

    try
    {
        const Dsp::Settings settings = ReadFromWidgets();
        m_settings = settings;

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
    emit Changed();
}
