#include <gtest/gtest.h>

#include "InstanceGuard.h"

#include <Windows.h>

#include <atomic>
#include <chrono>
#include <future>
#include <string>
#include <thread>

using namespace std::chrono_literals;

namespace
{
    // (a name of its own for each test and each run)
    std::wstring Name(const wchar_t* test)
    {
        return L"SonoraPlayTest_Instance_" + std::to_wstring(::GetCurrentProcessId()) + L"_" + test;
    }

    // a mutex is owned by a thread: "another instance" is another thread here
    bool AcquireOnAnotherThread(const std::wstring& name, unsigned long waitMs)
    {
        return std::async(std::launch::async, [&name, waitMs]()
            {
                InstanceGuard other(name);
                return other.Acquire(waitMs);
            }).get();
    }
}

TEST(InstanceGuard, TheFirstOneOwnsIt)
{
    InstanceGuard guard(Name(L"first"));
    EXPECT_FALSE(guard.IsOwner());
    EXPECT_TRUE(guard.Acquire());
    EXPECT_TRUE(guard.IsOwner());
    EXPECT_TRUE(guard.Acquire());   // (again: still the owner)
}

TEST(InstanceGuard, TheSecondOneIsKeptOut)
{
    const std::wstring name = Name(L"second");
    InstanceGuard guard(name);
    ASSERT_TRUE(guard.Acquire());

    EXPECT_FALSE(AcquireOnAnotherThread(name, 0));
    EXPECT_FALSE(AcquireOnAnotherThread(name, 100));
}

TEST(InstanceGuard, AnotherNameIsAnotherInstance)
{
    InstanceGuard guard(Name(L"name-a"));
    ASSERT_TRUE(guard.Acquire());
    EXPECT_TRUE(AcquireOnAnotherThread(Name(L"name-b"), 0));
}

TEST(InstanceGuard, FreeAgainAfterRelease)
{
    const std::wstring name = Name(L"release");
    InstanceGuard guard(name);
    ASSERT_TRUE(guard.Acquire());
    guard.Release();
    EXPECT_FALSE(guard.IsOwner());
    EXPECT_TRUE(AcquireOnAnotherThread(name, 0));

    // (and the first one can come back)
    EXPECT_TRUE(guard.Acquire());
}

TEST(InstanceGuard, TheSecondOneWaitsForTheFirstToEnd)
{
    const std::wstring name = Name(L"wait");
    std::promise<void> owned;
    std::atomic_bool ended{ false };

    // the first instance closes after 300 ms
    std::thread first([&]()
        {
            InstanceGuard guard(name);
            EXPECT_TRUE(guard.Acquire());
            owned.set_value();
            std::this_thread::sleep_for(300ms);
            ended = true;
        });
    owned.get_future().wait();

    InstanceGuard second(name);
    EXPECT_FALSE(second.Acquire(0));

    const auto start = std::chrono::steady_clock::now();
    EXPECT_TRUE(second.Acquire(5000));
    EXPECT_TRUE(ended);
    EXPECT_LT(std::chrono::steady_clock::now() - start, 3s);
    first.join();
}

TEST(InstanceGuard, FreeWhenItsOwnerWasKilled)
{
    // a thread which ends without releasing: Windows hands the mutex on as "abandoned"
    const std::wstring name = Name(L"abandoned");
    const HANDLE keep = ::CreateMutexW(nullptr, FALSE, name.c_str());
    ASSERT_NE(keep, nullptr);

    std::thread([&name]()
        {
            const HANDLE mutex = ::OpenMutexW(SYNCHRONIZE, FALSE, name.c_str());
            ASSERT_NE(mutex, nullptr);
            EXPECT_EQ(::WaitForSingleObject(mutex, 0), static_cast<DWORD>(WAIT_OBJECT_0));
            // (no ReleaseMutex)
            ::CloseHandle(mutex);
        }).join();

    InstanceGuard guard(name);
    EXPECT_TRUE(guard.Acquire());
    guard.Release();
    ::CloseHandle(keep);
}
