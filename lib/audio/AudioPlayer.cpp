#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "LayerCake.h"

#include <objbase.h>
#include <propidl.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <avrt.h>
#include <wrl/client.h>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "audio/AudioPlayer.h"
#include "audio/AudioProcessing.h"
#include "audio/PlaySound.h"
#include "audio/Resampler.h"
#include "dsp/DspChain.h"

#pragma comment(lib, "avrt.lib")
#pragma comment(lib, "ole32.lib")

// Signal flow of a playback:
//
//   producer --pipe (BlobStream)--> reader thread --PcmFifo--> render thread --WASAPI--> device
//
// The reader thread is the only one which calls IStream::Read (it blocks while the pipe is empty).
// The render thread wakes on the WASAPI event, takes what the FIFO holds and never waits for the producer:
// stream format -> float -> DSP chain -> channel mixer -> resampler -> gain ramp -> fades -> device format.
// Integer streams on an integer device at the same rate skip all of that while the gain is 1 and the
// DSP chain is off: the samples are copied bit-perfect.

using namespace std;
using namespace AudioOut;
using Microsoft::WRL::ComPtr;

namespace
{
    constexpr REFERENCE_TIME HnsPerSecond = 10'000'000;
    constexpr double FadeOutMs = 5.0;
    constexpr double FadeInMs = 10.0;
    constexpr double GainRampMs = 15.0;
    constexpr size_t ChunkFrames = 1024;            // processing block, in stream frames
    constexpr ULONGLONG ReopenRetryMs = 1000;
    constexpr double DeviceResetMs = 25.0;          // on a discard, a longer device queue is dropped at once
    constexpr ULONGLONG InitialFillMs = 100;

    // KSDATAFORMAT_SUBTYPE_PCM and KSDATAFORMAT_SUBTYPE_IEEE_FLOAT
    const GUID SubtypePcm = { 0x00000001, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };
    const GUID SubtypeFloat = { 0x00000003, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };

    // PKEY_Device_FriendlyName
    const PROPERTYKEY KeyFriendlyName = { { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 14 };

    string ToUtf8(const wchar_t* s)
    {
        if (!s || !*s)
        {
            return {};
        }
        const int n = WideCharToMultiByte(CP_UTF8, 0, s, -1, nullptr, 0, nullptr, nullptr);

        if (n <= 1)
        {
            return {};
        }
        string result(static_cast<size_t>(n), '\0');
        WideCharToMultiByte(CP_UTF8, 0, s, -1, &result[0], n, nullptr, nullptr);
        result.resize(static_cast<size_t>(n - 1));
        return result;
    }

    string ToUtf8(const wstring& s)
    {
        return ToUtf8(s.c_str());
    }

    // UTF-8, or the ANSI code page (device names saved by older versions)
    wstring ToWide(const string& s)
    {
        if (s.empty())
        {
            return {};
        }
        UINT codePage = CP_UTF8;
        DWORD flags = MB_ERR_INVALID_CHARS;
        int n = MultiByteToWideChar(codePage, flags, s.data(), static_cast<int>(s.size()), nullptr, 0);

        if (n <= 0)
        {
            codePage = CP_ACP;
            flags = 0;
            n = MultiByteToWideChar(codePage, flags, s.data(), static_cast<int>(s.size()), nullptr, 0);
        }
        if (n <= 0)
        {
            return {};
        }
        wstring result(static_cast<size_t>(n), L'\0');
        MultiByteToWideChar(codePage, flags, s.data(), static_cast<int>(s.size()), &result[0], n);
        return result;
    }

    string HrString(HRESULT hr)
    {
        char buf[16];
        snprintf(buf, sizeof(buf), "0x%08lx", static_cast<unsigned long>(hr));
        return buf;
    }

    string Describe(const PcmFormat& f)
    {
        char buf[96];
        const unsigned rate = f.sampleRate;
        const unsigned channels = f.channels;

        if (f.IsInteger())
        {
            const int container = static_cast<int>(BytesPerSample(f.type)) * 8;

            if (container != f.Bits())
            {
                snprintf(buf, sizeof(buf), "%u Hz, %d-bit (in %d), %u ch", rate, f.Bits(), container, channels);
            }
            else
            {
                snprintf(buf, sizeof(buf), "%u Hz, %d-bit, %u ch", rate, f.Bits(), channels);
            }
        }
        else
        {
            snprintf(buf, sizeof(buf), "%u Hz, float, %u ch", rate, channels);
        }
        return buf;
    }

    wstring DeviceId(IMMDevice* device)
    {
        wstring result;
        LPWSTR id = nullptr;

        if (device && SUCCEEDED(device->GetId(&id)) && id)
        {
            result = id;
        }
        if (id)
        {
            CoTaskMemFree(id);
        }
        return result;
    }

    wstring FriendlyName(IMMDevice* device)
    {
        wstring name;
        ComPtr<IPropertyStore> props;

        if (device && SUCCEEDED(device->OpenPropertyStore(STGM_READ, &props)))
        {
            PROPVARIANT value;
            PropVariantInit(&value);

            if (SUCCEEDED(props->GetValue(KeyFriendlyName, &value)) && value.vt == VT_LPWSTR && value.pwszVal)
            {
                name = value.pwszVal;
            }
            PropVariantClear(&value);
        }
        return name;
    }

    bool IsActive(IMMDevice* device)
    {
        DWORD state = 0;
        return device && SUCCEEDED(device->GetState(&state)) && state == DEVICE_STATE_ACTIVE;
    }

    class ComScope
    {
    public:
        ComScope() noexcept
            : m_hr(CoInitializeEx(nullptr, COINIT_MULTITHREADED))
        {
        }
        ~ComScope()
        {
            if (SUCCEEDED(m_hr))
            {
                CoUninitialize();
            }
        }
        ComScope(const ComScope&) = delete;
        ComScope& operator=(const ComScope&) = delete;

        bool Ok() const noexcept
        {
            return SUCCEEDED(m_hr) || m_hr == RPC_E_CHANGED_MODE;
        }
        HRESULT Result() const noexcept
        {
            return m_hr;
        }

    private:
        const HRESULT m_hr;
    };

    // realtime scheduling of the calling thread (MMCSS), a raised priority if that's not available
    class ThreadPriorityScope
    {
    public:
        ThreadPriorityScope(const wchar_t* mmcssTask, bool highMmcssPriority, int fallbackPriority) noexcept
        {
            DWORD taskIndex = 0;
            m_mmcss = AvSetMmThreadCharacteristicsW(mmcssTask, &taskIndex);

            if (m_mmcss)
            {
                if (highMmcssPriority)
                {
                    AvSetMmThreadPriority(m_mmcss, AVRT_PRIORITY_HIGH);
                }
            }
            else
            {
                const DWORD err = GetLastError();
                spdlog::debug("Audio: MMCSS registration failed ({}), raising the thread priority instead", err);

                m_previous = GetThreadPriority(GetCurrentThread());
                m_restore = SetThreadPriority(GetCurrentThread(), fallbackPriority) != FALSE;
            }
        }
        ~ThreadPriorityScope()
        {
            if (m_mmcss)
            {
                AvRevertMmThreadCharacteristics(m_mmcss);
            }
            else if (m_restore)
            {
                SetThreadPriority(GetCurrentThread(), m_previous);
            }
        }
        ThreadPriorityScope(const ThreadPriorityScope&) = delete;
        ThreadPriorityScope& operator=(const ThreadPriorityScope&) = delete;

    private:
        HANDLE  m_mmcss{ nullptr };
        int     m_previous{ THREAD_PRIORITY_NORMAL };
        bool    m_restore{ false };
    };

    // auto-reset event
    class AutoEvent
    {
    public:
        AutoEvent() noexcept
            : m_handle(CreateEventW(nullptr, FALSE, FALSE, nullptr))
        {
        }
        ~AutoEvent()
        {
            if (m_handle)
            {
                CloseHandle(m_handle);
            }
        }
        AutoEvent(const AutoEvent&) = delete;
        AutoEvent& operator=(const AutoEvent&) = delete;

        HANDLE Get() const noexcept
        {
            return m_handle;
        }
        void Set() const noexcept
        {
            if (m_handle)
            {
                SetEvent(m_handle);
            }
        }

    private:
        HANDLE m_handle;
    };

    // Device changes, reported on a system thread: only flags and a wake-up here,
    // the render thread does the work (no blocking calls in these callbacks).
    class DeviceNotifications final : public IMMNotificationClient
    {
    public:
        explicit DeviceNotifications(HANDLE wake) noexcept
            : m_wake(wake)
        {
        }

        bool TakeDefaultChanged() noexcept
        {
            return m_defaultChanged.exchange(false);
        }
        bool TakeDevicesChanged() noexcept
        {
            return m_devicesChanged.exchange(false);
        }

        // IUnknown
        ULONG STDMETHODCALLTYPE AddRef() override
        {
            return ++m_ref;
        }
        ULONG STDMETHODCALLTYPE Release() override
        {
            const ULONG ref = --m_ref;

            if (ref == 0)
            {
                delete this;
            }
            return ref;
        }
        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override
        {
            if (!ppv)
            {
                return E_POINTER;
            }
            if (IsEqualIID(riid, __uuidof(IUnknown)) || IsEqualIID(riid, __uuidof(IMMNotificationClient)))
            {
                *ppv = static_cast<IMMNotificationClient*>(this);
                AddRef();
                return S_OK;
            }
            *ppv = nullptr;
            return E_NOINTERFACE;
        }

        // IMMNotificationClient
        HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow flow, ERole role, LPCWSTR) override
        {
            if (flow == eRender && role == eMultimedia)
            {
                m_defaultChanged = true;
                SetEvent(m_wake);
            }
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override
        {
            Changed();
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override
        {
            Changed();
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD) override
        {
            Changed();
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override
        {
            return S_OK;
        }

    private:
        ~DeviceNotifications() = default;

        void Changed() noexcept
        {
            m_devicesChanged = true;
            SetEvent(m_wake);
        }

        std::atomic<ULONG>  m_ref{ 1 };
        const HANDLE        m_wake;
        std::atomic_bool    m_defaultChanged{ false };
        std::atomic_bool    m_devicesChanged{ false };
    };

    WAVEFORMATEXTENSIBLE MakeWaveFormat(const PcmFormat& f, bool extensible)
    {
        WAVEFORMATEXTENSIBLE w;
        memset(&w, 0, sizeof(w));

        const WORD containerBits = static_cast<WORD>(BytesPerSample(f.type) * 8);

        w.Format.nChannels = f.channels;
        w.Format.nSamplesPerSec = f.sampleRate;
        w.Format.wBitsPerSample = containerBits;
        w.Format.nBlockAlign = static_cast<WORD>(f.channels * containerBits / 8);
        w.Format.nAvgBytesPerSec = f.sampleRate * w.Format.nBlockAlign;

        if (extensible)
        {
            w.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
            w.Format.cbSize = static_cast<WORD>(sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX));
            w.Samples.wValidBitsPerSample = static_cast<WORD>(f.IsInteger() ? f.Bits() : 32);
            w.dwChannelMask = f.Mask();
            w.SubFormat = f.IsInteger() ? SubtypePcm : SubtypeFloat;
        }
        else
        {
            w.Format.wFormatTag = f.IsInteger() ? WAVE_FORMAT_PCM : WAVE_FORMAT_IEEE_FLOAT;
            w.Format.cbSize = 0;
        }
        return w;
    }

    // exclusive mode formats to try: first the ones which hold the stream's samples unchanged
    vector<PcmFormat> ExclusiveCandidates(const PcmFormat& stream)
    {
        struct Kind
        {
            SampleType  type;
            uint16_t    bits;
        };
        const Kind int16{ SampleType::Int16, 16 };
        const Kind int24{ SampleType::Int24, 24 };
        const Kind int24in32{ SampleType::Int32, 24 };
        const Kind int32{ SampleType::Int32, 32 };

        vector<Kind> kinds;
        const int bits = stream.Bits();

        if (stream.IsInteger() && bits <= 16)
        {
            kinds = { int16, int24in32, int24, int32 };
        }
        else if (stream.IsInteger() && bits <= 24)
        {
            kinds = { int24in32, int24, int32, int16 };
        }
        else if (stream.IsInteger())
        {
            kinds = { int32, int24in32, int24, int16 };
        }
        else
        {
            kinds = { int24in32, int24, int32, int16 };
        }
        // mono: most devices only take stereo in exclusive mode (the copy to both channels is lossless)
        const vector<int> channelCounts = stream.channels == 1 ? vector<int>{ 2, 1 } : vector<int>{ stream.channels };
        vector<PcmFormat> result;

        for (const int channels : channelCounts)
        {
            for (const Kind& kind : kinds)
            {
                PcmFormat f;
                f.sampleRate = stream.sampleRate;
                f.channels = static_cast<uint16_t>(channels);
                f.type = kind.type;
                f.validBits = kind.bits;
                f.channelMask = channels == stream.channels ? stream.Mask() : DefaultChannelMask(channels);
                result.push_back(f);
            }
        }
        return result;
    }
}

/////////////////////////////////////////////////////////////////////////////////
// AudioPlayer::Impl

struct AudioPlayer::Impl
{
    Impl(IStream* stream, string device, Audio::OutputOptions options);
    ~Impl();

    int Run() noexcept;

private:
    int Session();
    void Cleanup() noexcept;
    void Loop();

    // input
    bool ReadHeader();
    bool StartReader();
    void StopReader() noexcept;
    void ReaderLoop() noexcept;
    void SetFifoTarget(size_t periodFrames) noexcept;
    void WaitForInitialFill() noexcept;
    bool InputEnded() const noexcept;

    // devices
    bool EnsureEnumerator();
    ComPtr<IMMDevice> FindConfiguredDevice();
    ComPtr<IMMDevice> ResolveDevice();
    bool OpenDevice();
    bool OpenOn(IMMDevice* device);
    bool OpenExclusive(IMMDevice* device, HRESULT& reason, bool& refused);
    bool OpenShared(IMMDevice* device);
    bool FinishOpen(const ComPtr<IAudioClient>& client, const PcmFormat& format, bool exclusive, UINT32 periodFrames);
    void ConfigurePipeline();
    void CloseDevice() noexcept;
    void HandleDeviceEvents();
    bool ResetDeviceBuffer();
    uint64_t DrainTarget() const noexcept;

    // rendering
    bool Render();
    void RenderNull();
    void CheckDiscard();
    size_t Produce(BYTE* dst, size_t frames, size_t padding);
    void TraceLevel(const BYTE* data, size_t frames) noexcept;
    size_t ProduceFloat(float* out, size_t frames, bool dspActive);
    size_t PassThrough(BYTE* dst, size_t frames);
    size_t ReadInput(float* mapped, size_t frames, bool dspActive);
    size_t PullRaw(uint8_t* dst, size_t maxFrames);
    void WriteFloat(const float* src, BYTE* dst, size_t frames) noexcept;
    void WriteSilence(BYTE* dst, size_t frames) const noexcept;
    void PublishLatency() noexcept;

    // the stream
    ComPtr<IStream>                 m_stream;
    BlobStream*                     m_blob{ nullptr };      // gain, discards and the latency report (pipes)
    const string                    m_deviceSetting;
    const Audio::OutputOptions  m_options;
    PcmFormat                       m_format;
    uint64_t                        m_dataBytes{ 0 };

    // reader thread -> render thread
    PcmFifo                         m_fifo;
    thread                          m_reader;
    std::atomic_bool                m_stopReader{ false };
    std::atomic_bool                m_inputDone{ false };
    std::atomic<size_t>             m_targetBytes{ 0 };
    AutoEvent                       m_spaceEvent;           // room in the FIFO
    AutoEvent                       m_wakeEvent;            // device notifications, end of the input
    AutoEvent                       m_audioEvent;           // WASAPI wants data

    // latency report: device and resampler part (render thread) + the FIFO (both threads)
    std::atomic<int64_t>            m_outputPartNs{ 0 };
    double                          m_nsPerByte{ 0. };

    // device
    ComPtr<IMMDeviceEnumerator>     m_enumerator;
    ComPtr<DeviceNotifications>     m_notifications;
    bool                            m_followDefault{ true };
    wstring                         m_configuredId;
    ComPtr<IMMDevice>               m_device;
    ComPtr<IAudioClient>            m_client;
    ComPtr<IAudioRenderClient>      m_render;
    wstring                         m_deviceId;
    string                          m_deviceName;
    PcmFormat                       m_deviceFormat;
    bool                            m_exclusive{ false };
    bool                            m_started{ false };
    UINT32                          m_bufferFrames{ 0 };
    UINT32                          m_periodFrames{ 0 };
    REFERENCE_TIME                  m_streamLatency{ 0 };
    DWORD                           m_waitTimeoutMs{ 1000 };
    ULONGLONG                       m_nextOpenTick{ 0 };
    bool                            m_noDeviceLogged{ false };
    int                             m_timeouts{ 0 };

    // processing
    Dsp::Chain                      m_dsp;
    bool                            m_dspWasActive{ false };
    ChannelMixer                    m_mixer;
    Resampler                       m_resampler;
    bool                            m_resamplerFlushed{ false };
    GainRamp                        m_gain;
    OutputEnvelope                  m_envelope;
    TpdfDither                      m_dither;
    bool                            m_useDither{ false };
    bool                            m_passThroughCapable{ false };
    vector<uint8_t>                 m_raw;          // ChunkFrames stream frames
    vector<float>                   m_in;           // ChunkFrames x stream channels
    vector<float>                   m_mapped;       // ChunkFrames x device channels
    vector<float>                   m_out;          // device buffer x device channels
    uint64_t                        m_epoch{ 0 };   // discard count we play

    // end of the stream
    uint64_t                        m_drainFrames{ 0 };
    bool                            m_finished{ false };

    // no device: the input is consumed in real time
    ULONGLONG                       m_nullTick{ 0 };
    double                          m_nullCredit{ 0. };

    // statistics
    uint64_t                        m_interruptions{ 0 };
    uint64_t                        m_discards{ 0 };

    // what goes to the device, for the log (see TraceLevel)
    float                           m_tracePeak{ 0.f };
    uint64_t                        m_traceFrames{ 0 };
    int                             m_traceState{ -1 };
};

AudioPlayer::Impl::Impl(IStream* stream, string device, Audio::OutputOptions options)
    : m_stream(stream)
    , m_deviceSetting(move(device))
    , m_options(options)
{
    m_blob = dynamic_cast<BlobStream*>(stream);
    m_followDefault = m_deviceSetting.empty() || _stricmp(m_deviceSetting.c_str(), "default") == 0;
}

AudioPlayer::Impl::~Impl()
{
    StopReader();
}

int AudioPlayer::Impl::Run() noexcept
{
    // COM must outlive every COM object of the session: Cleanup() releases them before
    ComScope com;
    int result = 0;

    if (!com.Ok())
    {
        spdlog::error("Audio: COM initialization failed ({})", HrString(com.Result()));
        return 2;
    }
    try
    {
        result = Session();
    }
    catch (const exception& e)
    {
        spdlog::error("Audio: playback failed: {}", e.what());
        result = 4;
    }
    catch (...)
    {
        spdlog::error("Audio: playback failed");
        result = 4;
    }
    Cleanup();
    return result;
}

int AudioPlayer::Impl::Session()
{
    if (!m_audioEvent.Get() || !m_wakeEvent.Get() || !m_spaceEvent.Get())
    {
        spdlog::error("Audio: can't create events ({})", GetLastError());
        return 2;
    }
    if (!ReadHeader())
    {
        return 1;
    }
    spdlog::info("Audio: stream {}", Describe(m_format));

    m_raw.resize(ChunkFrames * m_format.FrameBytes());
    m_in.resize(ChunkFrames * m_format.channels);

    // discards before the playback started don't concern us
    m_epoch = m_blob ? m_blob->GetDiscardCount() : 0;

    if (!StartReader())
    {
        spdlog::error("Audio: can't start the stream reader");
        return 3;
    }
    {
        const ThreadPriorityScope priority(L"Pro Audio", true, THREAD_PRIORITY_TIME_CRITICAL);

        m_dsp.Configure(static_cast<int>(m_format.sampleRate), m_format.channels);
        WaitForInitialFill();
        OpenDevice();
        Loop();
        CloseDevice();
    }
    spdlog::info("Audio: playback finished ({} interruptions, {} discards)", m_interruptions, m_discards);
    return 0;
}

void AudioPlayer::Impl::Cleanup() noexcept
{
    CloseDevice();

    if (m_notifications && m_enumerator)
    {
        m_enumerator->UnregisterEndpointNotificationCallback(m_notifications.Get());
    }
    m_notifications.Reset();
    m_enumerator.Reset();
    StopReader();
}

void AudioPlayer::Impl::Loop()
{
    while (!m_finished)
    {
        if (m_client)
        {
            const HANDLE handles[2] = { m_audioEvent.Get(), m_wakeEvent.Get() };
            const DWORD wait = WaitForMultipleObjects(2, handles, FALSE, m_waitTimeoutMs);

            if (wait == WAIT_OBJECT_0)
            {
                m_timeouts = 0;

                if (!Render())
                {
                    // device lost, invalidated, or the audio service restarted
                    CloseDevice();
                    OpenDevice();
                }
            }
            else if (wait == WAIT_TIMEOUT)
            {
                if (InputEnded())
                {
                    // nothing left to play anyway
                    m_finished = true;
                    continue;
                }
                if (++m_timeouts <= 3)
                {
                    spdlog::warn("Audio: '{}' stopped asking for audio, reopening it", m_deviceName);
                }
                CloseDevice();
                OpenDevice();
            }
            else if (wait != WAIT_OBJECT_0 + 1)
            {
                spdlog::error("Audio: waiting for the device failed ({})", GetLastError());
                Sleep(10);
            }
        }
        else
        {
            WaitForSingleObject(m_wakeEvent.Get(), 10);
            RenderNull();

            if (GetTickCount64() >= m_nextOpenTick)
            {
                OpenDevice();
            }
        }
        HandleDeviceEvents();

        if (InputEnded() && (!m_client || (m_envelope.IsSilent() && m_drainFrames >= DrainTarget())))
        {
            m_finished = true;
        }
    }
}

/////////////////////////////////////////////////////////////////////////////////
// input

bool AudioPlayer::Impl::ReadHeader()
{
    // a blob (file, memory) is read from its start; seeking does nothing on a pipe
    LARGE_INTEGER zero;
    zero.QuadPart = 0;
    m_stream->Seek(zero, STREAM_SEEK_SET, nullptr);

    // the producer has written the header before it started the playback: no waiting here
    const auto read = [this](void* buf, size_t n) -> size_t
        {
            size_t total = 0;

            while (total < n)
            {
                ULONG got = 0;
                const HRESULT hr = m_stream->Read(static_cast<uint8_t*>(buf) + total, static_cast<ULONG>(n - total), &got);

                if (FAILED(hr) || got == 0)
                {
                    break;
                }
                total += got;
            }
            return total;
        };

    if (!ReadWaveHeader(read, m_format, m_dataBytes))
    {
        spdlog::error("Audio: the stream doesn't start with a WAV header of a supported format");
        return false;
    }
    return true;
}

bool AudioPlayer::Impl::StartReader()
{
    const size_t frameBytes = m_format.FrameBytes();

    // 16 blocks of up to 50 ms (and 256 KB)
    size_t blockFrames = max<size_t>(m_format.sampleRate / 20, 64);
    blockFrames = min(blockFrames, max<size_t>(256 * 1024 / frameBytes, 64));

    if (!m_fifo.Init(16, blockFrames * frameBytes))
    {
        return false;
    }
    m_nsPerByte = 1e9 / (static_cast<double>(m_format.sampleRate) * frameBytes);

    // until a device is open: a nominal period
    const int periodMs = max(m_options.bufferMs / 2, 10);
    SetFifoTarget(static_cast<size_t>(m_format.sampleRate) * periodMs / 1000);

    try
    {
        m_reader = thread([this]() { ReaderLoop(); });
    }
    catch (...)
    {
        return false;
    }
    return true;
}

void AudioPlayer::Impl::StopReader() noexcept
{
    m_stopReader = true;
    m_spaceEvent.Set();

    if (m_reader.joinable())
    {
        // ends after its current read: right away at the end of the stream,
        // or when the producer writes or closes the pipe
        try
        {
            m_reader.join();
        }
        catch (...)
        {
        }
    }
}

void AudioPlayer::Impl::SetFifoTarget(size_t periodFrames) noexcept
{
    // one and a half device periods: the render thread takes about a period per event,
    // the reader refills the FIFO right after that
    const size_t frameBytes = m_format.FrameBytes();
    size_t frames = periodFrames + max<size_t>(periodFrames / 2, 64);
    size_t bytes = frames * frameBytes;

    // keep a block free
    bytes = min(bytes, m_fifo.Capacity() - m_fifo.BlockCapacity());
    m_targetBytes = max(bytes, frameBytes);
    m_spaceEvent.Set();
}

void AudioPlayer::Impl::ReaderLoop() noexcept
{
    try
    {
        const ThreadPriorityScope priority(L"Audio", false, THREAD_PRIORITY_HIGHEST);

        const size_t frameBytes = m_format.FrameBytes();
        vector<uint8_t> carry(frameBytes);
        size_t carryBytes = 0;
        uint64_t remaining = m_dataBytes ? m_dataBytes : UINT64_MAX;
        uint64_t epoch = m_blob ? m_blob->GetDiscardCount() : 0;

        while (!m_stopReader)
        {
            const size_t target = m_targetBytes.load();
            const size_t queued = m_fifo.QueuedBytes();
            PcmFifo::Block* block = queued < target ? m_fifo.BeginWrite() : nullptr;

            if (!block)
            {
                WaitForSingleObject(m_spaceEvent.Get(), 50);
                continue;
            }
            size_t want = min(m_fifo.BlockCapacity(), target - queued);
            want -= want % frameBytes;
            want = max(want, frameBytes);

            memcpy(block->data, carry.data(), carryBytes);

            const ULONG ask = static_cast<ULONG>(min<uint64_t>(want - carryBytes, remaining));
            ULONG got = 0;
            HRESULT hr = S_FALSE;

            if (ask)
            {
                // blocks while the pipe is empty
                hr = m_stream->Read(block->data + carryBytes, ask, &got);
                got = min(got, ask);
            }
            remaining -= got;

            // the discard count after the read: what we got belongs to it
            // (a partial frame from before a discard is dropped)
            size_t start = 0;

            if (m_blob)
            {
                const uint64_t now = m_blob->GetDiscardCount();

                if (now != epoch)
                {
                    epoch = now;
                    start = carryBytes;
                }
            }
            const size_t usable = carryBytes + got - start;
            const size_t whole = usable - usable % frameBytes;

            carryBytes = usable - whole;
            memcpy(carry.data(), block->data + start + whole, carryBytes);

            if (whole)
            {
                if (start)
                {
                    memmove(block->data, block->data + start, whole);
                }
                m_fifo.CommitWrite(whole, epoch);
                PublishLatency();
            }
            if (FAILED(hr) || got == 0 || remaining == 0)
            {
                // pipe closed and empty, end of the file, or an error
                if (FAILED(hr) && hr != STG_E_NOMOREFILES)
                {
                    spdlog::warn("Audio: reading the stream failed ({})", HrString(hr));
                }
                break;
            }
        }
    }
    catch (...)
    {
    }
    m_inputDone = true;
    m_wakeEvent.Set();
}

void AudioPlayer::Impl::WaitForInitialFill() noexcept
{
    const ULONGLONG start = GetTickCount64();

    while (!m_inputDone && m_fifo.QueuedBytes() < m_targetBytes.load() && GetTickCount64() - start < InitialFillMs)
    {
        Sleep(1);
    }
}

bool AudioPlayer::Impl::InputEnded() const noexcept
{
    return m_inputDone && m_fifo.Empty();
}

/////////////////////////////////////////////////////////////////////////////////
// devices

bool AudioPlayer::Impl::EnsureEnumerator()
{
    if (m_enumerator)
    {
        return true;
    }
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&m_enumerator));

    if (FAILED(hr))
    {
        m_enumerator.Reset();

        if (!m_noDeviceLogged)
        {
            spdlog::error("Audio: no access to the audio devices ({})", HrString(hr));
        }
        return false;
    }
    m_notifications.Attach(new (nothrow) DeviceNotifications(m_wakeEvent.Get()));

    if (m_notifications)
    {
        hr = m_enumerator->RegisterEndpointNotificationCallback(m_notifications.Get());

        if (FAILED(hr))
        {
            spdlog::warn("Audio: no device change notifications ({})", HrString(hr));
            m_notifications.Reset();
        }
    }
    return true;
}

ComPtr<IMMDevice> AudioPlayer::Impl::FindConfiguredDevice()
{
    ComPtr<IMMDevice> device;

    if (!m_configuredId.empty())
    {
        if (SUCCEEDED(m_enumerator->GetDevice(m_configuredId.c_str(), &device)) && IsActive(device.Get()))
        {
            return device;
        }
        return nullptr;
    }
    // an endpoint id, or a device name saved by older versions (waveOut names are cut to 31 characters)
    const wstring wanted = ToWide(m_deviceSetting);

    if (wanted.empty())
    {
        return nullptr;
    }
    if (SUCCEEDED(m_enumerator->GetDevice(wanted.c_str(), &device)) && device)
    {
        m_configuredId = wanted;

        if (IsActive(device.Get()))
        {
            return device;
        }
        return nullptr;
    }
    ComPtr<IMMDeviceCollection> devices;
    UINT count = 0;

    if (FAILED(m_enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &devices)) || FAILED(devices->GetCount(&count)))
    {
        return nullptr;
    }
    ComPtr<IMMDevice> prefixMatch;

    for (UINT i = 0; i < count; ++i)
    {
        ComPtr<IMMDevice> candidate;

        if (FAILED(devices->Item(i, &candidate)))
        {
            continue;
        }
        const wstring name = FriendlyName(candidate.Get());

        if (name.empty())
        {
            continue;
        }
        if (_wcsicmp(name.c_str(), wanted.c_str()) == 0)
        {
            m_configuredId = DeviceId(candidate.Get());
            return candidate;
        }
        if (!prefixMatch && name.size() > wanted.size() && _wcsnicmp(name.c_str(), wanted.c_str(), wanted.size()) == 0)
        {
            prefixMatch = candidate;
        }
    }
    if (prefixMatch)
    {
        m_configuredId = DeviceId(prefixMatch.Get());
    }
    return prefixMatch;
}

ComPtr<IMMDevice> AudioPlayer::Impl::ResolveDevice()
{
    if (!EnsureEnumerator())
    {
        return nullptr;
    }
    if (!m_followDefault)
    {
        ComPtr<IMMDevice> configured = FindConfiguredDevice();

        if (configured)
        {
            return configured;
        }
        // not there (anymore): the default device, until it's back
    }
    ComPtr<IMMDevice> device;

    if (FAILED(m_enumerator->GetDefaultAudioEndpoint(eRender, eMultimedia, &device)))
    {
        // no output device at all
        return nullptr;
    }
    return device;
}

bool AudioPlayer::Impl::OpenDevice()
{
    m_nextOpenTick = GetTickCount64() + ReopenRetryMs;

    ComPtr<IMMDevice> device = ResolveDevice();

    if (device && OpenOn(device.Get()))
    {
        m_noDeviceLogged = false;
        return true;
    }
    // the default device as the last resort
    ComPtr<IMMDevice> fallback;

    if (device && !m_followDefault && m_enumerator &&
        SUCCEEDED(m_enumerator->GetDefaultAudioEndpoint(eRender, eMultimedia, &fallback)) &&
        DeviceId(fallback.Get()) != DeviceId(device.Get()) && OpenOn(fallback.Get()))
    {
        m_noDeviceLogged = false;
        return true;
    }
    if (!m_noDeviceLogged)
    {
        m_noDeviceLogged = true;
        spdlog::warn("Audio: no usable output device, the stream continues silently until there is one");
    }
    return false;
}

bool AudioPlayer::Impl::OpenOn(IMMDevice* device)
{
    CloseDevice();

    try
    {
        const string name = ToUtf8(FriendlyName(device));
        bool ok = false;

        // (a device which has refused the exclusive mode isn't asked again: each attempt stops the other apps' streams)
        const string id = ToUtf8(DeviceId(device));

        if (m_options.exclusive && !Audio::IsExclusiveRefused(id))
        {
            HRESULT reason = S_OK;
            bool refused = false;
            ok = OpenExclusive(device, reason, refused);

            if (!ok)
            {
                spdlog::info("Audio: exclusive mode isn't possible on '{}' for {} ({}), using shared mode",
                    name, Describe(m_format), HrString(reason));

                if (refused)
                {
                    spdlog::warn("Audio: '{}' has refused the exclusive mode after Windows had handed it over (which stops the sound "
                        "of the other apps on it): shared mode on this device from now on", name);
                    Audio::AddExclusiveRefused(id, name);
                }
            }
        }
        if (!ok)
        {
            ok = OpenShared(device);
        }
        if (!ok)
        {
            CloseDevice();
            return false;
        }
        m_device = device;
        m_deviceId = DeviceId(device);
        m_deviceName = name;

        ConfigurePipeline();

        // the first buffer before the start (the FIFO target may have grown with the period)
        WaitForInitialFill();

        if (!Render())
        {
            CloseDevice();
            return false;
        }
        const HRESULT hr = m_client->Start();

        if (FAILED(hr))
        {
            spdlog::error("Audio: can't start '{}' ({})", name, HrString(hr));
            CloseDevice();
            return false;
        }
        m_started = true;
        const double rate = m_deviceFormat.sampleRate;
        string extras;

        if (m_resampler.IsActive())
        {
            extras += ", resampling from " + to_string(m_format.sampleRate) + " Hz";
        }
        if (m_passThroughCapable)
        {
            extras += ", bit-perfect at 100% volume";
        }
        spdlog::info("Audio: playing on '{}', {} mode, {}, buffer {:.1f} ms, period {:.1f} ms, device latency {:.1f} ms{}",
            name, m_exclusive ? "exclusive" : "shared", Describe(m_deviceFormat),
            m_bufferFrames * 1000.0 / rate, m_periodFrames * 1000.0 / rate, m_streamLatency / 10000.0, extras);
        return true;
    }
    catch (const exception& e)
    {
        spdlog::error("Audio: can't open the device: {}", e.what());
    }
    CloseDevice();
    return false;
}

// refused: the device was asked for an exclusive stream (not only for its formats) and didn't give one
bool AudioPlayer::Impl::OpenExclusive(IMMDevice* device, HRESULT& reason, bool& refused)
{
    reason = AUDCLNT_E_UNSUPPORTED_FORMAT;
    refused = false;

    for (const PcmFormat& format : ExclusiveCandidates(m_format))
    {
        for (int extensible = 1; extensible >= 0; --extensible)
        {
            // some older drivers only know the plain WAVEFORMATEX (up to 2 channels)
            if (!extensible && (format.channels > 2 || format.type == SampleType::Int32))
            {
                continue;
            }
            WAVEFORMATEXTENSIBLE wfx = MakeWaveFormat(format, extensible != 0);
            ComPtr<IAudioClient> client;

            HRESULT hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(client.GetAddressOf()));

            if (FAILED(hr))
            {
                reason = hr;
                return false;
            }
            hr = client->IsFormatSupported(AUDCLNT_SHAREMODE_EXCLUSIVE, &wfx.Format, nullptr);

            if (hr != S_OK)
            {
                if (hr == AUDCLNT_E_DEVICE_IN_USE || hr == AUDCLNT_E_EXCLUSIVE_MODE_NOT_ALLOWED)
                {
                    reason = hr;
                    return false;
                }
                continue;
            }
            REFERENCE_TIME defaultPeriod = 0;
            REFERENCE_TIME minPeriod = 0;
            hr = client->GetDevicePeriod(&defaultPeriod, &minPeriod);

            if (FAILED(hr))
            {
                reason = hr;
                continue;
            }
            // the buffer is played in two halves of a period each
            REFERENCE_TIME period = max<REFERENCE_TIME>(minPeriod, static_cast<REFERENCE_TIME>(m_options.bufferMs) * HnsPerSecond / 2000);

            hr = client->Initialize(AUDCLNT_SHAREMODE_EXCLUSIVE, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, period, period, &wfx.Format, nullptr);

            if (hr == AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED)
            {
                // the next aligned period: from the buffer size the driver suggests
                UINT32 frames = 0;
                hr = client->GetBufferSize(&frames);

                if (FAILED(hr) || frames == 0)
                {
                    reason = FAILED(hr) ? hr : AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED;
                    continue;
                }
                period = static_cast<REFERENCE_TIME>(static_cast<double>(HnsPerSecond) * frames / format.sampleRate + 0.5);

                // an IAudioClient can't be initialized twice
                client.Reset();
                hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(client.GetAddressOf()));

                if (FAILED(hr))
                {
                    reason = hr;
                    return false;
                }
                hr = client->Initialize(AUDCLNT_SHAREMODE_EXCLUSIVE, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, period, period, &wfx.Format, nullptr);
            }
            if (FAILED(hr))
            {
                reason = hr;
                spdlog::debug("Audio: exclusive {} failed ({})", Describe(format), HrString(hr));

                if (hr == AUDCLNT_E_DEVICE_IN_USE || hr == AUDCLNT_E_EXCLUSIVE_MODE_NOT_ALLOWED)
                {
                    // (in use by another exclusive stream, or not allowed in the device's properties: nothing
                    // was taken away from the other apps, and it may work later)
                    return false;
                }
                refused = true;
                continue;
            }
            if (FinishOpen(client, format, true, 0))
            {
                refused = false;
                return true;
            }
            refused = true;
            reason = E_FAIL;
        }
    }
    return false;
}

bool AudioPlayer::Impl::OpenShared(IMMDevice* device)
{
    ComPtr<IAudioClient> client;
    HRESULT hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(client.GetAddressOf()));

    if (FAILED(hr))
    {
        spdlog::warn("Audio: can't activate the device ({})", HrString(hr));
        return false;
    }
    WAVEFORMATEX* mix = nullptr;
    hr = client->GetMixFormat(&mix);

    if (FAILED(hr) || !mix)
    {
        spdlog::warn("Audio: the device has no mix format ({})", HrString(hr));
        return false;
    }
    struct CoTaskMemDeleter
    {
        void operator()(void* p) const noexcept
        {
            CoTaskMemFree(p);
        }
    };
    const unique_ptr<WAVEFORMATEX, CoTaskMemDeleter> mixHolder(mix);

    const size_t mixSize = sizeof(WAVEFORMATEX) + (mix->wFormatTag == WAVE_FORMAT_EXTENSIBLE ? mix->cbSize : 0);
    PcmFormat format;

    if (!ParseFmtChunk(reinterpret_cast<const uint8_t*>(mix), mixSize, format))
    {
        spdlog::warn("Audio: unsupported mix format (tag {}, {} bits, {} ch)", mix->wFormatTag, mix->wBitsPerSample, mix->nChannels);
        return false;
    }
    REFERENCE_TIME defaultPeriod = 0;
    REFERENCE_TIME minPeriod = 0;

    if (FAILED(client->GetDevicePeriod(&defaultPeriod, &minPeriod)) || defaultPeriod <= 0)
    {
        defaultPeriod = HnsPerSecond / 100;
    }
    UINT32 periodFrames = static_cast<UINT32>(static_cast<int64_t>(format.sampleRate) * defaultPeriod / HnsPerSecond);

#ifdef __IAudioClient3_INTERFACE_DEFINED__
    // low-latency shared mode (Windows 10): an engine period below the default 10 ms
    if (m_options.bufferMs < 20)
    {
        ComPtr<IAudioClient3> client3;

        if (SUCCEEDED(client.As(&client3)))
        {
            UINT32 defaultFrames = 0;
            UINT32 fundamental = 0;
            UINT32 minFrames = 0;
            UINT32 maxFrames = 0;

            if (SUCCEEDED(client3->GetSharedModeEnginePeriod(mix, &defaultFrames, &fundamental, &minFrames, &maxFrames)) && fundamental)
            {
                UINT32 wanted = static_cast<UINT32>(static_cast<uint64_t>(format.sampleRate) * m_options.bufferMs / 2000);
                wanted = (wanted + fundamental - 1) / fundamental * fundamental;
                wanted = clamp(wanted, minFrames, max(minFrames, maxFrames));

                if (wanted < defaultFrames)
                {
                    hr = client3->InitializeSharedAudioStream(AUDCLNT_STREAMFLAGS_EVENTCALLBACK, wanted, mix, nullptr);

                    if (SUCCEEDED(hr))
                    {
                        return FinishOpen(client, format, false, wanted);
                    }
                    spdlog::debug("Audio: low-latency shared mode failed ({})", HrString(hr));

                    // an IAudioClient can't be initialized twice
                    client3.Reset();
                    client.Reset();
                    hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(client.GetAddressOf()));

                    if (FAILED(hr))
                    {
                        spdlog::warn("Audio: can't activate the device ({})", HrString(hr));
                        return false;
                    }
                }
            }
        }
    }
#endif
    // at least two engine periods: we refill once per period
    const REFERENCE_TIME duration = max<REFERENCE_TIME>(static_cast<REFERENCE_TIME>(m_options.bufferMs) * 10000, 2 * defaultPeriod);
    hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, duration, 0, mix, nullptr);

    if (FAILED(hr))
    {
        spdlog::warn("Audio: can't open the device in shared mode ({})", HrString(hr));
        return false;
    }
    return FinishOpen(client, format, false, periodFrames);
}

bool AudioPlayer::Impl::FinishOpen(const ComPtr<IAudioClient>& client, const PcmFormat& format, bool exclusive, UINT32 periodFrames)
{
    // the event is shared by all devices of the session: forget a signal of the previous one
    ResetEvent(m_audioEvent.Get());

    HRESULT hr = client->SetEventHandle(m_audioEvent.Get());

    if (FAILED(hr))
    {
        spdlog::warn("Audio: SetEventHandle failed ({})", HrString(hr));
        return false;
    }
    UINT32 bufferFrames = 0;
    hr = client->GetBufferSize(&bufferFrames);

    if (FAILED(hr) || bufferFrames == 0)
    {
        spdlog::warn("Audio: GetBufferSize failed ({})", HrString(hr));
        return false;
    }
    REFERENCE_TIME latency = 0;

    if (FAILED(client->GetStreamLatency(&latency)) || latency < 0)
    {
        latency = 0;
    }
    ComPtr<IAudioRenderClient> render;
    hr = client->GetService(IID_PPV_ARGS(&render));

    if (FAILED(hr))
    {
        spdlog::warn("Audio: no render client ({})", HrString(hr));
        return false;
    }
    m_client = client;
    m_render = render;
    m_deviceFormat = format;
    m_exclusive = exclusive;
    m_bufferFrames = bufferFrames;
    m_streamLatency = latency;

    if (exclusive || periodFrames == 0 || periodFrames > bufferFrames)
    {
        // exclusive: each event wants one buffer
        periodFrames = exclusive ? bufferFrames : max<UINT32>(bufferFrames / 2, 1);
    }
    m_periodFrames = periodFrames;
    return true;
}

void AudioPlayer::Impl::ConfigurePipeline()
{
    const PcmFormat& dev = m_deviceFormat;

    m_mixer.Configure(m_format.channels, m_format.channelMask, dev.channels, dev.channelMask);

    if (!m_resampler.Configure(m_format.sampleRate, dev.sampleRate, dev.channels, ChunkFrames))
    {
        throw runtime_error("can't set up the resampler");
    }
    m_resamplerFlushed = false;

    m_gain.Configure(dev.sampleRate, GainRampMs);
    m_gain.Reset(m_blob ? m_blob->GetGain() : 1.f);
    m_envelope.Configure(dev.sampleRate, dev.channels, FadeOutMs, FadeInMs);

    m_mapped.assign(ChunkFrames * dev.channels, 0.f);
    m_out.assign(static_cast<size_t>(m_bufferFrames) * dev.channels, 0.f);

    m_passThroughCapable = dev.IsInteger() && m_format.IsInteger() && dev.sampleRate == m_format.sampleRate &&
        m_mixer.IsSelection() && dev.Bits() >= m_format.Bits();

    // rounding processed audio to 16 or 24 bits: TPDF dither (a float device and 32-bit integers don't need it)
    m_useDither = dev.IsInteger() && dev.Bits() <= 24;

    // the FIFO holds one and a half device periods of input
    const size_t periodIn = static_cast<size_t>(ceil(static_cast<double>(m_periodFrames) * m_format.sampleRate / dev.sampleRate)) + 2;
    SetFifoTarget(periodIn);

    // no event for this long: the device is stuck
    const double bufferMs = m_bufferFrames * 1000.0 / dev.sampleRate;
    m_waitTimeoutMs = static_cast<DWORD>(max(200.0, 8.0 * bufferMs));
}

void AudioPlayer::Impl::CloseDevice() noexcept
{
    if (m_client)
    {
        m_client->Stop();
    }
    m_started = false;
    m_render.Reset();
    m_client.Reset();
    m_device.Reset();
    m_deviceId.clear();
    m_deviceName.clear();
    m_bufferFrames = 0;
    m_envelope.Close();
    m_outputPartNs = 0;
    m_nullTick = 0;
    m_nullCredit = 0.;
}

void AudioPlayer::Impl::HandleDeviceEvents()
{
    if (!m_notifications)
    {
        return;
    }
    const bool defaultChanged = m_notifications->TakeDefaultChanged();
    const bool devicesChanged = m_notifications->TakeDevicesChanged();

    if (!defaultChanged && !devicesChanged)
    {
        return;
    }
    if (!m_client)
    {
        // maybe there's a device now
        m_nextOpenTick = 0;
        return;
    }
    ComPtr<IMMDevice> wanted = ResolveDevice();

    if (!wanted)
    {
        // no device: the current one fails soon, then we wait for one
        return;
    }
    if (DeviceId(wanted.Get()) != m_deviceId || !IsActive(m_device.Get()))
    {
        spdlog::info("Audio: switching to '{}'", ToUtf8(FriendlyName(wanted.Get())));

        if (!OpenOn(wanted.Get()))
        {
            m_nextOpenTick = GetTickCount64() + ReopenRetryMs;
        }
    }
}

bool AudioPlayer::Impl::ResetDeviceBuffer()
{
    HRESULT hr = m_client->Stop();

    if (SUCCEEDED(hr))
    {
        hr = m_client->Reset();
    }
    if (SUCCEEDED(hr) && m_exclusive)
    {
        // exclusive mode starts with a full buffer
        BYTE* data = nullptr;
        hr = m_render->GetBuffer(m_bufferFrames, &data);

        if (SUCCEEDED(hr))
        {
            hr = m_render->ReleaseBuffer(m_bufferFrames, AUDCLNT_BUFFERFLAGS_SILENT);
        }
    }
    if (SUCCEEDED(hr))
    {
        hr = m_client->Start();
    }
    if (FAILED(hr))
    {
        spdlog::warn("Audio: dropping the device buffer failed ({})", HrString(hr));
        return false;
    }
    return true;
}

uint64_t AudioPlayer::Impl::DrainTarget() const noexcept
{
    // silence written after the last sound: the device has played everything
    const double latencyFrames = static_cast<double>(m_streamLatency) * m_deviceFormat.sampleRate / HnsPerSecond;
    return static_cast<uint64_t>(m_bufferFrames) * (m_exclusive ? 2 : 1) + static_cast<uint64_t>(latencyFrames);
}

/////////////////////////////////////////////////////////////////////////////////
// rendering

bool AudioPlayer::Impl::Render()
{
    if (!m_client)
    {
        return true;
    }
    CheckDiscard();

    HRESULT hr = S_OK;
    UINT32 padding = 0;
    UINT32 frames = m_bufferFrames;

    if (!m_exclusive)
    {
        hr = m_client->GetCurrentPadding(&padding);

        if (FAILED(hr))
        {
            spdlog::warn("Audio: '{}' failed ({}), reopening", m_deviceName, HrString(hr));
            return false;
        }
        frames = padding < m_bufferFrames ? m_bufferFrames - padding : 0;
    }
    size_t written = 0;

    if (frames)
    {
        BYTE* data = nullptr;
        hr = m_render->GetBuffer(frames, &data);

        if (hr == AUDCLNT_E_BUFFER_TOO_LARGE)
        {
            // exclusive mode: an event of the previous device
            return true;
        }
        if (FAILED(hr))
        {
            spdlog::warn("Audio: '{}' failed ({}), reopening", m_deviceName, HrString(hr));
            return false;
        }
        written = Produce(data, frames, padding);
        TraceLevel(data, written);

        hr = m_render->ReleaseBuffer(static_cast<UINT32>(written), 0);

        if (FAILED(hr))
        {
            spdlog::warn("Audio: '{}' failed ({}), reopening", m_deviceName, HrString(hr));
            return false;
        }
    }

    // latency: the device queue in front of a new sample, averaged over the coming period
    // (it drains by a period until the next event), the device's own latency and the resampler
    double queued;

    if (m_exclusive)
    {
        queued = 1.5 * m_bufferFrames;
    }
    else
    {
        queued = max(0., static_cast<double>(padding) + static_cast<double>(written) - 0.5 * m_periodFrames);
    }
    const double deviceNs = static_cast<double>(m_streamLatency) * 100.0 + queued * 1e9 / m_deviceFormat.sampleRate;
    const double resamplerNs = m_resampler.BufferedInputFrames() * 1e9 / m_format.sampleRate;

    m_outputPartNs = llround(deviceNs + resamplerNs);
    PublishLatency();
    return true;
}

void AudioPlayer::Impl::RenderNull()
{
    // no device: consume the input in real time, so the producer keeps going
    const ULONGLONG now = GetTickCount64();

    if (!m_nullTick)
    {
        m_nullTick = now;
    }
    const double frames = static_cast<double>(now - m_nullTick) * m_format.sampleRate / 1000.0 + m_nullCredit;
    m_nullTick = now;

    size_t n = static_cast<size_t>(frames);
    m_nullCredit = frames - static_cast<double>(n);

    CheckDiscard();

    while (n)
    {
        const size_t got = PullRaw(m_raw.data(), min(n, ChunkFrames));

        if (!got)
        {
            break;
        }
        n -= got;
    }
    m_outputPartNs = 0;
    PublishLatency();
}

void AudioPlayer::Impl::CheckDiscard()
{
    if (!m_blob)
    {
        return;
    }
    const uint64_t count = m_blob->GetDiscardCount();

    if (count == m_epoch)
    {
        return;
    }
    m_epoch = count;
    ++m_discards;

    // input from before the discard
    while (PcmFifo::Block* block = m_fifo.Front())
    {
        if (block->epoch >= m_epoch)
        {
            break;
        }
        m_fifo.PopFront();
    }
    m_spaceEvent.Set();

    m_resampler.Reset();
    m_resamplerFlushed = false;
    m_dsp.Reset();

    if (!m_client)
    {
        m_envelope.Close();
        return;
    }
    // what the device still holds: played out with a fade, or dropped if it's long
    UINT32 queued = 2 * m_bufferFrames;

    if (!m_exclusive && FAILED(m_client->GetCurrentPadding(&queued)))
    {
        queued = 0;
    }
    if (m_started && queued > m_deviceFormat.sampleRate * DeviceResetMs / 1000.0 && ResetDeviceBuffer())
    {
        m_envelope.Close();
        return;
    }
    m_envelope.BeginFadeOut();
}

// The log tells what Sonora Play hands to the device, whenever it changes (checked every 2 s): sound, or digital
// silence (e.g. while the sender is paused). A noise which is heard while the log says "silence" isn't in the stream:
// it comes from what follows (sound effects of Windows or of another app, the amplifier, the headphones).
void AudioPlayer::Impl::TraceLevel(const BYTE* data, size_t frames) noexcept
{
    const size_t samples = frames * static_cast<size_t>(m_deviceFormat.channels);
    const size_t sampleBytes = BytesPerSample(m_deviceFormat.type);
    float chunk[256];

    for (size_t done = 0; done < samples;)
    {
        const size_t n = min(samples - done, sizeof(chunk) / sizeof(chunk[0]));
        ToFloat(data + done * sampleBytes, m_deviceFormat.type, chunk, n);

        for (size_t i = 0; i < n; ++i)
        {
            m_tracePeak = max(m_tracePeak, fabs(chunk[i]));
        }
        done += n;
    }
    m_traceFrames += frames;

    if (m_traceFrames < 2ull * static_cast<uint64_t>(max<uint32_t>(1, m_deviceFormat.sampleRate)))
    {
        return;
    }
    // (below -80 dBFS: the dither of a 16-bit device, or the tail of a fade)
    const int state = m_tracePeak <= 0.f ? 0 : (m_tracePeak < 1e-4f ? 1 : 2);

    if (state != m_traceState)
    {
        m_traceState = state;

        if (state == 0)
        {
            spdlog::info("Audio: the output is digital silence");
        }
        else
        {
            spdlog::info("Audio: the output {} (peak {:.1f} dBFS)", state == 1 ? "is next to silent" : "has sound",
                20.0 * log10(static_cast<double>(m_tracePeak)));
        }
    }
    m_tracePeak = 0.f;
    m_traceFrames = 0;
}

size_t AudioPlayer::Impl::Produce(BYTE* dst, size_t frames, size_t padding)
{
    const size_t frameBytes = m_deviceFormat.FrameBytes();

    m_gain.SetTarget(m_blob ? m_blob->GetGain() : 1.f);
    m_dsp.Update();

    const bool dspActive = m_dsp.IsActive();

    if (dspActive && !m_dspWasActive)
    {
        // no stale filter state from before it was switched off
        m_dsp.Reset();
    }
    m_dspWasActive = dspActive;

    size_t done = 0;

    // the rest of a fade-out
    if (m_envelope.IsFadingOut())
    {
        const size_t n = m_envelope.RenderFadeOut(m_out.data(), frames);
        WriteFloat(m_out.data(), dst, n);
        done += n;
    }
    // the stream
    if (done < frames && !m_envelope.IsFadingOut())
    {
        size_t n;

        if (m_passThroughCapable && !dspActive && m_gain.IsUnity() && m_envelope.IsOpen())
        {
            n = PassThrough(dst + done * frameBytes, frames - done);
        }
        else
        {
            n = ProduceFloat(m_out.data(), frames - done, dspActive);
            m_envelope.ProcessAudio(m_out.data(), n);
            WriteFloat(m_out.data(), dst + done * frameBytes, n);
        }
        if (n)
        {
            m_drainFrames = 0;
        }
        done += n;
    }
    // Not enough input: as long as the device holds a period (what it takes until the next event),
    // wait for more; otherwise fade out to silence. Exclusive mode always takes a whole buffer.
    if (done < frames)
    {
        const bool ended = InputEnded();

        if (m_exclusive || ended || padding + done < m_periodFrames)
        {
            if (!m_envelope.IsSilent())
            {
                if (!m_envelope.IsFadingOut())
                {
                    m_envelope.BeginFadeOut();

                    if (!ended)
                    {
                        ++m_interruptions;
                    }
                }
                const size_t n = m_envelope.RenderFadeOut(m_out.data(), frames - done);
                WriteFloat(m_out.data(), dst + done * frameBytes, n);
                done += n;
            }
            const size_t silent = frames - done;
            WriteSilence(dst + done * frameBytes, silent);
            done = frames;

            if (ended && m_envelope.IsSilent())
            {
                m_drainFrames += silent;
            }
        }
    }
    return done;
}

size_t AudioPlayer::Impl::ProduceFloat(float* out, size_t frames, bool dspActive)
{
    const int channels = m_deviceFormat.channels;
    size_t produced = 0;

    if (m_resampler.IsActive())
    {
        while (produced < frames)
        {
            produced += m_resampler.Pull(out + produced * channels, frames - produced);

            if (produced >= frames)
            {
                break;
            }
            const size_t need = min({ m_resampler.InputFramesFor(frames - produced), ChunkFrames, m_resampler.FreeInputFrames() });

            if (!need)
            {
                break;
            }
            const size_t got = ReadInput(m_mapped.data(), need, dspActive);

            if (!got)
            {
                if (InputEnded() && !m_resamplerFlushed)
                {
                    // end of the stream: push the last input through the filter
                    m_resamplerFlushed = true;

                    const size_t zeros = min(m_resampler.Taps(), ChunkFrames);
                    fill(m_mapped.begin(), m_mapped.begin() + zeros * channels, 0.f);
                    m_resampler.Push(m_mapped.data(), zeros);
                    continue;
                }
                break;
            }
            m_resampler.Push(m_mapped.data(), got);
        }
    }
    else
    {
        while (produced < frames)
        {
            const size_t got = ReadInput(out + produced * channels, min(frames - produced, ChunkFrames), dspActive);

            if (!got)
            {
                break;
            }
            produced += got;
        }
    }
    m_gain.Apply(out, produced, channels);
    return produced;
}

size_t AudioPlayer::Impl::PassThrough(BYTE* dst, size_t frames)
{
    const PcmFormat& dev = m_deviceFormat;
    const size_t devFrameBytes = dev.FrameBytes();
    const size_t srcFrameBytes = m_format.FrameBytes();
    size_t done = 0;

    while (done < frames)
    {
        const size_t n = PullRaw(m_raw.data(), min(frames - done, ChunkFrames));

        if (!n)
        {
            break;
        }
        CopyInteger(m_raw.data(), m_format.type, m_format.channels, dst + done * devFrameBytes, dev.type, dev.channels, m_mixer.SelectionMap(), n);

        // the last frames, for a fade-out if the audio stops
        const size_t k = min(n, m_envelope.FadeOutFrames());
        ToFloat(m_raw.data() + (n - k) * srcFrameBytes, m_format.type, m_in.data(), k * m_format.channels);
        m_mixer.Process(m_in.data(), m_mapped.data(), k);
        m_envelope.Remember(m_mapped.data(), k);

        done += n;
    }
    return done;
}

size_t AudioPlayer::Impl::ReadInput(float* mapped, size_t frames, bool dspActive)
{
    const size_t got = PullRaw(m_raw.data(), min(frames, ChunkFrames));

    if (!got)
    {
        return 0;
    }
    ToFloat(m_raw.data(), m_format.type, m_in.data(), got * m_format.channels);

    if (dspActive)
    {
        m_dsp.Process(m_in.data(), got);
    }
    m_mixer.Process(m_in.data(), mapped, got);
    return got;
}

size_t AudioPlayer::Impl::PullRaw(uint8_t* dst, size_t maxFrames)
{
    const size_t frameBytes = m_format.FrameBytes();
    size_t frames = 0;
    bool taken = false;

    while (frames < maxFrames)
    {
        PcmFifo::Block* block = m_fifo.Front();

        if (!block)
        {
            break;
        }
        if (block->epoch < m_epoch)
        {
            // from before a discard
            m_fifo.PopFront();
            taken = true;
            continue;
        }
        if (block->epoch > m_epoch)
        {
            // after a discard we haven't handled yet: the next pass does
            break;
        }
        const size_t available = (block->bytes - block->offset) / frameBytes;

        if (!available)
        {
            m_fifo.PopFront();
            taken = true;
            continue;
        }
        const size_t n = min(available, maxFrames - frames);
        memcpy(dst + frames * frameBytes, block->data + block->offset, n * frameBytes);
        m_fifo.Consume(n * frameBytes);
        frames += n;
        taken = true;
    }
    if (taken)
    {
        m_spaceEvent.Set();
    }
    return frames;
}

void AudioPlayer::Impl::WriteFloat(const float* src, BYTE* dst, size_t frames) noexcept
{
    FromFloat(src, dst, m_deviceFormat.type, m_deviceFormat.validBits, frames * m_deviceFormat.channels, m_useDither ? &m_dither : nullptr);
}

void AudioPlayer::Impl::WriteSilence(BYTE* dst, size_t frames) const noexcept
{
    memset(dst, m_deviceFormat.type == SampleType::UInt8 ? 0x80 : 0, frames * m_deviceFormat.FrameBytes());
}

void AudioPlayer::Impl::PublishLatency() noexcept
{
    if (m_blob)
    {
        const double fifoNs = static_cast<double>(m_fifo.QueuedBytes()) * m_nsPerByte;
        m_blob->SetOutputLatencyNs(m_outputPartNs.load() + llround(fifoNs));
    }
}

/////////////////////////////////////////////////////////////////////////////////
// AudioPlayer

AudioPlayer::AudioPlayer(IStream* stream, string device, Audio::OutputOptions options)
    : m_impl(make_unique<Impl>(stream, move(device), options))
{
}

AudioPlayer::~AudioPlayer() = default;

int AudioPlayer::Run() noexcept
{
    return m_impl->Run();
}

/////////////////////////////////////////////////////////////////////////////////
// Audio (the public interface, see audio/PlaySound.h)

namespace Audio
{
    future<int> Play(IStream* stream, string device /*= "default"*/)
    {
        future<int> result;

        if (!stream)
        {
            return result;
        }
        const ComPtr<IStream> ref(stream);
        const OutputOptions options = GetOutputOptions();

        result = async(launch::async, [ref, device, options]() -> int
            {
                int code = -1;

                try
                {
                    // a thread of its own: std::async may run this on a pooled thread,
                    // which would keep the COM apartment and the MMCSS registration
                    thread worker([&code, &ref, &device, &options]() noexcept
                        {
                            try
                            {
                                AudioPlayer player(ref.Get(), device, options);
                                code = player.Run();
                            }
                            catch (const exception& e)
                            {
                                spdlog::error("Audio: {}", e.what());
                                code = -1;
                            }
                            catch (...)
                            {
                                code = -1;
                            }
                        });
                    worker.join();
                }
                catch (const exception& e)
                {
                    spdlog::error("Audio: can't start the playback thread: {}", e.what());
                }
                return code;
            });
        return result;
    }

    future<int> Play(const void* buf, size_t bufsize, string device /*= "default"*/)
    {
        SharedPtr<BlobStream> stream = new BlobStream(bufsize, buf);
        return Play(stream, device);
    }

    future<int> Play(string file_path, string device /*= "default"*/)
    {
        SharedPtr<BlobStream> stream = new BlobStream();
        stream->FromFile(file_path);
        return Play(stream, device);
    }

    map<string, string> ListDevices()
    {
        map<string, string> result;

        try
        {
            // a thread of its own: the caller's COM apartment (e.g. Qt's) stays untouched
            thread worker([&result]() noexcept
                {
                    try
                    {
                        const ComScope com;

                        if (!com.Ok())
                        {
                            return;
                        }
                        ComPtr<IMMDeviceEnumerator> enumerator;
                        ComPtr<IMMDeviceCollection> devices;
                        UINT count = 0;

                        HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator));

                        if (SUCCEEDED(hr))
                        {
                            hr = enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &devices);
                        }
                        if (SUCCEEDED(hr))
                        {
                            hr = devices->GetCount(&count);
                        }
                        if (FAILED(hr))
                        {
                            spdlog::warn("Audio: can't list the output devices ({})", HrString(hr));
                            return;
                        }
                        for (UINT i = 0; i < count; ++i)
                        {
                            ComPtr<IMMDevice> device;

                            if (FAILED(devices->Item(i, &device)))
                            {
                                continue;
                            }
                            const string id = ToUtf8(DeviceId(device.Get()));
                            string name = ToUtf8(FriendlyName(device.Get()));

                            if (!id.empty())
                            {
                                result[id] = name.empty() ? id : move(name);
                            }
                        }
                    }
                    catch (...)
                    {
                    }
                });
            worker.join();
        }
        catch (...)
        {
        }
        return result;
    }
}

