#pragma once

#include <string>

//
// Only one Sonora Play per AirPlay identity.
//
// The running instance owns a named mutex as long as it lives: from its start, before it can take the "show"
// command of a second start, until its very end, when it takes none any more. A second start which can't hand over
// to the running one therefore waits for it to end instead of running next to it (two receivers with the same
// identity confuse the senders, and both would write the same settings and log).
//
// Windows releases the mutex when the process ends, however it ends.
// Acquire() and Release() belong to one thread (a mutex is owned by a thread).
//
class InstanceGuard
{
public:
    // name: without backslashes (a mutex of this session)
    explicit InstanceGuard(const std::wstring& name);
    ~InstanceGuard();

    InstanceGuard(const InstanceGuard&) = delete;
    InstanceGuard& operator=(const InstanceGuard&) = delete;

    // true: this is the only instance (from now on). waitMs: how long to wait for another one to end.
    bool Acquire(unsigned long waitMs = 0) noexcept;

    void Release() noexcept;

    bool IsOwner() const noexcept;

private:
    void*   m_mutex{ nullptr };
    bool    m_owner{ false };
};
