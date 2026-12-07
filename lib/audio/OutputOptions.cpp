#include "audio/PlaySound.h"

#include <algorithm>
#include <mutex>

// output settings shared by the Windows (WASAPI) and the Linux (ALSA) output
namespace AlsaAudio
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
