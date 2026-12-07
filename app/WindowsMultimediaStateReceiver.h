#pragma once

#include "LayerCake.h"
#include "IMultimediaStateReceiver.h"

#include <thread>
#include <mutex>
#include <condition_variable>
#include <future>
#include <atomic>

class MultimediaStateReceiver
    : public IMultimediaStateReceiver
{
private:
    std::mutex                  m_mtx;
    std::atomic_bool            m_stop{ true };
    std::atomic_bool            m_work{ false };
    std::atomic_bool            m_enabledByConfig;
    std::atomic_bool            m_active{ false };
    bool                        m_isPlaying{ false };
    bool                        m_isEnabled{ false };
    bool                        m_hasSession{ false };      // kept while the SMTC thread isn't running
    bool                        m_hasNewTrackInfo{ false };
    std::condition_variable     m_cv;
    std::thread                 m_thread;
    IMultimediaStateProvider*   m_provider{ nullptr };
    NativeWindowHandle          m_windowHandle{};

public:
    MultimediaStateReceiver(bool enabledByConfig);
    ~MultimediaStateReceiver();

    MultimediaStateReceiver(const MultimediaStateReceiver&) = delete;
    MultimediaStateReceiver& operator=(const MultimediaStateReceiver&) = delete;

    // implementation
    void Configure(bool enable) noexcept override;
    void Initialize(IMultimediaStateProvider* provider, QObject* parent, NativeWindowHandle nativeWindowHandle) noexcept override;
    void Cleanup() noexcept override;
    void OnUpdatePlayState(bool isPlaying) noexcept override;
    void OnUpdateMMState(bool isEnabled) noexcept override;
    void OnUpdateTrackInfo() noexcept override;
    void OnUpdateVolume(double v) noexcept override;
    void OnUpdateSessionState(bool hasSession) noexcept override;

    // true, while the SystemMediaTransportControls are up and running
    // (in that case Windows routes the media keys to us via SMTC)
    bool IsActive() const noexcept override;

private:
    void Start() noexcept;
    void Stop() noexcept;
};
