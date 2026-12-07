#pragma once

using NativeWindowHandle = void*;
class IMultimediaStateProvider;
class QObject;

class IMultimediaStateReceiver
{
public:
    virtual ~IMultimediaStateReceiver() = default;

    virtual void Configure(bool enable) noexcept = 0;
    virtual void Initialize(IMultimediaStateProvider* provider, QObject* parent, NativeWindowHandle nativeWindowHandle) noexcept = 0;
    virtual void Cleanup() noexcept = 0;
    virtual void OnUpdatePlayState(bool isPlaying) noexcept = 0;
    virtual void OnUpdateMMState(bool isEnabled) noexcept = 0;
    virtual void OnUpdateTrackInfo() noexcept = 0;
    virtual void OnUpdateVolume(double v) noexcept = 0;

    // a sender is connected (AirPlay 1 or 2): its track info is shown by the system,
    // and cleared when the session ends (thread-safe)
    virtual void OnUpdateSessionState(bool hasSession) noexcept = 0;

    // true while the system media integration is up and running
    // (on Windows the media keys are routed to us via SMTC then)
    virtual bool IsActive() const noexcept = 0;
};
