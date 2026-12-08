#include "CrashHandler.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <Windows.h>
#include <DbgHelp.h>

#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <vector>

namespace CrashHandler
{
    namespace
    {
        constexpr int KeptDumps = 5;

        // prepared at Install: nothing is allocated while crashing
        wchar_t g_folder[MAX_PATH]{};
        char g_version[32]{};
        std::atomic_bool g_crashing{ false };
        LPTOP_LEVEL_EXCEPTION_FILTER g_previousFilter = nullptr;

        const wchar_t* DescriptionName = L"last-crash.txt";
        constexpr DWORD NoException = 0xE0000001;     // (ours: a report without an exception, e.g. abort())

        struct DumpJob
        {
            HANDLE              file;
            DWORD               threadId;
            EXCEPTION_POINTERS* exception;
            BOOL                result;
        };

        // (on its own thread: the crashed one may have no stack left)
        DWORD WINAPI WriteDump(LPVOID parameter)
        {
            auto* job = static_cast<DumpJob*>(parameter);
            MINIDUMP_EXCEPTION_INFORMATION info{};
            info.ThreadId = job->threadId;
            info.ExceptionPointers = job->exception;
            info.ClientPointers = FALSE;

            const auto type = static_cast<MINIDUMP_TYPE>(MiniDumpNormal | MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules);
            job->result = ::MiniDumpWriteDump(::GetCurrentProcess(), ::GetCurrentProcessId(), job->file, type,
                job->exception ? &info : nullptr, nullptr, nullptr);
            return 0;
        }

        // "SonoraPlay.exe+0x1a2b3c" for an address
        void ModuleAndOffset(const void* address, char* text, size_t size)
        {
            HMODULE module = nullptr;

            if (address && ::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                static_cast<LPCWSTR>(address), &module) && module)
            {
                wchar_t path[MAX_PATH]{};
                ::GetModuleFileNameW(module, path, MAX_PATH);
                const wchar_t* name = wcsrchr(path, L'\\');
                name = name ? name + 1 : path;
                char narrow[MAX_PATH]{};
                ::WideCharToMultiByte(CP_UTF8, 0, name, -1, narrow, MAX_PATH, nullptr, nullptr);
                _snprintf_s(text, size, _TRUNCATE, "%s+0x%llx", narrow,
                    static_cast<unsigned long long>(reinterpret_cast<const char*>(address) - reinterpret_cast<const char*>(module)));
            }
            else
            {
                _snprintf_s(text, size, _TRUNCATE, "0x%p", address);
            }
        }

        // the dump and the description; reason: e.g. "exception 0xC0000005", "abort", "terminate"
        void WriteReport(EXCEPTION_POINTERS* exception, const char* reason)
        {
            if (!g_folder[0] || g_crashing.exchange(true))
            {
                return;
            }
            SYSTEMTIME time{};
            ::GetLocalTime(&time);

            wchar_t dumpName[128]{};
            _snwprintf_s(dumpName, _TRUNCATE, L"SonoraPlay-%S-%04u%02u%02u-%02u%02u%02u.dmp", g_version,
                time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond);
            wchar_t dumpPath[MAX_PATH + 128]{};
            _snwprintf_s(dumpPath, _TRUNCATE, L"%s\\%s", g_folder, dumpName);

            const HANDLE file = ::CreateFileW(dumpPath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            BOOL written = FALSE;

            if (file != INVALID_HANDLE_VALUE)
            {
                DumpJob job{ file, ::GetCurrentThreadId(), exception, FALSE };
                const HANDLE thread = ::CreateThread(nullptr, 0, WriteDump, &job, 0, nullptr);

                if (thread)
                {
                    ::WaitForSingleObject(thread, 60000);
                    ::CloseHandle(thread);
                }
                else
                {
                    WriteDump(&job);
                }
                written = job.result;
                ::CloseHandle(file);

                if (!written)
                {
                    ::DeleteFileW(dumpPath);
                }
            }

            // the description (ASCII, read by the next start)
            char where[MAX_PATH + 32] = "unknown";
            char code[64] = "";

            if (exception && exception->ExceptionRecord && exception->ExceptionRecord->ExceptionCode != NoException)
            {
                ModuleAndOffset(exception->ExceptionRecord->ExceptionAddress, where, sizeof(where));
                _snprintf_s(code, _TRUNCATE, "exception 0x%08lX", exception->ExceptionRecord->ExceptionCode);
            }
            char dumpNarrow[128]{};
            ::WideCharToMultiByte(CP_UTF8, 0, dumpName, -1, dumpNarrow, sizeof(dumpNarrow), nullptr, nullptr);

            char text[1024]{};
            _snprintf_s(text, _TRUNCATE,
                "Sonora Play %s crashed on %04u-%02u-%02u %02u:%02u:%02u\r\nReason: %s\r\nWhere: %s\r\nThread: %lu\r\nReport file: %s\r\n",
                g_version, time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond,
                code[0] ? code : reason, where, ::GetCurrentThreadId(), written ? dumpNarrow : "none");

            wchar_t descriptionPath[MAX_PATH + 32]{};
            _snwprintf_s(descriptionPath, _TRUNCATE, L"%s\\%s", g_folder, DescriptionName);
            const HANDLE description = ::CreateFileW(descriptionPath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);

            if (description != INVALID_HANDLE_VALUE)
            {
                DWORD bytes = 0;
                ::WriteFile(description, text, static_cast<DWORD>(strlen(text)), &bytes, nullptr);
                ::CloseHandle(description);
            }
        }

        // the report without an exception record: the current context of this thread
        void WriteReportHere(const char* reason)
        {
            CONTEXT context{};
            ::RtlCaptureContext(&context);
            EXCEPTION_RECORD record{};
            record.ExceptionCode = NoException;
#if defined(_M_X64)
            record.ExceptionAddress = reinterpret_cast<PVOID>(context.Rip);
#elif defined(_M_ARM64)
            record.ExceptionAddress = reinterpret_cast<PVOID>(context.Pc);
#endif
            EXCEPTION_POINTERS pointers{ &record, &context };
            WriteReport(&pointers, reason);
        }

        LONG WINAPI OnUnhandledException(EXCEPTION_POINTERS* exception)
        {
            WriteReport(exception, "unhandled exception");
            // (Windows Error Reporting and debuggers still get it)
            return g_previousFilter ? g_previousFilter(exception) : EXCEPTION_CONTINUE_SEARCH;
        }

        void OnTerminate()
        {
            WriteReportHere("std::terminate");
            ::TerminateProcess(::GetCurrentProcess(), 3);
        }

        void OnAbort(int)
        {
            WriteReportHere("abort");
            ::TerminateProcess(::GetCurrentProcess(), 3);
        }

        void OnPureCall()
        {
            WriteReportHere("pure virtual call");
            ::TerminateProcess(::GetCurrentProcess(), 3);
        }

        void OnInvalidParameter(const wchar_t*, const wchar_t*, const wchar_t*, unsigned int, uintptr_t)
        {
            WriteReportHere("invalid CRT parameter");
            ::TerminateProcess(::GetCurrentProcess(), STATUS_INVALID_CRUNTIME_PARAMETER);
        }

        // only the newest reports are kept
        void RemoveOldDumps(const QString& folder)
        {
            QDir dir(folder);
            const QFileInfoList dumps = dir.entryInfoList({ QStringLiteral("SonoraPlay-*.dmp") }, QDir::Files, QDir::Time);

            for (qsizetype i = KeptDumps; i < dumps.size(); ++i)
            {
                QFile::remove(dumps[i].absoluteFilePath());
            }
        }
    }

    void Install(const std::wstring& folder, const char* version)
    {
        if (folder.empty() || folder.size() >= MAX_PATH - 64)
        {
            return;
        }
        ::CreateDirectoryW(folder.c_str(), nullptr);
        wcsncpy_s(g_folder, folder.c_str(), _TRUNCATE);
        strncpy_s(g_version, version ? version : "?", _TRUNCATE);

        RemoveOldDumps(QString::fromStdWString(folder));

        // (dbghelp is loaded now, not while crashing)
        ::LoadLibraryW(L"dbghelp.dll");

        g_previousFilter = ::SetUnhandledExceptionFilter(OnUnhandledException);
        std::set_terminate(OnTerminate);
        std::signal(SIGABRT, OnAbort);
        _set_purecall_handler(OnPureCall);
        _set_invalid_parameter_handler(OnInvalidParameter);
    }

    QString Folder()
    {
        return g_folder[0] ? QString::fromWCharArray(g_folder) : QString{};
    }

    QString TakeLastCrash()
    {
        if (!g_folder[0])
        {
            return {};
        }
        const QString path = QDir(Folder()).filePath(QString::fromWCharArray(DescriptionName));
        QFile file(path);

        if (!file.open(QIODevice::ReadOnly))
        {
            return {};
        }
        const QString text = QString::fromUtf8(file.read(4096)).trimmed();
        file.close();

        // reported once: the next start doesn't ask again
        const QString reported = QDir(Folder()).filePath(QStringLiteral("last-crash.reported.txt"));
        QFile::remove(reported);
        QFile::rename(path, reported);
        return text;
    }

    void WriteTestReport()
    {
        WriteReportHere("test");
        g_crashing = false;
    }
}
