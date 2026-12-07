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
}
