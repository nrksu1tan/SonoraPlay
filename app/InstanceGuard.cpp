#include "InstanceGuard.h"

#include <Windows.h>

InstanceGuard::InstanceGuard(const std::wstring& name)
    : m_mutex{ ::CreateMutexW(nullptr, FALSE, name.c_str()) }
{
}

InstanceGuard::~InstanceGuard()
{
    Release();

    if (m_mutex)
    {
        ::CloseHandle(static_cast<HANDLE>(m_mutex));
    }
}

bool InstanceGuard::Acquire(unsigned long waitMs) noexcept
{
    if (m_owner)
    {
        return true;
    }
    if (!m_mutex)
    {
        // (no mutex at all, which doesn't happen: the app isn't kept from starting)
        return true;
    }
    // (abandoned: its owner has ended without releasing it, e.g. it was killed)
    const DWORD result = ::WaitForSingleObject(static_cast<HANDLE>(m_mutex), waitMs);
    m_owner = result == WAIT_OBJECT_0 || result == WAIT_ABANDONED;
    return m_owner;
}

void InstanceGuard::Release() noexcept
{
    if (m_owner && m_mutex)
    {
        ::ReleaseMutex(static_cast<HANDLE>(m_mutex));
    }
    m_owner = false;
}

bool InstanceGuard::IsOwner() const noexcept
{
    return m_owner;
}
