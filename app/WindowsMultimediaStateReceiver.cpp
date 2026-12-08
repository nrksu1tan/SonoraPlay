#include "WindowsMultimediaStateReceiver.h"
#include "IMultimediaStateProvider.h"
#include <spdlog/spdlog.h>
#include <systemmediatransportcontrolsinterop.h>
#include <time.h>

#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Storage.h>

#include "libutils.h"

using namespace std;
using namespace literals;

using winrt::Windows::Media::MediaPlaybackStatus;
using winrt::Windows::Media::SystemMediaTransportControls;
using winrt::Windows::Media::SystemMediaTransportControlsButton;
using winrt::Windows::Media::SystemMediaTransportControlsButtonPressedEventArgs;
using winrt::Windows::Storage::Streams::DataWriter;
using winrt::Windows::Storage::Streams::InMemoryRandomAccessStream;
using winrt::Windows::Storage::Streams::RandomAccessStreamReference;

namespace
{
    // winrt::hresult_error does *not* derive from std::exception
    void LogWinRtError(const char* what, const winrt::hresult_error& e) noexcept
    {
        try
        {
            spdlog::error("{}: 0x{:08X} {}", what, static_cast<uint32_t>(e.code().value), winrt::to_string(e.message()));
        }
        catch (...)
        {
        }
    }

    void LogError(const char* what, const char* reason) noexcept
    {
        try
        {
            spdlog::error("{}: {}", what, reason ? reason : "unknown error");
        }
        catch (...)
        {
        }
    }
}

MultimediaStateReceiver::MultimediaStateReceiver(bool enabledByConfig)
    : m_enabledByConfig{ enabledByConfig }
{
}

MultimediaStateReceiver::~MultimediaStateReceiver()
{
    Stop();
}

void MultimediaStateReceiver::Configure(bool enable) noexcept
{
    if (m_enabledByConfig != enable)
    {
        m_enabledByConfig = enable;

        if (enable)
        {
            Start();
        }
        else
        {
            Stop();
        }
    }
}

void MultimediaStateReceiver::Initialize(IMultimediaStateProvider* provider, QObject*, NativeWindowHandle nativeWindowHandle) noexcept
{
    assert(provider);
    swap(m_provider, provider);
    swap(m_windowHandle, nativeWindowHandle);

    if (m_enabledByConfig)
    {
        Start();
    }
}

bool MultimediaStateReceiver::IsActive() const noexcept
{
    return m_active;
}

void MultimediaStateReceiver::Start() noexcept
{
    try
    {
        unique_lock<mutex> guard{ m_mtx };

        if (!m_thread.joinable())
        {
            if (!m_provider)
            {
                // not initialized (yet) or cleaned up already
                return;
            }
            shared_ptr<promise<HRESULT>> promiseInitializedOk = make_shared<promise<HRESULT>>();
            auto initializedOk = promiseInitializedOk->get_future();
            m_stop = false;

            // Any exception escaping this (noexcept) thread function would terminate the app.
            // Keep in mind: winrt::hresult_error does *not* derive from std::exception, it is thrown e.g.
            // on Windows "N" editions without the media features, by Update() or by the thumbnail stream.
            auto t = thread([this, promiseInitializedOk = move(promiseInitializedOk)]() noexcept {
                bool startResultSignaled = false;

                const auto signalStartResult = [&startResultSignaled, &promiseInitializedOk](HRESULT result) noexcept
                {
                    if (!startResultSignaled)
                    {
                        startResultSignaled = true;

                        try
                        {
                            promiseInitializedOk->set_value(result);
                        }
                        catch (...)
                        {
                        }
                    }
                };

                try
                {
                    // The SMTC objects are agile and their events are raised on background threads.
                    // So a multi-threaded apartment does the job (a single-threaded apartment would need a message pump).
                    winrt::init_apartment(winrt::apartment_type::multi_threaded);
                }
                catch (const winrt::hresult_error& e)
                {
                    LogWinRtError("failed to initialize apartment of MultimediaStateReceiver", e);
                    signalStartResult(FAILED(e.code().value) ? e.code().value : E_FAIL);
                    return;
                }
                catch (...)
                {
                    LogError("failed to initialize apartment of MultimediaStateReceiver", nullptr);
                    signalStartResult(E_FAIL);
                    return;
                }
                const ScopeContext cleanupApartment([]{
                    winrt::uninit_apartment();
                });

                SystemMediaTransportControls smtc{nullptr};
                HRESULT hr = E_FAIL;

                // note: ScopeContext swallows exceptions thrown by the cleanup function
                const ScopeContext cleanupSmtc([&smtc]{
                    if (smtc)
                    {
                        const ScopeContext release([&smtc] {
                            smtc = nullptr;
                        });
                        smtc.DisplayUpdater().ClearAll();
                        smtc.IsEnabled(false);
                    }
                });

                try
                {
                    {
                        auto activationFactory = winrt::get_activation_factory<
                            SystemMediaTransportControls,
                            ISystemMediaTransportControlsInterop>();

                        hr = activationFactory->GetForWindow(
                            reinterpret_cast<HWND>(m_windowHandle), winrt::guid_of<SystemMediaTransportControls>(),
                            winrt::put_abi(smtc));

                        if (FAILED(hr) || !smtc)
                        {
                           throw runtime_error("failed to activate SystemMediaTransportControls");
                        }
                    }
                    // shared with the event handler: a handler, which is running while we remove it,
                    // must not touch the locals of this (possibly finished) thread
                    const auto lastPlayPauseButtonPressPtr = make_shared<atomic_int64_t>(0);
                    atomic_int64_t& lastPlayPauseButtonPress = *lastPlayPauseButtonPressPtr;

                    smtc.IsStopEnabled(false);

                    auto token = smtc.ButtonPressed([this, lastPlayPauseButtonPressPtr](const SystemMediaTransportControls& sender,
                        const SystemMediaTransportControlsButtonPressedEventArgs& args)
                        {
                            // raised on a background thread
                            try
                            {
                                using Button = SystemMediaTransportControlsButton;

                                IMultimediaStateProvider* provider = m_provider;

                                if (!provider)
                                {
                                    return;
                                }
                                const auto button = args.Button();

                                switch (button)
                                {
                                    case Button::Pause:
                                    case Button::Play:
                                    {
                                        *lastPlayPauseButtonPressPtr = ::time(nullptr);
                                        provider->PlayPause();
                                        sender.IsPlayEnabled(button == Button::Pause);
                                        sender.IsPauseEnabled(button == Button::Play);
                                        sender.PlaybackStatus(button == Button::Play ? MediaPlaybackStatus::Playing : MediaPlaybackStatus::Paused);

                                        // the worker checks after 3 seconds whether the sender has followed
                                        {
                                            const lock_guard<mutex> guard(m_mtx);
                                            m_work = true;
                                        }
                                        m_cv.notify_all();
                                    }
                                    break;

                                    case Button::Next:
                                    {
                                        provider->SkipNext();
                                    }
                                    break;

                                    case Button::Previous:
                                    {
                                        provider->SkipPrevious();
                                    }
                                    break;

                                    default:
                                    break;
                                }
                            }
                            catch (const winrt::hresult_error& e)
                            {
                                LogWinRtError("failed to handle SMTC button", e);
                            }
                            catch (const exception& e)
                            {
                                LogError("failed to handle SMTC button", e.what());
                            }
                            catch (...)
                            {
                                LogError("failed to handle SMTC button", nullptr);
                            }
                        });

                    const ScopeContext cleanupButtonHandler([&smtc, &token]() {
                        // remove event handler
                        smtc.ButtonPressed(token);
                    });

                    // signal success *before* locking m_mtx (Start() holds it while waiting for us)
                    signalStartResult(S_OK);

                    unique_lock<mutex> guard{ m_mtx };

                    bool prevIsEnabled = m_isEnabled;
                    bool prevIsPlaying = m_isPlaying;
                    bool prevHasSession = m_hasSession;
                    wstring prevTrack;
                    wstring prevArtist;
                    wstring prevAlbum;
                    vector<unsigned char> prevArt;

                    // The media overlay shows us while a sender is connected (AirPlay 1 or 2), or while it
                    // can be remote controlled. The buttons only work, if it can be remote controlled.
                    const auto applyControlState = [&smtc](bool isEnabled, bool isPlaying, bool hasSession)
                    {
                        smtc.IsPlayEnabled(isEnabled && !isPlaying);
                        smtc.IsPauseEnabled(isEnabled && isPlaying);
                        smtc.IsPreviousEnabled(isEnabled);
                        smtc.IsNextEnabled(isEnabled);
                        smtc.PlaybackStatus(isPlaying ? MediaPlaybackStatus::Playing :
                            (isEnabled || hasSession ? MediaPlaybackStatus::Paused : MediaPlaybackStatus::Stopped));

                        smtc.IsEnabled(isEnabled || hasSession);
                    };
                    applyControlState(m_isEnabled, m_isPlaying, m_hasSession);

                    if (m_hasSession)
                    {
                        // show the track info of the running session
                        m_hasNewTrackInfo = true;
                        m_work = true;
                    }

                    // now we're up and running
                    m_active = true;

                    const ScopeContext resetActive([this] {
                        m_active = false;
                    });

                    while (!m_stop)
                    {
                        const auto pred = [this]() noexcept { return m_stop || m_work; };

                        if (lastPlayPauseButtonPress == 0)
                        {
                            m_cv.wait(guard, pred);
                        }
                        else
                        {
                            m_cv.wait_for(guard, 1s, pred);
                        }
                        if (m_stop)
                        {
                            // stop request -> exit
                            return;
                        }
                        if (m_work)
                        {
                            // acknowledge work flag
                            m_work = false;
                        }

                        // capture state and unlock
                        const bool isEnabled = m_isEnabled;
                        const bool isPlaying = m_isPlaying;
                        const bool hasSession = m_hasSession;
                        bool hasNewTrackInfo = m_hasNewTrackInfo;

                        if (hasNewTrackInfo)
                        {
                            // acknowledge track info flag
                            m_hasNewTrackInfo = false;
                        }
                        guard.unlock();

                        const bool sessionChanged = hasSession != prevHasSession;

                        // handle state of multimedia controls
                        // (after a Play/Pause button press, the sender gets 3 seconds to follow)
                        if (sessionChanged || lastPlayPauseButtonPress == 0 || (::time(nullptr)-lastPlayPauseButtonPress) >= 3)
                        {
                            // (after a button press the overlay shows what was asked for: the real state is
                            // applied again, also if the sender has ignored the command)
                            const bool afterButtonPress = lastPlayPauseButtonPress != 0;
                            lastPlayPauseButtonPress = 0;

                            if (afterButtonPress || sessionChanged || prevIsEnabled != isEnabled || prevIsPlaying != isPlaying)
                            {
                                spdlog::debug("SystemMediaTransportControls changes enabled to {}, playing to {} and session to {}",
                                    isEnabled, isPlaying, hasSession);

                                applyControlState(isEnabled, isPlaying, hasSession);

                                prevIsEnabled = isEnabled;
                                prevIsPlaying = isPlaying;
                            }
                        }

                        if (sessionChanged)
                        {
                            prevHasSession = hasSession;

                            if (hasSession)
                            {
                                // the track info may have arrived before the session has been reported
                                hasNewTrackInfo = true;
                            }
                            else
                            {
                                // the sender has gone: no stale track info in the media overlay
                                try
                                {
                                    auto updater = smtc.DisplayUpdater();
                                    updater.ClearAll();
                                    updater.Update();
                                }
                                catch (const winrt::hresult_error& e)
                                {
                                    LogWinRtError("failed to clear smtc track info", e);
                                }
                                prevTrack.clear();
                                prevArtist.clear();
                                prevAlbum.clear();
                                prevArt.clear();
                            }
                        }

                        // handle track info (shown while a sender is connected)
                        if (hasNewTrackInfo && hasSession && m_provider)
                        {
                            try
                            {
                                wstring track;
                                wstring album;
                                wstring artist;
                                vector<unsigned char> art;

                                if (m_provider->GetTrackInfo(track, album, artist, art))
                                {
                                    auto updater = smtc.DisplayUpdater();
                                    updater.Type(winrt::Windows::Media::MediaPlaybackType::Music);

                                    auto musicProperties = updater.MusicProperties();
                                    bool commitUpdate = false;

                                    if (track != prevTrack)
                                    {
                                        musicProperties.Title(winrt::hstring(track));
                                        swap(track, prevTrack);
                                        commitUpdate = true;
                                    }

                                    if (artist != prevArtist)
                                    {
                                        musicProperties.Artist(winrt::hstring(artist));
                                        swap(artist, prevArtist);
                                        commitUpdate = true;
                                    }

                                    if (album != prevAlbum)
                                    {
                                        musicProperties.AlbumTitle(winrt::hstring(album));
                                        swap(album, prevAlbum);
                                        commitUpdate = true;
                                    }

                                    if (art != prevArt)
                                    {
                                        try
                                        {
                                            if (art.empty())
                                            {
                                                updater.Thumbnail(nullptr);
                                                swap(art, prevArt);
                                                commitUpdate = true;
                                            }
                                            else
                                            {
                                                InMemoryRandomAccessStream thumbnailStream;
                                                DataWriter writer(thumbnailStream);

                                                // blocking on async operations is fine in a multi-threaded apartment
                                                writer.WriteBytes(winrt::array_view<const uint8_t>(art.data(), art.data() + art.size()));
                                                writer.StoreAsync().get();
                                                const bool stored = writer.FlushAsync().get();

                                                writer.DetachStream();
                                                thumbnailStream.Seek(0);

                                                if (stored)
                                                {
                                                    const auto thumbnail = RandomAccessStreamReference::CreateFromStream(thumbnailStream);
                                                    updater.Thumbnail(thumbnail);
                                                    swap(art, prevArt);
                                                    commitUpdate = true;
                                                }
                                                else
                                                {
                                                    spdlog::error("could not store smtc thumbnail to stream");
                                                }
                                            }
                                        }
                                        catch (const winrt::hresult_error& e)
                                        {
                                            LogWinRtError("failed to set smtc thumbnail", e);
                                        }
                                        catch (const exception& e)
                                        {
                                            LogError("failed to set smtc thumbnail", e.what());
                                        }
                                    }

                                    if (commitUpdate)
                                    {
                                        updater.Update();
                                    }
                                }
                            }
                            catch (const winrt::hresult_error& e)
                            {
                                LogWinRtError("failed to set smtc track info", e);
                            }
                            catch (const exception& e)
                            {
                                LogError("failed to set smtc track info", e.what());
                            }
                        }

                        // lock before we enter the loop again
                        guard.lock();
                   }
                }
                catch (const winrt::hresult_error& e)
                {
                    // degrade gracefully: the system integrated media control is just not available
                    LogWinRtError("SystemMediaTransportControls are not available", e);
                    signalStartResult(FAILED(e.code().value) ? e.code().value : E_FAIL);
                }
                catch (const exception& e)
                {
                    LogError("SystemMediaTransportControls are not available", e.what());
                    signalStartResult(FAILED(hr) ? hr : E_FAIL);
                }
                catch (...)
                {
                    LogError("SystemMediaTransportControls are not available", nullptr);
                    signalStartResult(FAILED(hr) ? hr : E_FAIL);
                }
                // make sure the starter never waits forever
                signalStartResult(E_FAIL);
            });

            const HRESULT hr = initializedOk.get();

            if (FAILED(hr))
            {
                m_stop = true;
                m_cv.notify_all();
                guard.unlock();
                t.join();
                char buf[256];
                sprintf_s(buf, 256, "error 0x%lx", hr);
                throw runtime_error(buf);
            }
            else
            {
                swap(m_thread, t);
                spdlog::info("succeeded to start MultimediaStateReceiver's SystemMediaTransportControls");
            }
        }
    }
    catch (const exception& e)
    {
         LogError("failed to start MultimediaStateReceiver's SystemMediaTransportControls", e.what());
    }
    catch (...)
    {
         LogError("failed to start MultimediaStateReceiver's SystemMediaTransportControls", nullptr);
    }
}

void MultimediaStateReceiver::Stop() noexcept
{
    thread t;
    {
        const lock_guard<mutex> guard{ m_mtx };

        if (m_thread.joinable())
        {
            swap(m_thread, t);
            m_stop = true;
            m_cv.notify_all();
        }
    }
    if (t.joinable())
    {
        try
        {
            t.join();
            spdlog::info("succeeded to cleanup MultimediaStateReceiver's SystemMediaTransportControls");
        }
        catch (...)
        {
        }
    }
    m_active = false;
}

void MultimediaStateReceiver::Cleanup() noexcept
{
    Stop();
    m_provider = nullptr;
    m_windowHandle = NativeWindowHandle{};
}

void MultimediaStateReceiver::OnUpdatePlayState(bool isPlaying) noexcept
{
    if (!m_stop)
    {
        const lock_guard<mutex> guard{ m_mtx };

        if (m_thread.joinable())
        {
            if (isPlaying != m_isPlaying)
            {
                m_isPlaying = isPlaying;
                m_work = true;
                m_cv.notify_all();
            }
        }
    }
}

void MultimediaStateReceiver::OnUpdateMMState(bool isEnabled) noexcept
{
    if (!m_stop)
    {
        const lock_guard<mutex> guard{ m_mtx };

        if (m_thread.joinable())
        {
            if (isEnabled != m_isEnabled)
            {
                m_isEnabled = isEnabled;
                m_work = true;
                m_cv.notify_all();
            }
        }
    }
}


void MultimediaStateReceiver::OnUpdateTrackInfo() noexcept
{
    if (!m_stop)
    {
        const lock_guard<mutex> guard{ m_mtx };

        // indicate new track info
        m_hasNewTrackInfo = true;
        m_work = true;
        m_cv.notify_all();
    }
}

void MultimediaStateReceiver::OnUpdateVolume(double) noexcept
{
    // not implemented
}

void MultimediaStateReceiver::OnUpdateSessionState(bool hasSession) noexcept
{
    try
    {
        // (kept even if SMTC isn't running: it's picked up by the next Start())
        const lock_guard<mutex> guard{ m_mtx };

        if (hasSession != m_hasSession)
        {
            m_hasSession = hasSession;
            m_work = true;
            m_cv.notify_all();
        }
    }
    catch (...)
    {
    }
}
