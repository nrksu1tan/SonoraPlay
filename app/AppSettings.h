#pragma once

#include <array>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "LayerCake.h"
#include "dsp/DspChain.h"

//
// The user settings of Sonora Play which go beyond a single config key:
// playback latency presets, audio output options, sound processing (DSP), languages and autostart.
//
namespace AppSettings
{
    //
    // playback latency
    //
    enum class LatencyPreset
    {
        Minimal,
        Balanced,
        Stable,
        Custom      // the buffering values of the config are kept as they are
    };

    struct LatencyValues
    {
        int startFillMs;        // "StartFill": audio buffered before the playback starts
        int lowLevelRtp;        // "LowLevelRTP": AirPlay 1 packets kept back to reorder / recover lost packets
        int levelOffsetRtp;     // "LevelOffsetRTP": AirPlay 1 packets decoded at once
        int deviceBufferMs;     // Audio::OutputOptions::bufferMs
    };

    // (Custom: the values of Balanced)
    LatencyValues GetPresetValues(LatencyPreset preset) noexcept;
    LatencyPreset GetLatencyPreset(const SharedPtr<IValueCollection>& config);
    int GetLatencyPresetNameId(LatencyPreset preset) noexcept;

    // the values the config currently uses (for any preset)
    LatencyValues GetLatencyValues(const SharedPtr<IValueCollection>& config);

    // Makes the playback keys consistent, migrates configs without a preset (called once at startup):
    // a config with the old default buffering gets "Balanced", one with custom buffering keeps it ("Custom").
    void InitializePlaybackConfig(const SharedPtr<IValueCollection>& config);

    // Stores the preset and its values. For Custom, startFillMs (if given) replaces the start buffer.
    void SetLatencyPreset(const SharedPtr<IValueCollection>& config, LatencyPreset preset, std::optional<int> startFillMs = {});

    bool IsExclusiveOutput(const SharedPtr<IValueCollection>& config);
    void SetExclusiveOutput(const SharedPtr<IValueCollection>& config, bool exclusive);

    // the devices which have refused the exclusive mode (Audio::SetExclusiveRefused), id -> name: they aren't asked
    // again, until the exclusive mode is turned off and on
    std::map<std::string, std::string> GetExclusiveRefused(const SharedPtr<IValueCollection>& config);
    void SetExclusiveRefused(const SharedPtr<IValueCollection>& config, const std::map<std::string, std::string>& devices);

    // passes the output options of the config to the audio output (used from the next playback on)
    void ApplyOutputOptions(const SharedPtr<IValueCollection>& config) noexcept;

    //
    // sound processing
    //
    struct EqPreset
    {
        int                                 nameId;     // StringID
        float                               preampDb;
        std::array<float, Dsp::EqBands>     gainsDb;
    };

    // the built-in presets ("Flat" first); "Custom" is not part of the list
    const std::vector<EqPreset>& GetEqPresets();

    // index into GetEqPresets(), or -1 if the gains don't match a preset
    int FindEqPreset(const Dsp::Settings& settings) noexcept;

    Dsp::Settings LoadSoundSettings(const SharedPtr<IValueCollection>& config);
    void StoreSoundSettings(const SharedPtr<IValueCollection>& config, const Dsp::Settings& settings);

    // the last gains the user has set by hand (restored by the preset "Custom")
    bool LoadCustomEq(const SharedPtr<IValueCollection>& config, Dsp::Settings& settings);
    void StoreCustomEq(const SharedPtr<IValueCollection>& config, const Dsp::Settings& settings);

    // loads the sound settings of the config and passes them to the audio processing
    void ApplySoundSettings(const SharedPtr<IValueCollection>& config) noexcept;

    //
    // languages
    //
    struct Language
    {
        const char* code;           // value of the config key "Language"
        const char* nativeName;     // UTF-8
    };

    const std::vector<Language>& GetLanguages();

    // the language picked by the user (config key "Language"), empty for "automatic"
    std::string GetLanguageOverride(const SharedPtr<IValueCollection>& config);

    //
    // autostart (HKCU\Software\Microsoft\Windows\CurrentVersion\Run)
    //
    std::wstring GetModulePath();
    std::wstring GetAutostartName(const std::string& configName);
    std::wstring GetLegacyAutostartName(const std::string& configName);

    // "<path of the exe>" --background [-config=<name>]
    std::wstring BuildAutostartCommand(const std::string& configName);

    bool IsAutostartEnabled(const std::wstring& name) noexcept;
    bool EnableAutostart(const std::wstring& name, const std::wstring& commandLine) noexcept;
    bool DisableAutostart(const std::wstring& name) noexcept;

    // Called once at startup: takes over the autostart entry of ShairportQt (if the settings have just been
    // taken over) and repairs our own entry, if it points to an exe which doesn't exist anymore.
    void MaintainAutostart(const std::string& configName, bool takeOverLegacyEntry) noexcept;
}
