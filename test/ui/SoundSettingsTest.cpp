#include <gtest/gtest.h>

#include "AppSettings.h"
#include "SoundSettings.h"
#include "UiTestSupport.h"
#include "localization/StringIDs.h"
#include "ui/Controls.h"
#include "ui/Grouped.h"

#include <QPushButton>

#include <memory>

using namespace uitest;

namespace
{
    class SoundSettingsTest
        : public ::testing::Test
    {
    protected:
        void SetUp() override
        {
            config = MakeConfig();
            Dsp::Settings settings;
            AppSettings::StoreSoundSettings(config, settings);
            sound = std::make_unique<SoundSettings>(config, nullptr);
            host = std::make_unique<QWidget>();
            processing = sound->CreateProcessingCard(host.get());
            equalizer = sound->CreateEqualizer(host.get());
            ShowOffscreen(host.get());
        }

        ui::ToggleSwitch* Toggle(QWidget* root, int titleId)
        {
            ui::Row* row = FindRow(root, S(config, titleId));
            return row ? qobject_cast<ui::ToggleSwitch*>(row->Control()) : nullptr;
        }

        SharedPtr<IValueCollection> config;
        std::unique_ptr<SoundSettings> sound;
        std::unique_ptr<QWidget> host;
        ui::Card* processing{ nullptr };
        QWidget* equalizer{ nullptr };
    };
}

TEST_F(SoundSettingsTest, EqualizerOffByDefault)
{
    EXPECT_EQ(sound->Summary(), S(config, StringID::EQ_DISABLED));
}

TEST_F(SoundSettingsTest, SummaryNamesThePreset)
{
    auto* toggle = Toggle(equalizer, StringID::LABEL_EQUALIZER);
    ASSERT_NE(toggle, nullptr);
    toggle->click();

    // all bands at 0: the first preset ("Flat")
    const auto& presets = AppSettings::GetEqPresets();
    ASSERT_FALSE(presets.empty());
    EXPECT_EQ(sound->Summary(), S(config, presets.front().nameId));
}

TEST_F(SoundSettingsTest, ChangesAreStoredOnFlush)
{
    auto* normalize = Toggle(processing, StringID::LABEL_NORMALIZE_VOLUME);
    ASSERT_NE(normalize, nullptr);
    normalize->click();
    sound->Flush();
    EXPECT_TRUE(AppSettings::LoadSoundSettings(config).levelerEnabled);
}

TEST_F(SoundSettingsTest, CrossfeedLevels)
{
    ui::Row* row = FindRow(processing, S(config, StringID::LABEL_CROSSFEED));
    ASSERT_NE(row, nullptr);
    auto* crossfeed = qobject_cast<ui::SegmentedControl*>(row->Control());
    ASSERT_NE(crossfeed, nullptr);
    ASSERT_EQ(crossfeed->Count(), 4);
    EXPECT_EQ(crossfeed->CurrentData().toInt(), -1);

    crossfeed->SetCurrentIndex(2);
    emit crossfeed->Activated(2);
    sound->Flush();
    const Dsp::Settings stored = AppSettings::LoadSoundSettings(config);
    EXPECT_TRUE(stored.crossfeedEnabled);
    EXPECT_EQ(stored.crossfeedLevel, 1);

    crossfeed->SetCurrentIndex(0);
    emit crossfeed->Activated(0);
    sound->Flush();
    EXPECT_FALSE(AppSettings::LoadSoundSettings(config).crossfeedEnabled);
}

TEST_F(SoundSettingsTest, TenBandsAndAPreamp)
{
    int vertical = 0;
    int horizontal = 0;

    for (auto* slider : equalizer->findChildren<ui::Slider*>())
    {
        (slider->orientation() == Qt::Vertical ? vertical : horizontal)++;
    }
    EXPECT_EQ(vertical, Dsp::EqBands);
    EXPECT_EQ(horizontal, 1);
}

TEST_F(SoundSettingsTest, BandMovesToCustom)
{
    auto* toggle = Toggle(equalizer, StringID::LABEL_EQUALIZER);
    ASSERT_NE(toggle, nullptr);
    toggle->click();

    ui::Slider* band = nullptr;

    for (auto* slider : equalizer->findChildren<ui::Slider*>())
    {
        if (slider->orientation() == Qt::Vertical)
        {
            band = slider;
            break;
        }
    }
    ASSERT_NE(band, nullptr);
    band->setValue(band->maximum());
    EXPECT_EQ(sound->Summary(), S(config, StringID::EQ_PRESET_CUSTOM));
    sound->Flush();
    EXPECT_GT(AppSettings::LoadSoundSettings(config).eqGainDb[0], 11.f);
}

TEST_F(SoundSettingsTest, ResetFlattens)
{
    auto* toggle = Toggle(equalizer, StringID::LABEL_EQUALIZER);
    ASSERT_NE(toggle, nullptr);
    toggle->click();

    for (auto* slider : equalizer->findChildren<ui::Slider*>())
    {
        slider->setValue(slider->minimum());
    }
    QPushButton* reset = nullptr;

    for (auto* button : equalizer->findChildren<QPushButton*>())
    {
        if (button->text() == S(config, StringID::BUTTON_RESET))
        {
            reset = button;
        }
    }
    ASSERT_NE(reset, nullptr);
    reset->click();
    sound->Flush();

    const Dsp::Settings stored = AppSettings::LoadSoundSettings(config);

    for (int band = 0; band < Dsp::EqBands; ++band)
    {
        EXPECT_FLOAT_EQ(stored.eqGainDb[band], 0.f) << band;
    }
}

TEST_F(SoundSettingsTest, EverythingExplained)
{
    EXPECT_EQ(processing->findChildren<ui::HelpButton*>().size(), 2);
    EXPECT_EQ(equalizer->findChildren<ui::HelpButton*>().size(), 3);
}

TEST_F(SoundSettingsTest, ReloadShowsTheConfig)
{
    Dsp::Settings settings;
    settings.levelerEnabled = true;
    settings.eqEnabled = true;
    settings.eqGainDb[3] = 6.f;
    AppSettings::StoreSoundSettings(config, settings);

    sound->Reload();
    auto* normalize = Toggle(processing, StringID::LABEL_NORMALIZE_VOLUME);
    ASSERT_NE(normalize, nullptr);
    EXPECT_TRUE(normalize->isChecked());
    EXPECT_EQ(sound->Summary(), S(config, StringID::EQ_PRESET_CUSTOM));
}
