#pragma once

#include <QString>

//
// The connection details of RaopServer::GetConnectionInfo(), e.g.
// "AirPlay 2 | buffered (TCP) | ALAC 48000 Hz, 24-bit, 2 ch -> 48000 Hz 24-bit | ...", in shorter forms.
//
namespace ConnectionInfo
{
    // "AirPlay 2 | ALAC 48000 Hz, 24-bit, 2 ch -> ..." (the tray tooltip)
    QString Short(const QString& info);

    // "AirPlay 2 · ALAC 48 kHz · 24-bit" (the bit depth for lossless audio only)
    QString Compact(const QString& info);

    // "AirPlay 2" ("AirPlay 1 (RAOP)" -> "AirPlay 1"), empty without a connection
    QString Protocol(const QString& info);

    // "ALAC 48 kHz · 24-bit": Compact() without the protocol
    QString Format(const QString& info);

    // What the sender sends: all of its sound, or the sound of one app (its other sounds stay on the device).
    //
    // AirPlay 2 tells it with the type of its stream, which the sender chooses by itself: "buffered" is the
    // playback of one app, "realtime" is the sound of the whole device.
    // AirPlay 1 has the realtime stream only: the whole device, except for iTunes and Music, which are apps
    // sending their own sound (senderDetails: RaopServer::GetSenderDetails(), e.g. "AirPlay 1, iTunes/12.13 (...)").
    enum class Scope
    {
        Unknown,
        AllSound,
        OneApp
    };
    Scope SoundScope(const QString& info, const QString& senderDetails = {});
}
