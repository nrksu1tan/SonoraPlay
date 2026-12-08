#include "AppSettings.h"

#include <algorithm>
#include <cmath>
#include <set>

#include <QFileInfo>
#include <QString>
#include <QStringList>
#include <spdlog/spdlog.h>

#include "AppInfo.h"
#include "definitions.h"
#include "audio/PlaySound.h"
#include "localization/StringIDs.h"

using namespace std;
using namespace string_literals;

namespace AppSettings
{
    namespace
    {
        //
        // AirPlay 1 audio packets carry 352 frames at 44.1 kHz, i.e. ~8 ms of audio each.
        //
        // HairTunes keeps LowLevelRTP packets in its RTP queue (the window in which lost packets are
        // requested again and late ones are put back in order) and decodes every further packet right
        // away into the output pipe, which starts playing once it holds StartFill ms. The sound card adds
        // its own buffer (OutputBufferMs). The latency is about LowLevelRTP * 8 ms + StartFill + OutputBufferMs:
        //
        //   minimal:  ~130 ms + 100 ms + 10 ms = ~0.25 s
        //   balanced: ~190 ms + 250 ms + 20 ms = ~0.45 s
        //   stable:   ~510 ms + 700 ms + 40 ms = ~1.25 s
        //
        // LevelOffsetRTP is no longer a batch size; it is kept for older configs.
        // AirPlay 2 uses StartFill only (realtime streams: audio queued before the start, at least 100 ms).
        //
        constexpr LatencyValues PresetMinimal{ 100, 16, 8, 10 };
        constexpr LatencyValues PresetBalanced{ 250, 24, 12, 20 };
        constexpr LatencyValues PresetStable{ 700, 64, 32, 40 };

        // limits of custom values
        constexpr int MinLowLevelRtp = 16;
        constexpr int MaxLowLevelRtp = 1024;
        constexpr int MinLevelOffsetRtp = 8;
        constexpr int MaxLevelOffsetRtp = 1024;
        constexpr int MinDeviceBufferMs = 3;
        constexpr int MaxDeviceBufferMs = 500;

        constexpr float MinGainDb = -12.f;
        constexpr float MaxGainDb = 12.f;

        // config keys
        const char* const KeyLatencyPreset = "LatencyPreset";
        const char* const KeyStartFill = "StartFill";
        const char* const KeyLowLevelRtp = "LowLevelRTP";
        const char* const KeyLevelOffsetRtp = "LevelOffsetRTP";
        const char* const KeyOutputBufferMs = "OutputBufferMs";
        const char* const KeyOutputExclusive = "OutputExclusive";
        const char* const KeyOutputExclusiveRefused = "OutputExclusiveRefused";

        const char* const KeyEqEnabled = "EqEnabled";
        const char* const KeyEqGains = "EqGains";
        const char* const KeyEqPreamp = "EqPreamp";
        const char* const KeyEqCustomGains = "EqCustomGains";
        const char* const KeyEqCustomPreamp = "EqCustomPreamp";
        const char* const KeyCrossfeedEnabled = "CrossfeedEnabled";
        const char* const KeyCrossfeedLevel = "CrossfeedLevel";
        const char* const KeyNormalizeVolume = "NormalizeVolume";

        optional<LatencyPreset> ParsePreset(const string& value) noexcept
        {
            if (value == "minimal")
            {
                return LatencyPreset::Minimal;
            }
            if (value == "balanced")
            {
                return LatencyPreset::Balanced;
            }
            if (value == "stable")
            {
                return LatencyPreset::Stable;
            }
            if (value == "custom")
            {
                return LatencyPreset::Custom;
            }
            return {};
        }

        string ToConfigString(LatencyPreset preset)
        {
            switch (preset)
            {
            case LatencyPreset::Minimal:
                return "minimal"s;
            case LatencyPreset::Stable:
                return "stable"s;
            case LatencyPreset::Custom:
                return "custom"s;
            case LatencyPreset::Balanced:
            default:
                return "balanced"s;
            }
        }

        // the config is written by hand sometimes: never let a strange value throw
        optional<int> TryGetInt(const SharedPtr<IValueCollection>& config, const char* key) noexcept
        {
            try
            {
                return VariantValue::Key(key).TryGet<int>(config);
            }
            catch (...)
            {
            }
            return {};
        }

        optional<bool> TryGetBool(const SharedPtr<IValueCollection>& config, const char* key) noexcept
        {
            try
            {
                return VariantValue::Key(key).TryGet<bool>(config);
            }
            catch (...)
            {
            }
            return {};
        }

        optional<double> TryGetDouble(const SharedPtr<IValueCollection>& config, const char* key) noexcept
        {
            try
            {
                return VariantValue::Key(key).TryGet<double>(config);
            }
            catch (...)
            {
            }
            return {};
        }

        optional<string> TryGetString(const SharedPtr<IValueCollection>& config, const char* key) noexcept
        {
            try
            {
                return VariantValue::Key(key).TryGet<string>(config);
            }
            catch (...)
            {
            }
            return {};
        }

        void WriteLatencyValues(const SharedPtr<IValueCollection>& config, const LatencyValues& values)
        {
            VariantValue::Key(KeyStartFill).Set(config, values.startFillMs);
            VariantValue::Key(KeyLowLevelRtp).Set(config, values.lowLevelRtp);
            VariantValue::Key(KeyLevelOffsetRtp).Set(config, values.levelOffsetRtp);
            VariantValue::Key(KeyOutputBufferMs).Set(config, values.deviceBufferMs);
        }

        float ClampGain(double value) noexcept
        {
            if (!std::isfinite(value))
            {
                return 0.f;
            }
            return std::clamp(static_cast<float>(value), MinGainDb, MaxGainDb);
        }

        // "g0,g1,...,g9" in dB ('.' as decimal point, whatever the locale)
        bool ParseGains(const string& text, float (&gains)[Dsp::EqBands])
        {
            const QStringList parts = QString::fromStdString(text).split(QLatin1Char(','));

            if (parts.size() != Dsp::EqBands)
            {
                return false;
            }
            float parsed[Dsp::EqBands]{};

            for (int i = 0; i < Dsp::EqBands; ++i)
            {
                bool ok = false;
                const double value = parts[i].trimmed().toDouble(&ok);

                if (!ok)
                {
                    return false;
                }
                parsed[i] = ClampGain(value);
            }
            std::copy(std::begin(parsed), std::end(parsed), std::begin(gains));
            return true;
        }

        string FormatGains(const float (&gains)[Dsp::EqBands])
        {
            QStringList parts;

            for (const float gain : gains)
            {
                parts << QString::number(static_cast<double>(ClampGain(gain)), 'f', 1);
            }
            return parts.join(QLatin1Char(',')).toStdString();
        }

        constexpr const wchar_t* AutostartKeyPath = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

        wstring Widen(const string& text)
        {
            return QString::fromStdString(text).toStdWString();
        }

        bool GetAutostartCommand(const wstring& name, wstring& command) noexcept
        {
            try
            {
                constexpr DWORD flags = RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND;
                DWORD size = 0;

                if (::RegGetValueW(HKEY_CURRENT_USER, AutostartKeyPath, name.c_str(), flags, nullptr, nullptr, &size) != ERROR_SUCCESS ||
                    size < sizeof(wchar_t))
                {
                    return false;
                }
                wstring value(size / sizeof(wchar_t) + 1, L'\0');
                size = static_cast<DWORD>(value.size() * sizeof(wchar_t));

                if (::RegGetValueW(HKEY_CURRENT_USER, AutostartKeyPath, name.c_str(), flags, nullptr, value.data(), &size) != ERROR_SUCCESS)
                {
                    return false;
                }
                value.resize(wcsnlen(value.c_str(), value.size()));
                command = std::move(value);
                return true;
            }
            catch (...)
            {
            }
            return false;
        }

        // the path of the exe in a command line: "C:\path\app.exe" --switch
        wstring GetExePath(const wstring& commandLine)
        {
            if (commandLine.empty())
            {
                return {};
            }
            if (commandLine.front() == L'"')
            {
                const auto end = commandLine.find(L'"', 1);
                return end == wstring::npos ? wstring{} : commandLine.substr(1, end - 1);
            }
            return commandLine.substr(0, commandLine.find(L' '));
        }
    }

    LatencyValues GetPresetValues(LatencyPreset preset) noexcept
    {
        switch (preset)
        {
        case LatencyPreset::Minimal:
            return PresetMinimal;
        case LatencyPreset::Stable:
            return PresetStable;
        case LatencyPreset::Balanced:
        case LatencyPreset::Custom:
        default:
            return PresetBalanced;
        }
    }

    LatencyPreset GetLatencyPreset(const SharedPtr<IValueCollection>& config)
    {
        return ParsePreset(TryGetString(config, KeyLatencyPreset).value_or(string{})).value_or(LatencyPreset::Balanced);
    }

    int GetLatencyPresetNameId(LatencyPreset preset) noexcept
    {
        switch (preset)
        {
        case LatencyPreset::Minimal:
            return StringID::LATENCY_MINIMAL;
        case LatencyPreset::Stable:
            return StringID::LATENCY_STABLE;
        case LatencyPreset::Custom:
            return StringID::LATENCY_CUSTOM;
        case LatencyPreset::Balanced:
        default:
            return StringID::LATENCY_BALANCED;
        }
    }

    LatencyValues GetLatencyValues(const SharedPtr<IValueCollection>& config)
    {
        LatencyValues values = PresetBalanced;

        values.startFillMs = TryGetInt(config, KeyStartFill).value_or(values.startFillMs);
        values.lowLevelRtp = TryGetInt(config, KeyLowLevelRtp).value_or(values.lowLevelRtp);
        values.levelOffsetRtp = TryGetInt(config, KeyLevelOffsetRtp).value_or(values.levelOffsetRtp);
        values.deviceBufferMs = TryGetInt(config, KeyOutputBufferMs).value_or(values.deviceBufferMs);
        return values;
    }

    void InitializePlaybackConfig(const SharedPtr<IValueCollection>& config)
    {
        auto preset = ParsePreset(TryGetString(config, KeyLatencyPreset).value_or(string{}));

        if (!preset.has_value())
        {
            // first start, or a config of ShairportQt / an older version:
            // keep a buffering the user has changed, use the preset otherwise
            const auto startFill = TryGetInt(config, KeyStartFill);
            const auto lowLevel = TryGetInt(config, KeyLowLevelRtp);
            const auto levelOffset = TryGetInt(config, KeyLevelOffsetRtp);

            const bool formerDefaults =
                (!startFill.has_value() || startFill.value() == START_FILL_MS) &&
                (!lowLevel.has_value() || lowLevel.value() == LOW_LEVEL_RTP_QUEUE) &&
                (!levelOffset.has_value() || levelOffset.value() == MIN_RTP_LEVEL_OFFSET);

            preset = formerDefaults ? LatencyPreset::Balanced : LatencyPreset::Custom;
            VariantValue::Key(KeyLatencyPreset).Set(config, ToConfigString(preset.value()));

            if (!formerDefaults)
            {
                spdlog::info("keeping the custom buffering of the config: start fill {} ms",
                    startFill.value_or(START_FILL_MS));
            }
        }

        if (preset.value() != LatencyPreset::Custom)
        {
            // (re-)apply the values of the preset: they may have been tuned by an update
            WriteLatencyValues(config, GetPresetValues(preset.value()));
        }
        else
        {
            LatencyValues values = GetLatencyValues(config);

            if (values.startFillMs < MIN_FILL_MS || values.startFillMs > MAX_FILL_MS)
            {
                values.startFillMs = START_FILL_MS;
            }
            if (values.lowLevelRtp < MinLowLevelRtp || values.lowLevelRtp > MaxLowLevelRtp)
            {
                values.lowLevelRtp = LOW_LEVEL_RTP_QUEUE;
            }
            if (values.levelOffsetRtp < MinLevelOffsetRtp || values.levelOffsetRtp > MaxLevelOffsetRtp)
            {
                values.levelOffsetRtp = MIN_RTP_LEVEL_OFFSET;
            }
            values.deviceBufferMs = std::clamp(values.deviceBufferMs, MinDeviceBufferMs, MaxDeviceBufferMs);
            WriteLatencyValues(config, values);
        }

        if (!TryGetBool(config, KeyOutputExclusive).has_value())
        {
            VariantValue::Key(KeyOutputExclusive).Set(config, false);
        }
    }

    void SetLatencyPreset(const SharedPtr<IValueCollection>& config, LatencyPreset preset, optional<int> startFillMs /*= {}*/)
    {
        VariantValue::Key(KeyLatencyPreset).Set(config, ToConfigString(preset));

        if (preset != LatencyPreset::Custom)
        {
            WriteLatencyValues(config, GetPresetValues(preset));
        }
        else if (startFillMs.has_value())
        {
            VariantValue::Key(KeyStartFill).Set(config, std::clamp(startFillMs.value(), MIN_FILL_MS, MAX_FILL_MS));
        }
    }

    bool IsExclusiveOutput(const SharedPtr<IValueCollection>& config)
    {
        return TryGetBool(config, KeyOutputExclusive).value_or(false);
    }

    void SetExclusiveOutput(const SharedPtr<IValueCollection>& config, bool exclusive)
    {
        VariantValue::Key(KeyOutputExclusive).Set(config, exclusive);
    }

    std::map<std::string, std::string> GetExclusiveRefused(const SharedPtr<IValueCollection>& config)
    {
        // "id<tab>name", one device in a line
        std::map<std::string, std::string> result;
        const string all = TryGetString(config, KeyOutputExclusiveRefused).value_or(string{});

        for (size_t from = 0; from < all.size();)
        {
            size_t to = all.find('\n', from);

            if (to == string::npos)
            {
                to = all.size();
            }
            const string line = all.substr(from, to - from);
            const size_t tab = line.find('\t');
            const string id = line.substr(0, tab);

            if (!id.empty())
            {
                result[id] = tab == string::npos ? id : line.substr(tab + 1);
            }
            from = to + 1;
        }
        return result;
    }

    void SetExclusiveRefused(const SharedPtr<IValueCollection>& config, const std::map<std::string, std::string>& devices)
    {
        const auto clean = [](string text)
        {
            std::replace_if(text.begin(), text.end(), [](char c) { return c == '\n' || c == '\r' || c == '\t'; }, ' ');
            return text;
        };
        string all;

        for (const auto& [id, name] : devices)
        {
            if (!id.empty() && id.find_first_of("\n\r\t") == string::npos)
            {
                all += (all.empty() ? "" : "\n") + id + "\t" + clean(name.empty() ? id : name);
            }
        }
        VariantValue::Key(KeyOutputExclusiveRefused).Set(config, all);
    }

    void ApplyOutputOptions(const SharedPtr<IValueCollection>& config) noexcept
    {
        try
        {
            Audio::OutputOptions options;

            options.exclusive = IsExclusiveOutput(config);
            options.bufferMs = std::clamp(GetLatencyValues(config).deviceBufferMs, MinDeviceBufferMs, MaxDeviceBufferMs);

            Audio::SetOutputOptions(options);
            std::set<string> refused;

            for (const auto& device : GetExclusiveRefused(config))
            {
                refused.insert(device.first);
            }
            Audio::SetExclusiveRefused(refused);
            spdlog::info("audio output: {} mode, device buffer {} ms", options.exclusive ? "exclusive" : "shared", options.bufferMs);
        }
        catch (const exception& e)
        {
            spdlog::error("failed to apply the audio output options: {}", e.what());
        }
        catch (...)
        {
            spdlog::error("failed to apply the audio output options");
        }
    }

    const vector<EqPreset>& GetEqPresets()
    {
        // gains at 31, 62, 125, 250, 500, 1k, 2k, 4k, 8k, 16k Hz;
        // the preamp leaves headroom for the boosts, so that loud music doesn't clip
        static const vector<EqPreset> presets =
        {
            { StringID::EQ_PRESET_FLAT,      0.f, { 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f } },
            { StringID::EQ_PRESET_BASS,     -6.f, { 6.f, 5.f, 4.f, 2.f, 0.5f, 0.f, 0.f, 0.f, 0.f, 0.f } },
            { StringID::EQ_PRESET_TREBLE,   -6.f, { 0.f, 0.f, 0.f, 0.f, 0.f, 0.5f, 2.f, 4.f, 5.f, 6.f } },
            { StringID::EQ_PRESET_VOCAL,    -4.f, { -3.f, -2.f, -1.f, 1.f, 3.f, 4.f, 3.f, 1.f, 0.f, -1.f } },
            { StringID::EQ_PRESET_LOUDNESS, -5.f, { 6.f, 4.f, 2.f, 0.f, -1.f, -1.f, 0.f, 2.f, 4.f, 5.f } },
            { StringID::EQ_PRESET_ROCK,     -4.5f, { 4.5f, 3.5f, 2.f, 0.f, -1.f, -1.f, 0.5f, 2.5f, 3.5f, 4.f } },
            { StringID::EQ_PRESET_POP,      -3.5f, { -1.f, 0.f, 1.5f, 3.f, 3.5f, 3.f, 1.5f, 0.f, -0.5f, -1.f } },
            { StringID::EQ_PRESET_ELECTRONIC, -5.f, { 5.f, 4.5f, 2.f, 0.f, -1.5f, 0.f, 1.f, 2.f, 4.f, 4.5f } },
            { StringID::EQ_PRESET_HIPHOP,   -5.5f, { 5.5f, 5.f, 3.f, 1.5f, -1.f, -1.f, 0.5f, 0.f, 2.f, 3.f } },
            { StringID::EQ_PRESET_JAZZ,     -3.f, { 3.f, 2.f, 1.f, 1.5f, -1.f, -1.f, 0.f, 1.f, 2.5f, 3.f } },
            { StringID::EQ_PRESET_CLASSICAL, -3.5f, { 3.f, 2.5f, 2.f, 1.f, 0.f, 0.f, 0.f, 1.5f, 2.5f, 3.5f } },
            { StringID::EQ_PRESET_ACOUSTIC, -3.5f, { 3.5f, 3.5f, 2.5f, 1.f, 1.5f, 1.5f, 2.5f, 3.f, 2.5f, 1.5f } },
            { StringID::EQ_PRESET_SPEECH,   -4.f, { -6.f, -4.f, -2.f, 0.f, 2.f, 4.f, 4.f, 3.f, 0.f, -3.f } },
        };
        return presets;
    }

    int FindEqPreset(const Dsp::Settings& settings) noexcept
    {
        constexpr float tolerance = 0.05f;
        const auto& presets = GetEqPresets();

        for (size_t i = 0; i < presets.size(); ++i)
        {
            const auto& preset = presets[i];
            bool matches = std::fabs(preset.preampDb - settings.preampDb) < tolerance;

            for (int band = 0; matches && band < Dsp::EqBands; ++band)
            {
                matches = std::fabs(preset.gainsDb[band] - settings.eqGainDb[band]) < tolerance;
            }
            if (matches)
            {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    Dsp::Settings LoadSoundSettings(const SharedPtr<IValueCollection>& config)
    {
        Dsp::Settings settings;

        settings.eqEnabled = TryGetBool(config, KeyEqEnabled).value_or(false);

        if (!ParseGains(TryGetString(config, KeyEqGains).value_or(string{}), settings.eqGainDb))
        {
            std::fill(std::begin(settings.eqGainDb), std::end(settings.eqGainDb), 0.f);
        }
        settings.preampDb = ClampGain(TryGetDouble(config, KeyEqPreamp).value_or(0.));
        settings.crossfeedEnabled = TryGetBool(config, KeyCrossfeedEnabled).value_or(false);
        settings.crossfeedLevel = std::clamp(TryGetInt(config, KeyCrossfeedLevel).value_or(1), 0, 2);
        settings.levelerEnabled = TryGetBool(config, KeyNormalizeVolume).value_or(false);
        return settings;
    }

    void StoreSoundSettings(const SharedPtr<IValueCollection>& config, const Dsp::Settings& settings)
    {
        VariantValue::Key(KeyEqEnabled).Set(config, settings.eqEnabled);
        VariantValue::Key(KeyEqGains).Set(config, FormatGains(settings.eqGainDb));
        VariantValue::Key(KeyEqPreamp).Set(config, static_cast<double>(ClampGain(settings.preampDb)));
        VariantValue::Key(KeyCrossfeedEnabled).Set(config, settings.crossfeedEnabled);
        VariantValue::Key(KeyCrossfeedLevel).Set(config, std::clamp(settings.crossfeedLevel, 0, 2));
        VariantValue::Key(KeyNormalizeVolume).Set(config, settings.levelerEnabled);
    }

    bool LoadCustomEq(const SharedPtr<IValueCollection>& config, Dsp::Settings& settings)
    {
        const auto gains = TryGetString(config, KeyEqCustomGains);

        if (!gains.has_value() || !ParseGains(gains.value(), settings.eqGainDb))
        {
            return false;
        }
        settings.preampDb = ClampGain(TryGetDouble(config, KeyEqCustomPreamp).value_or(0.));
        return true;
    }

    void StoreCustomEq(const SharedPtr<IValueCollection>& config, const Dsp::Settings& settings)
    {
        VariantValue::Key(KeyEqCustomGains).Set(config, FormatGains(settings.eqGainDb));
        VariantValue::Key(KeyEqCustomPreamp).Set(config, static_cast<double>(ClampGain(settings.preampDb)));
    }

    void ApplySoundSettings(const SharedPtr<IValueCollection>& config) noexcept
    {
        try
        {
            const auto settings = LoadSoundSettings(config);
            Dsp::SetSettings(settings);

            spdlog::info("sound: equalizer {}, crossfeed {}, normalize volume {}",
                settings.eqEnabled ? "on" : "off", settings.crossfeedEnabled ? "on" : "off", settings.levelerEnabled ? "on" : "off");
        }
        catch (const exception& e)
        {
            spdlog::error("failed to apply the sound settings: {}", e.what());
        }
        catch (...)
        {
            spdlog::error("failed to apply the sound settings");
        }
    }

    const vector<Language>& GetLanguages()
    {
        static const vector<Language> languages =
        {
            { "en-US", "English" },
            { "de-DE", "Deutsch" },
            { "es-ES", "Español" },
            { "ca-ES", "Català" },
            { "ja-JP", "日本語" },
            { "ru-RU", "Русский" },
        };
        return languages;
    }

    string GetLanguageOverride(const SharedPtr<IValueCollection>& config)
    {
        return TryGetString(config, "Language").value_or(string{});
    }

    wstring GetModulePath()
    {
        wstring path(MAX_PATH, L'\0');

        for (;;)
        {
            const DWORD length = ::GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));

            if (length == 0)
            {
                return {};
            }
            if (length < path.size())
            {
                path.resize(length);
                return path;
            }
            if (path.size() >= 32768)
            {
                return {};
            }
            // truncated -> try a larger buffer
            path.resize(path.size() * 2);
        }
    }

    wstring GetAutostartName(const string& configName)
    {
        // the installer writes (and removes) the value "SonoraPlay" as well
        wstring name = AppInfo::AutostartValueName;

        if (!configName.empty())
        {
            name += L" (" + Widen(configName) + L")";
        }
        return name;
    }

    wstring GetLegacyAutostartName(const string& configName)
    {
        return Widen(AppInfo::LegacyName) + Widen(configName);
    }

    wstring BuildAutostartCommand(const string& configName)
    {
        const wstring path = GetModulePath();

        if (path.empty())
        {
            return {};
        }
        wstring command = L"\"" + path + L"\" --background";

        if (!configName.empty())
        {
            command += L" -config=" + Widen(configName);
        }
        return command;
    }

    bool IsAutostartEnabled(const wstring& name) noexcept
    {
        DWORD size = 0;
        const LSTATUS status = ::RegGetValueW(HKEY_CURRENT_USER, AutostartKeyPath, name.c_str(),
            RRF_RT_ANY | RRF_NOEXPAND, nullptr, nullptr, &size);

        // more than an empty string
        return status == ERROR_SUCCESS && size > sizeof(wchar_t);
    }

    bool EnableAutostart(const wstring& name, const wstring& commandLine) noexcept
    {
        if (commandLine.empty())
        {
            return false;
        }
        const DWORD bytes = static_cast<DWORD>((commandLine.size() + 1) * sizeof(wchar_t));
        const LSTATUS status = ::RegSetKeyValueW(HKEY_CURRENT_USER, AutostartKeyPath, name.c_str(),
            REG_SZ, commandLine.c_str(), bytes);

        if (status != ERROR_SUCCESS)
        {
            spdlog::error("could not add autostart value to registry: {}", status);
            return false;
        }
        return true;
    }

    bool DisableAutostart(const wstring& name) noexcept
    {
        const LSTATUS status = ::RegDeleteKeyValueW(HKEY_CURRENT_USER, AutostartKeyPath, name.c_str());

        if (status != ERROR_SUCCESS && status != ERROR_FILE_NOT_FOUND)
        {
            spdlog::error("could not remove autostart value from registry: {}", status);
            return false;
        }
        return true;
    }

    void MaintainAutostart(const string& configName, bool takeOverLegacyEntry) noexcept
    {
        try
        {
            const wstring name = GetAutostartName(configName);
            const wstring command = BuildAutostartCommand(configName);

            if (command.empty())
            {
                return;
            }

            const wstring legacyName = GetLegacyAutostartName(configName);
            wstring legacyCommand;

            if (GetAutostartCommand(legacyName, legacyCommand))
            {
                // The entry "ShairportQt": taken over together with the settings of ShairportQt, or if it starts an exe
                // of our folder (a build of this app from before the rename). ShairportQt of its own stays untouched.
                const wstring legacyExe = GetExePath(legacyCommand);
                const wstring ourExe = GetModulePath();
                const bool sameFolder = !legacyExe.empty() && !ourExe.empty() &&
                    QFileInfo(QString::fromStdWString(legacyExe)).absolutePath().compare(
                        QFileInfo(QString::fromStdWString(ourExe)).absolutePath(), Qt::CaseInsensitive) == 0;

                if (takeOverLegacyEntry || sameFolder)
                {
                    // ShairportQt started with Windows: Sonora Play does from now on
                    if (EnableAutostart(name, command) && DisableAutostart(legacyName))
                    {
                        spdlog::info("took over the autostart entry of {}", AppInfo::LegacyName);
                    }
                    return;
                }
            }
            wstring current;

            if (GetAutostartCommand(name, current))
            {
                // repair an entry which points to a moved/deleted exe, or which doesn't start in the background
                const wstring exePath = GetExePath(current);
                const DWORD attributes = exePath.empty() ? INVALID_FILE_ATTRIBUTES : ::GetFileAttributesW(exePath.c_str());
                const bool exeMissing = attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY);

                if ((exeMissing || current.find(L"--background") == wstring::npos) && current != command)
                {
                    if (EnableAutostart(name, command))
                    {
                        spdlog::info("updated the autostart entry");
                    }
                }
            }
        }
        catch (const exception& e)
        {
            spdlog::error("failed to maintain the autostart entry: {}", e.what());
        }
        catch (...)
        {
            spdlog::error("failed to maintain the autostart entry");
        }
    }
}
