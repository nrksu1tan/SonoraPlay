#include <gtest/gtest.h>

#include "AppSettings.h"
#include "UiTestSupport.h"
#include "definitions.h"

#include <map>
#include <set>
#include <string>

using namespace uitest;
using AppSettings::LatencyPreset;

TEST(AppSettings, PresetsGrowFromMinimalToStable)
{
    const auto minimal = AppSettings::GetPresetValues(LatencyPreset::Minimal);
    const auto balanced = AppSettings::GetPresetValues(LatencyPreset::Balanced);
    const auto stable = AppSettings::GetPresetValues(LatencyPreset::Stable);

    EXPECT_LT(minimal.startFillMs, balanced.startFillMs);
    EXPECT_LT(balanced.startFillMs, stable.startFillMs);
    EXPECT_LT(minimal.deviceBufferMs, balanced.deviceBufferMs);
    EXPECT_LT(balanced.deviceBufferMs, stable.deviceBufferMs);
    EXPECT_LE(minimal.lowLevelRtp, balanced.lowLevelRtp);
    EXPECT_LE(balanced.lowLevelRtp, stable.lowLevelRtp);
}

TEST(AppSettings, PresetsAreInTheSliderRange)
{
    for (const LatencyPreset preset : { LatencyPreset::Minimal, LatencyPreset::Balanced, LatencyPreset::Stable })
    {
        const auto values = AppSettings::GetPresetValues(preset);
        EXPECT_GE(values.startFillMs, MIN_FILL_MS);
        EXPECT_LE(values.startFillMs, MAX_FILL_MS);
    }
}

TEST(AppSettings, LatencyRoundTrip)
{
    auto config = MakeConfig();
    EXPECT_EQ(AppSettings::GetLatencyPreset(config), LatencyPreset::Balanced);

    for (const LatencyPreset preset : { LatencyPreset::Minimal, LatencyPreset::Stable, LatencyPreset::Balanced })
    {
        AppSettings::SetLatencyPreset(config, preset);
        EXPECT_EQ(AppSettings::GetLatencyPreset(config), preset);
        EXPECT_EQ(AppSettings::GetLatencyValues(config).startFillMs, AppSettings::GetPresetValues(preset).startFillMs);
    }
}

TEST(AppSettings, CustomKeepsTheStartBuffer)
{
    auto config = MakeConfig();
    AppSettings::SetLatencyPreset(config, LatencyPreset::Custom, 480);
    EXPECT_EQ(AppSettings::GetLatencyPreset(config), LatencyPreset::Custom);
    EXPECT_EQ(AppSettings::GetLatencyValues(config).startFillMs, 480);
}

TEST(AppSettings, CustomStartBufferIsClamped)
{
    auto config = MakeConfig();
    AppSettings::SetLatencyPreset(config, LatencyPreset::Custom, MAX_FILL_MS * 10);
    EXPECT_LE(AppSettings::GetLatencyValues(config).startFillMs, MAX_FILL_MS);
    AppSettings::SetLatencyPreset(config, LatencyPreset::Custom, -50);
    EXPECT_GE(AppSettings::GetLatencyValues(config).startFillMs, MIN_FILL_MS);
}

TEST(AppSettings, ExclusiveRoundTrip)
{
    auto config = MakeConfig();
    EXPECT_FALSE(AppSettings::IsExclusiveOutput(config));
    AppSettings::SetExclusiveOutput(config, true);
    EXPECT_TRUE(AppSettings::IsExclusiveOutput(config));
    AppSettings::SetExclusiveOutput(config, false);
    EXPECT_FALSE(AppSettings::IsExclusiveOutput(config));
}

TEST(AppSettings, ExclusiveRefusedRoundTrip)
{
    auto config = MakeConfig();
    EXPECT_TRUE(AppSettings::GetExclusiveRefused(config).empty());

    std::map<std::string, std::string> devices;
    devices["{0.0.0.00000000}.{aaaa}"] = "Speakers (Virtual Audio)";
    devices["{0.0.0.00000000}.{bbbb}"] = "A name\twith a tab\nand a line";
    devices["{0.0.0.00000000}.{cccc}"] = "";
    AppSettings::SetExclusiveRefused(config, devices);

    const auto read = AppSettings::GetExclusiveRefused(config);
    ASSERT_EQ(read.size(), 3u);
    EXPECT_EQ(read.at("{0.0.0.00000000}.{aaaa}"), "Speakers (Virtual Audio)");
    EXPECT_EQ(read.at("{0.0.0.00000000}.{bbbb}"), "A name with a tab and a line");
    EXPECT_EQ(read.at("{0.0.0.00000000}.{cccc}"), "{0.0.0.00000000}.{cccc}");

    AppSettings::SetExclusiveRefused(config, {});
    EXPECT_TRUE(AppSettings::GetExclusiveRefused(config).empty());
}

TEST(AppSettings, SoundSettingsRoundTrip)
{
    auto config = MakeConfig();
    Dsp::Settings settings;
    settings.eqEnabled = true;
    settings.preampDb = -4.5f;
    settings.crossfeedEnabled = true;
    settings.crossfeedLevel = 2;
    settings.levelerEnabled = true;

    for (int band = 0; band < Dsp::EqBands; ++band)
    {
        settings.eqGainDb[band] = -6.f + band;
    }
    AppSettings::StoreSoundSettings(config, settings);
    const Dsp::Settings loaded = AppSettings::LoadSoundSettings(config);

    EXPECT_EQ(loaded.eqEnabled, settings.eqEnabled);
    EXPECT_FLOAT_EQ(loaded.preampDb, settings.preampDb);
    EXPECT_EQ(loaded.crossfeedEnabled, settings.crossfeedEnabled);
    EXPECT_EQ(loaded.crossfeedLevel, settings.crossfeedLevel);
    EXPECT_EQ(loaded.levelerEnabled, settings.levelerEnabled);

    for (int band = 0; band < Dsp::EqBands; ++band)
    {
        EXPECT_FLOAT_EQ(loaded.eqGainDb[band], settings.eqGainDb[band]) << band;
    }
}

TEST(AppSettings, SoundSettingsOutOfRangeAreClamped)
{
    auto config = MakeConfig();
    Dsp::Settings settings;
    settings.preampDb = 99.f;
    settings.crossfeedLevel = 17;
    settings.eqGainDb[0] = -400.f;
    AppSettings::StoreSoundSettings(config, settings);
    const Dsp::Settings loaded = AppSettings::LoadSoundSettings(config);

    EXPECT_LE(loaded.preampDb, 12.f);
    EXPECT_GE(loaded.eqGainDb[0], -12.f);
    EXPECT_GE(loaded.crossfeedLevel, 0);
    EXPECT_LE(loaded.crossfeedLevel, 2);
}

TEST(AppSettings, EqPresetsAreSane)
{
    const auto& presets = AppSettings::GetEqPresets();
    ASSERT_GE(presets.size(), 4u);
    std::set<int> names;

    for (const auto& preset : presets)
    {
        EXPECT_TRUE(names.insert(preset.nameId).second) << "twice: " << preset.nameId;
        EXPECT_GE(preset.preampDb, -12.f);
        EXPECT_LE(preset.preampDb, 0.f);

        float highest = 0.f;

        for (const float gain : preset.gainsDb)
        {
            EXPECT_GE(gain, -12.f);
            EXPECT_LE(gain, 12.f);
            highest = std::max(highest, gain);
        }
        // the preamp keeps a raised band from clipping
        EXPECT_LE(preset.preampDb + highest, 3.f) << preset.nameId;
    }
}

TEST(AppSettings, FindEqPreset)
{
    const auto& presets = AppSettings::GetEqPresets();

    for (size_t i = 0; i < presets.size(); ++i)
    {
        Dsp::Settings settings;
        settings.eqEnabled = true;
        settings.preampDb = presets[i].preampDb;
        std::copy(presets[i].gainsDb.begin(), presets[i].gainsDb.end(), std::begin(settings.eqGainDb));
        EXPECT_EQ(AppSettings::FindEqPreset(settings), static_cast<int>(i));
    }
    Dsp::Settings custom;
    custom.eqEnabled = true;
    custom.eqGainDb[4] = 7.f;
    EXPECT_EQ(AppSettings::FindEqPreset(custom), -1);
}

TEST(AppSettings, LanguagesAreUnique)
{
    std::set<std::string> codes;
    bool russian = false;

    for (const auto& language : AppSettings::GetLanguages())
    {
        EXPECT_TRUE(codes.insert(language.code).second) << language.code;
        EXPECT_NE(std::string(language.nativeName), std::string());
        russian = russian || std::string(language.code).rfind("ru", 0) == 0;
    }
    EXPECT_TRUE(russian);
}

TEST(AppSettings, AutostartNamesDependOnTheConfig)
{
    EXPECT_NE(AppSettings::GetAutostartName(""), AppSettings::GetAutostartName("test"));
    EXPECT_FALSE(AppSettings::GetAutostartName("").empty());
}
