#include "audio/PlaySound.h"

#include <algorithm>
#include <mutex>
#include <utility>

// settings of the audio output (the WASAPI player in AudioPlayer.cpp)
namespace Audio
{
    namespace
    {
        std::mutex& OptionsMutex()
        {
            static std::mutex mtx;
            return mtx;
        }

        OutputOptions& Options()
        {
            static OutputOptions options;
            return options;
        }

        // (guarded by OptionsMutex())
        std::set<std::string>& Refused()
        {
            static std::set<std::string> refused;
            return refused;
        }

        std::function<void(const std::string&, const std::string&)>& RefusedHandler()
        {
            static std::function<void(const std::string&, const std::string&)> handler;
            return handler;
        }
    }

    void SetExclusiveRefused(const std::set<std::string>& deviceIds)
    {
        const std::lock_guard<std::mutex> guard(OptionsMutex());
        Refused() = deviceIds;
    }

    std::set<std::string> GetExclusiveRefused()
    {
        const std::lock_guard<std::mutex> guard(OptionsMutex());
        return Refused();
    }

    bool IsExclusiveRefused(const std::string& deviceId)
    {
        const std::lock_guard<std::mutex> guard(OptionsMutex());
        return Refused().count(deviceId) != 0;
    }

    void AddExclusiveRefused(const std::string& deviceId, const std::string& deviceName)
    {
        // (the handler under the lock: it isn't called any more once it has been taken away)
        const std::lock_guard<std::mutex> guard(OptionsMutex());

        if (!deviceId.empty() && Refused().insert(deviceId).second && RefusedHandler())
        {
            try
            {
                RefusedHandler()(deviceId, deviceName);
            }
            catch (...)
            {
            }
        }
    }

    void SetExclusiveRefusedHandler(std::function<void(const std::string& deviceId, const std::string& deviceName)> handler)
    {
        const std::lock_guard<std::mutex> guard(OptionsMutex());
        RefusedHandler() = std::move(handler);
    }

    void SetOutputOptions(const OutputOptions& options)
    {
        OutputOptions checked = options;
        checked.bufferMs = std::clamp(checked.bufferMs, 3, 500);

        const std::lock_guard<std::mutex> guard(OptionsMutex());
        Options() = checked;
    }

    OutputOptions GetOutputOptions()
    {
        const std::lock_guard<std::mutex> guard(OptionsMutex());
        return Options();
    }
}
