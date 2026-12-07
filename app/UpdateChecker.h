#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

//
// Looks for a new release of Sonora Play on GitHub: the redirect of https://github.com/<owner>/<repo>/releases/latest,
// or the API (https://api.github.com/repos/<owner>/<repo>/releases/latest) if that doesn't work.
// Checks shortly after the start and then once a day, plus on request. Runs on its own thread and never blocks the caller;
// network errors are just reported. Nothing but the request itself (User-Agent "SonoraPlay") is sent.
//
class UpdateChecker
{
public:
    enum class Status
    {
        UpToDate,
        UpdateAvailable,
        NoRelease,      // nothing published yet
        Failed
    };

    struct Result
    {
        Status      status{ Status::Failed };
        std::string latestVersion;      // e.g. "1.2.0" (without the "v")
        std::string releaseUrl;         // page of the release
        bool        manual{ false };    // requested by CheckNow()
    };

    // called on the checker's thread
    using Callback = std::function<void(const Result& result)>;

    UpdateChecker(std::string currentVersion, Callback callback);
    ~UpdateChecker();

    UpdateChecker(const UpdateChecker&) = delete;
    UpdateChecker& operator=(const UpdateChecker&) = delete;

    // automatic checks: the first one shortly after this call, then once a day
    void SetAutomatic(bool enabled);

    // checks right away, the callback is always called
    void CheckNow();

    // cancels a running request and joins the thread; no callback afterwards
    void Stop() noexcept;

    // compares "1.2.3" style versions (a leading 'v' and a "-suffix" are ignored): <0, 0, >0
    static int CompareVersions(const std::string& a, const std::string& b);

private:
    void Run() noexcept;
    Result Check(bool manual);
    bool CheckReleasePage(Result& result);
    void SetLatestRelease(Result& result, std::string tag, const std::string& url) const;
    // a GET over https; without followRedirects, a redirect is returned with its location (and no body)
    bool Fetch(const wchar_t* host, const wchar_t* path, const wchar_t* headers, bool followRedirects,
        std::string& body, unsigned long& httpStatus, std::string& location);

private:
    const std::string                       m_currentVersion;
    const Callback                          m_callback;
    std::mutex                              m_mtx;
    std::condition_variable                 m_cv;
    bool                                    m_stop{ false };
    bool                                    m_automatic{ false };
    bool                                    m_manualRequest{ false };
    std::chrono::steady_clock::time_point   m_nextAutomaticCheck{};
    void*                                   m_request{ nullptr };   // HINTERNET of the running request (guarded by m_mtx)
    std::thread                             m_thread;
};
