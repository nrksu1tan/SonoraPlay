#pragma once

#include <cstdio>
#include <ctype.h>
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <memory.h>
#include <locale>
#include <chrono>
#include <string>
#include <codecvt>
#include <memory>
#include <atomic>
#include <vector>
#include <mutex>
#include <shared_mutex>
#include <list>
#include <map>
#include <functional>
#include <future>
#include <thread>
#include <condition_variable>
#include <optional>
#include <cmath>

#define WIN32_LEAN_AND_MEAN 1

#include <windows.h>
#include <objidl.h>
#include <ocidl.h>

typedef VARIANT* PVARIANT;
typedef const VARIANT* PCVARIANT;

#ifndef CONST
#define CONST               const
#endif

#ifndef LOWORD
#define LOWORD(_dw)     ((WORD)((_dw) & 0xffff))
#endif
#ifndef HIWORD
#define HIWORD(_dw)     ((WORD)(((_dw) >> 16) & 0xffff))
#endif
#ifndef LODWORD
#define LODWORD(_qw)    ((uint32_t)(_qw))
#endif
#ifndef HIDWORD
#define HIDWORD(_qw)    ((uint32_t)(((_qw) >> 32) & 0xffffffff))
#endif

#ifndef LOBYTE
#define LOBYTE(w)           ((BYTE)((w) & 0xff))
#endif

#ifndef HIBYTE
#define HIBYTE(w)           ((BYTE)(((w) >> 8) & 0xff))
#endif

#ifndef MAKEUINT64
#define MAKEUINT64(__lo, __hi) ((uint64_t(__hi) << 32) | ((__lo) & 0xffffffff))
#endif

#ifndef MAKEUINT16
#define MAKEUINT16(__lo, __hi) ((uint16_t)(((uint8_t)(((uint16_t)(__lo)) & 0xff)) | ((uint16_t)((uint8_t)(((uint16_t)(__hi)) & 0xff))) << 8))
#endif

#ifndef MAKEUINT32
#define MAKEUINT32(__lo, __hi) ((uint32_t)(((uint16_t)(((uint32_t)(__lo)) & 0xffff)) | ((uint32_t)((uint16_t)(((uint32_t)(__hi)) & 0xffff))) << 16))
#endif

#ifndef CP_UTF8
#define CP_UTF8 65001
#endif

#ifndef CP_UTF16
#define CP_UTF16 65002
#endif


inline uint32_t SWAP32(const uint32_t v)
{
    return (((v) & 0x000000FF) << 0x18) |
        (((v) & 0x0000FF00) << 0x08) |
        (((v) & 0x00FF0000) >> 0x08) |
        (((v) & 0xFF000000) >> 0x18);
}

inline uint16_t SWAP16(const uint16_t v)
{
    return (((v) & 0x00FF) << 0x08) |
        (((v) & 0xFF00) >> 0x08);
}

std::wstring CA2WEX(const std::string& input, unsigned int cp = CP_UTF8);
std::string CW2AEX(const std::wstring& input, unsigned int cp = CP_UTF8);

inline char GetPathDelimiter()
{
    return '\\';
}

inline char GetPathSeparator()
{
    return GetPathDelimiter();
}

char GetFloatingPointSeparator();

template<class T>
inline T AppendPathDelimiter(const T& path)
{
    const typename T::value_type del = static_cast<const typename T::value_type>(GetPathDelimiter());

    if (path.empty() || path[path.length() - 1] != del)
    {
        return path + del;
    }
    return path;
}

template <class T>
class SharedPtr
{
public:
    typedef SharedPtr<T> thisClass;
    typedef T            value_type;

    SharedPtr() noexcept
        : p(nullptr)
    {
    }

    SharedPtr(T* _p) noexcept
        : p(_p)
    {
        if (p)
        {
            p->AddRef();
        }
    }

    SharedPtr(const SharedPtr& i) noexcept
        : p((T*)i.p)
    {
        if (p)
        {
            p->AddRef();
        }
    }

    SharedPtr(SharedPtr&& i) noexcept
    {
        p = i.Detach();
    }

    template<class I>
    SharedPtr(SharedPtr<I>&& i) noexcept
    {
        p = (T*)i.Detach();
    }

    template<class I>
    SharedPtr(const SharedPtr<I>& i) noexcept
        : p((T*)i.p)
    {
        if (p)
        {
            p->AddRef();
        }
    }

    ~SharedPtr() noexcept
    {
        Clear();
    }

public:
    inline bool IsValid() const noexcept
    {
        return p ? true : false;
    }

    inline bool IsUnique() const noexcept
    {
        if (p)
        {
            return p->IsUnique() ? true : false;
        }
        return true;
    }

    inline void Attach(T* _p) noexcept
    {
        if (p)
        {
            p->Release();
        }
        p = _p;
    }

    inline T* Detach(T* _p = nullptr) noexcept
    {
        T* pDetach = p;
        p = _p;
        return pDetach;
    }

    inline int32_t Clear() noexcept
    {
        int32_t result = 0;

        if (p)
        {
            result = p->Release();
            p = nullptr;
        }
        return result;
    }

    inline void Assign(T* _p) noexcept
    {
        if (_p)
        {
            _p->AddRef();
        }
        Attach(_p);
    }

    inline T* operator->() const noexcept
    {
        assert(p);
        return p;
    }

    inline operator bool() const noexcept
    {
        return !!p;
    }

    inline operator T* () const noexcept
    {
        return p;
    }

    inline T& operator*() const noexcept
    {
        assert(p);
        return *p;
    }

    inline SharedPtr& operator=(const T* _p) noexcept
    {
        Assign(_p);
        return *this;
    }

    inline SharedPtr& operator=(const SharedPtr& i) noexcept
    {
        Assign(i.p);
        return *this;
    }

    inline SharedPtr& operator=(thisClass&& i) noexcept
    {
        if (p)
        {
            p->Release();
        }
        p = i.p;
        i.p = nullptr;

        return *this;
    }

    template<class I>
    inline SharedPtr& operator=(SharedPtr<I>&& i) noexcept
    {
        if (p)
        {
            p->Release();
        }
        p = (T*)i.p;
        i.p = nullptr;

        return *this;
    }

    template<class I>
    inline SharedPtr& operator=(const SharedPtr<I>& i) noexcept
    {
        Assign((T*)i.p);
        return *this;
    }

    inline SharedPtr& operator=(T* _p) noexcept
    {
        Assign(_p);
        return *this;
    }

    inline bool operator==(const SharedPtr& i) const noexcept
    {
        return p == i.p ? true : false;
    }

    inline bool operator!=(const SharedPtr& i) const noexcept
    {
        return p != i.p ? true : false;
    }

    inline bool operator<(const SharedPtr& i) const noexcept
    {
        return p < i.p ? true : false;
    }

public:
    T* p;
};

template<class T, class... Arguments>
inline SharedPtr<T> MakeShared(Arguments&&... args)
{
    return new T(std::forward<Arguments>(args)...);
}

template <class T = IUnknown>
class RefCount : public T
{
public:
    RefCount() noexcept
        : refCount{ 0 }
    {
    }

    virtual ~RefCount()
    {
    }

    RefCount(const RefCount&) = delete;
    RefCount& operator=(const RefCount&) = delete;

public:
    ULONG STDMETHODCALLTYPE AddRef(void) override
    {
        return (ULONG) ++refCount;
    }
    ULONG STDMETHODCALLTYPE Release(void) override
    {
        const int32_t n = --refCount;

        assert(n >= 0);

        if (n <= 0)
        {
            delete this;
        }
        return (ULONG)n;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(const IID& iid, void** ppv) override
    {
        assert(ppv);
        *ppv = nullptr;

        if (::InlineIsEqualGUID(iid, IID_IUnknown))
        {
            *ppv = (IUnknown*)(T*)this;
        }
        if (*ppv)
        {
            ((IUnknown*)*ppv)->AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    int32_t TestRef() const
    {
        return refCount;
    }
    bool IsUnique() const
    {
        return refCount == 1 ? true : false;
    }

protected:
    std::atomic<int32_t> refCount;
};

class BlobStream : public RefCount<IStream>
{
public:
    enum class Mode
    {
        blob,
        pipeOpen,
        pipeClosed
    };

    BlobStream(std::vector<uint8_t>&& buf) noexcept
        : m_buffer(std::move(buf))
        , m_readPos(0)
        , m_writePos(0)
        , m_bWriteStream(false)
        , m_mode(Mode::blob)
    {
    }

    BlobStream(size_t n = 0, const void* p = nullptr)
        : m_mode(Mode::blob)
    {
        InitFromMemory(n, p);
    }

    BlobStream(const std::vector<uint8_t>& buf)
        : m_mode(Mode::blob)
    {
        InitFromMemory(buf.size(), buf.data());
    }

    template<class T>
    BlobStream(const std::basic_string<T>& str)
        : m_mode(Mode::blob)
    {
        operator=(str);
    }

    BlobStream(const BlobStream&) = delete;
    BlobStream& operator=(const BlobStream&) = delete;

    ~BlobStream()
    {
    }

    void SetMode(const Mode m) noexcept
    {
        const std::lock_guard<std::mutex> guard(m_mtxData);
        m_mode = m;

        if (m == Mode::pipeClosed)
        {
            m_hasData.notify_all();
        }
    }

    void Clear() noexcept
    {
        const std::lock_guard<std::mutex> guard(m_mtxData);
        ClearLocked();
    }

    // --- audio pipe: shared between the producer (decoder) and the audio output ---

    // Pipe mode: drops every byte that has been written but not read yet, so it is never played.
    // Bytes at stream offsets below keepBelowOffset are kept when they haven't been read yet
    // (pass the size of the WAV header, which the audio output reads first).
    // The audio output sees GetDiscardCount() change and drops what its device still buffers.
    void Discard(uint64_t keepBelowOffset = 0) noexcept
    {
        const std::lock_guard<std::mutex> guard(m_mtxData);

        if (m_mode == Mode::blob)
        {
            return;
        }
        const uint64_t totalRead = m_totalRead;
        size_t keep = 0;

        if (totalRead < keepBelowOffset)
        {
            keep = static_cast<size_t>(keepBelowOffset - totalRead);

            if (keep > m_buffer.size())
            {
                keep = m_buffer.size();
            }
        }
        m_buffer.resize(keep);
        ++m_discardCount;
    }

    uint64_t GetDiscardCount() const noexcept
    {
        return m_discardCount;
    }

    // pipe mode: number of bytes the reader has taken out of the pipe so far
    uint64_t GetTotalRead() const noexcept
    {
        return m_totalRead;
    }

    // linear gain the audio output applies (smoothly) to the samples: 1.0 = unchanged
    void SetGain(float gain) noexcept
    {
        m_gain = gain;
    }

    float GetGain() const noexcept
    {
        return m_gain;
    }

    // set by the audio output: time from a sample leaving the pipe until it is heard
    void SetOutputLatencyNs(int64_t latencyNs) noexcept
    {
        m_outputLatencyNs = latencyNs;
    }

    int64_t GetOutputLatencyNs() const noexcept
    {
        return m_outputLatencyNs;
    }

    size_t GetSize() const noexcept
    {
        const std::lock_guard<std::mutex> guard(m_mtxData);
        return m_buffer.size();
    }

    static size_t GetSize(IStream* pStream) noexcept
    {
        assert(pStream);
        size_t n = 0;

        LARGE_INTEGER cur;

        if (SUCCEEDED(pStream->Seek({}, STREAM_SEEK_CUR, (ULARGE_INTEGER*)&cur)))
        {
            ULARGE_INTEGER result;

            if (SUCCEEDED(pStream->Seek({}, STREAM_SEEK_END, &result)))
            {
                n = (size_t)result.QuadPart;
                pStream->Seek(cur, STREAM_SEEK_SET, nullptr);
            }
        }
        return n;
    }

    static size_t Tell(IStream* pStream) noexcept
    {
        size_t n = 0;

        ULARGE_INTEGER cur;

        if (SUCCEEDED(pStream->Seek({}, STREAM_SEEK_CUR, &cur)))
        {
            n = (size_t)cur.QuadPart;
        }
        return n;
    }

    inline bool FromFile(const std::string& path) noexcept
    {
        Clear();

        const std::lock_guard<std::mutex> guard(m_mtxData);
        FILE* h = nullptr;

        fopen_s(&h, path.c_str(), "r+b");
        if (h)
        {
            fseek(h, 0, SEEK_END);
            const size_t size = static_cast<size_t>(ftell(h));
            bool result = true;

            if (size)
            {
                try
                {
                    m_buffer.resize(size);
                }
                catch (...)
                {
                    fclose(h);
                    return false;
                }
                fseek(h, 0, SEEK_SET);
                result = fread(m_buffer.data(), 1, size, h) == size;
            }
            fclose(h);
            return result;
        }
        return false;
    }

    inline bool ToFile(const std::string& path, bool append = false) const noexcept
    {
        const std::lock_guard<std::mutex> guard(m_mtxData);

        FILE* h = nullptr;

        fopen_s(&h, path.c_str(), append ? "a+b" : "r+b");
        if (!h)
        {
            fopen_s(&h, path.c_str(), append ? "ab" : "wb");
        }
        if (h)
        {
            const bool result = fwrite(m_buffer.data(), 1, m_buffer.size(), h) == m_buffer.size();

            fclose(h);
            return result;
        }
        return false;
    }

    template<class T>
    BlobStream& operator=(const std::basic_string<T>& str)
    {
        InitFromMemory(str.length() * sizeof(T), str.c_str());
        return *this;
    }

    void InitFromMemory(size_t nSize, const void* p = nullptr)
    {
        Clear();

        if (nSize)
        {
            const std::lock_guard<std::mutex> guard(m_mtxData);

            m_buffer.resize(nSize);

            if (p)
            {
                memcpy(m_buffer.data(), p, nSize);
            }
        }
    }

    std::vector<uint8_t> GetBuffer() const
    {
        const std::lock_guard<std::mutex> guard(m_mtxData);
        return m_buffer;
    }

    static HRESULT CopyTo(
        IStream* pstmFrom, IStream* pstmTo, ULARGE_INTEGER cb, ULARGE_INTEGER* pcbRead, ULARGE_INTEGER* pcbWritten) noexcept
    {
        if (pstmFrom == nullptr || pstmTo == nullptr)
        {
            return E_INVALIDARG;
        }
        ULONG n = cb.u.HighPart == 0 && cb.u.LowPart < 0x100000 ? cb.u.LowPart : 0x100000;
        std::vector<BYTE> buf;

        try
        {
            buf.resize(n);
        }
        catch (...)
        {
            return E_OUTOFMEMORY;
        }

        ULONG dwRead = 0;
        ULONG dwWritten = 0;

        if (pcbRead != nullptr)
        {
            pcbRead->QuadPart = 0;
        }
        if (pcbWritten != nullptr)
        {
            pcbWritten->QuadPart = 0;
        }

        HRESULT hr = S_OK;

        while (cb.QuadPart > 0)
        {
            hr = pstmFrom->Read(buf.data(), n, &dwRead);

            if (FAILED(hr) || dwRead == 0)
            {
                break;
            }
            if (pcbRead)
            {
                pcbRead->QuadPart += dwRead;
            }
            hr = pstmTo->Write(buf.data(), dwRead, &dwWritten);

            if (FAILED(hr))
            {
                break;
            }
            if (pcbWritten)
            {
                pcbWritten->QuadPart += dwWritten;
            }
            cb.QuadPart -= dwRead;

            if (n > cb.QuadPart)
            {
                n = cb.u.LowPart;
            }
        }
        return hr;
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(const IID& iid, void** ppv) override
    {
        assert(ppv);
        *ppv = nullptr;

        if (::InlineIsEqualGUID(iid, IID_IStream))
        {
            *ppv = this;
        }
        if (*ppv)
        {
            ((IUnknown*)*ppv)->AddRef();
            return S_OK;
        }
        return RefCount<IStream>::QueryInterface(iid, ppv);
    }

    HRESULT STDMETHODCALLTYPE CopyTo
    (
        /* [unique][in] */ IStream* pstm,
        /* [in] */ ULARGE_INTEGER cb,
        /* [out] */ ULARGE_INTEGER* pcbRead,
        /* [out] */ ULARGE_INTEGER* pcbWritten) override
    {
        return CopyTo(this, pstm, cb, pcbRead, pcbWritten);
    }

    HRESULT STDMETHODCALLTYPE Commit
    (
        /* [in] */ DWORD grfCommitFlags) override
    {
        return E_NOTIMPL;
    }

    HRESULT STDMETHODCALLTYPE Revert(void) override
    {
        return E_NOTIMPL;
    }

    HRESULT STDMETHODCALLTYPE LockRegion
    (
        /* [in] */ ULARGE_INTEGER libOffset,
        /* [in] */ ULARGE_INTEGER cb,
        /* [in] */ DWORD          dwLockType) override
    {
        return E_NOTIMPL;
    }

    HRESULT STDMETHODCALLTYPE UnlockRegion
    (
        /* [in] */ ULARGE_INTEGER libOffset,
        /* [in] */ ULARGE_INTEGER cb,
        /* [in] */ DWORD          dwLockType) override
    {
        return E_NOTIMPL;
    }

    HRESULT STDMETHODCALLTYPE Stat
    (
        /* [out] */ STATSTG* pstatstg,
        /* [in] */ DWORD) override
    {
        if (pstatstg != nullptr)
        {
            const std::lock_guard<std::mutex> guard(m_mtxData);

            memset(pstatstg, 0, sizeof(STATSTG));

            pstatstg->type = STGTY_STREAM;
            pstatstg->cbSize.QuadPart = m_buffer.size();
            pstatstg->grfMode = STGM_READWRITE;

            return S_OK;
        }
        return E_INVALIDARG;
    }

    HRESULT STDMETHODCALLTYPE Clone
    (
        /* [out] */ IStream** ppstm) override
    {
        if (ppstm == nullptr || *ppstm)
        {
            return E_INVALIDARG;
        }
        try
        {
            *ppstm = new BlobStream;
        }
        catch (...)
        {
            *ppstm = nullptr;
        }
        if ((*ppstm) == nullptr)
        {
            return E_OUTOFMEMORY;
        }

        (*ppstm)->AddRef();

        const auto readPos = m_readPos;
        m_readPos = 0;
        ULARGE_INTEGER cb;
        cb.QuadPart = static_cast<ULONGLONG>(m_buffer.size());

        const HRESULT hr = CopyTo(*ppstm, cb, nullptr, nullptr);

        m_readPos = readPos;

        if (FAILED(hr))
        {
            (*ppstm)->Release();
            *ppstm = nullptr;
            return hr;
        }
        return (*ppstm)->Seek({}, SEEK_SET, nullptr);
    }

    HRESULT STDMETHODCALLTYPE Read(
        /* [out] */ void* pv,
        /* [in] */ ULONG cb,
        /* [out] */ ULONG* pcbRead) override
    {
        m_bWriteStream = false;

        if (pcbRead)
        {
            *pcbRead = 0;
        }
        if (0 == cb)
        {
            return S_OK;
        }
        if (!pv)
        {
            return STG_E_INVALIDPOINTER;
        }
        std::unique_lock<std::mutex> sync(m_mtxData);

        if (m_readPos > static_cast<ULONG>(m_buffer.size()))
        {
            assert(m_mode == Mode::blob);
            return STG_E_SEEKERROR;
        }
        ULONG cBytesLeft = static_cast<ULONG>(m_buffer.size()) - m_readPos;

        if (0 == cBytesLeft)
        {
            switch (m_mode)
            {
            case Mode::pipeClosed:
                return STG_E_NOMOREFILES;

            case Mode::pipeOpen:
            {
                assert(m_readPos == 0);

                do
                {
                    m_hasData.wait(sync);

                    cBytesLeft = static_cast<ULONG>(m_buffer.size()) - m_readPos;

                    if (0 == cBytesLeft && m_mode == Mode::pipeClosed)
                    {
                        return STG_E_NOMOREFILES;
                    }
                } while(cBytesLeft == 0);
            }   
            break;

            default:
                return S_FALSE;
            }
        }
        const ULONG cBytesRead = cb > cBytesLeft ? cBytesLeft : cb;
        memcpy(pv, (const void*)(m_buffer.data() + m_readPos), cBytesRead);

        if (m_mode == Mode::blob)
        {
            m_readPos += cBytesRead;
        }
        else
        {
            m_totalRead += cBytesRead;

            const size_t newSize = m_buffer.size() - cBytesRead;

            if (newSize)
            {
                memmove(m_buffer.data(), m_buffer.data()+cBytesRead, newSize);
            }
            m_buffer.resize(newSize);
        }
        if (pcbRead)
        {
            *pcbRead = cBytesRead;
        }
        if (cb != cBytesRead && m_mode == Mode::blob)
        { 
            return S_FALSE;
        }
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Write(
        /* [in] */ const void* pv,
        /* [in] */ ULONG cb,
        /* [out] */ ULONG* pcbWritten) override
    {
        m_bWriteStream = true;

        if (pcbWritten)
        {
            *pcbWritten = 0;
        }
        if (0 == cb)
        {
            return S_OK;
        }
        if (!pv)
        {
            return STG_E_INVALIDPOINTER;
        }
        const std::lock_guard<std::mutex> guard(m_mtxData);

        if (m_mode != Mode::blob)
        {
            if (m_mode == Mode::pipeClosed)
            {
                return STG_E_WRITEFAULT;
            }
            m_writePos = static_cast<ULONG>(m_buffer.size());
        }
        if ((m_writePos + cb) > static_cast<ULONG>(m_buffer.size()))
        {
            try
            {
                m_buffer.resize(m_writePos + cb);
            }
            catch (...)
            {
                return E_OUTOFMEMORY;
            }
        }

        memcpy((void*)(m_buffer.data() + m_writePos), pv, cb);

        if (pcbWritten)
        {
            *pcbWritten = cb;
        }
        if (m_mode == Mode::blob)
        {
            m_writePos += cb;
        }
        else
        {
            m_hasData.notify_one();
        }
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Seek(
        /* [in] */ LARGE_INTEGER   dlibMove,
        /* [in] */ DWORD           dwOrigin,
        /* [out] */ ULARGE_INTEGER* plibNewPosition) override
    {
        LONG lMove = dlibMove.u.LowPart;

        const std::lock_guard<std::mutex> guard(m_mtxData);

        if (m_mode == Mode::blob)
        {       
            switch (dwOrigin)
            {
            case STREAM_SEEK_SET:
            {
                m_readPos = lMove;
                m_writePos = lMove;
            }
            break;

            case STREAM_SEEK_CUR:
            {
                m_readPos += lMove;
                m_writePos += lMove;
            }
            break;

            case STREAM_SEEK_END:
            {
                m_readPos = static_cast<ULONG>(m_buffer.size()) + lMove;
                m_writePos = static_cast<ULONG>(m_buffer.size()) + lMove;
            }
            break;
            }
            assert(m_readPos <= m_buffer.size());

            if (plibNewPosition != nullptr)
            {
                memset(plibNewPosition, 0, sizeof(ULARGE_INTEGER));
                plibNewPosition->u.LowPart = m_bWriteStream ? m_writePos : m_readPos;
            }
        }
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE SetSize(
        /* [in] */ ULARGE_INTEGER libNewSize) override
    {
        const std::lock_guard<std::mutex> guard(m_mtxData);

        if (m_mode != Mode::blob)
        {
            return STG_E_WRITEFAULT;
        }            
        assert(libNewSize.u.HighPart == 0);

        if (libNewSize.u.LowPart == 0)
        {
            // m_mtxData is locked already: Clear() would deadlock
            ClearLocked();
            return S_OK;
        }

        try
        {
            m_buffer.resize(libNewSize.u.LowPart);
        }
        catch (...)
        {
            return E_OUTOFMEMORY;
        }

        if (m_readPos > static_cast<ULONG>(m_buffer.size()))
        {
            m_readPos = static_cast<ULONG>(m_buffer.size());
        }
        if (m_writePos > static_cast<ULONG>(m_buffer.size()))
        {
            m_writePos = static_cast<ULONG>(m_buffer.size());
        }
        return S_OK;
    }

private:
    void ClearLocked() noexcept
    {
        m_buffer.clear();
        m_readPos = 0;
        m_writePos = 0;
        m_bWriteStream = false;
    }

    std::vector<BYTE> m_buffer;
    ULONG m_readPos{ 0 };
    ULONG m_writePos{ 0 };
    std::atomic_bool  m_bWriteStream{ false };
    std::condition_variable m_hasData;
    mutable std::mutex m_mtxData;
    Mode m_mode;
    std::atomic<uint64_t> m_totalRead{ 0 };
    std::atomic<uint64_t> m_discardCount{ 0 };
    std::atomic<float> m_gain{ 1.0f };
    std::atomic<int64_t> m_outputLatencyNs{ 0 };
};

template <class T>
inline LARGE_INTEGER ToLargeInteger(const T value)
{
    LARGE_INTEGER li;
    li.QuadPart = (LONGLONG)value;
    return li;
}

template <class T>
inline ULARGE_INTEGER ToULargeInteger(const T value)
{
    ULARGE_INTEGER uli;
    uli.QuadPart = (ULONGLONG)value;
    return uli;
}

class Variant : public tagVARIANT
{
    // Constructors
public:
    Variant() noexcept
    {
        ::VariantInit(this);
    }
    ~Variant()
    {
        Clear();
    }
    Variant(const VARIANT& varSrc)
    {
        vt = VT_EMPTY;
        Copy(&varSrc);
    }
    Variant(const Variant& varSrc)
    {
        vt = VT_EMPTY;
        Copy(&varSrc);
    }
    Variant(Variant&& varSrc) noexcept
    {
        memcpy(this, &varSrc, sizeof(Variant));
        ::VariantInit(&varSrc);
    }
    Variant(LPCOLESTR lpszSrc)
    {
        vt = VT_EMPTY;
        *this = lpszSrc;
    }
    Variant(const std::wstring& lpszSrc)
    {
        vt = VT_EMPTY;
        *this = lpszSrc;
    }
    Variant(const std::wstring_view& lpszSrc)
    {
        vt = VT_EMPTY;
        *this = lpszSrc;
    }
    Variant(const std::string_view& lpszSrc)
    {
        vt = VT_EMPTY;
        *this = lpszSrc;
    }
    Variant(PCSTR lpszSrc)
    {
        vt = VT_EMPTY;
        *this = lpszSrc;
    }
    Variant(const std::string& lpszSrc)
    {
        vt = VT_EMPTY;
        *this = lpszSrc;
    }
    Variant(bool bSrc)
    {
        vt = VT_BOOL;
        boolVal = bSrc ? VARIANT_TRUE : VARIANT_FALSE;
    }
    Variant(BYTE nSrc)
    {
        vt = VT_UI1;
        bVal = nSrc;
    }
    Variant(int16_t nSrc)
    {
        vt = VT_I2;
        iVal = nSrc;
    }
    Variant(int32_t nSrc)
    {
        vt = VT_I4;
        lVal = nSrc;
    }
    Variant(float fltSrc)
    {
        vt = VT_R4;
        fltVal = fltSrc;
    }
    Variant(double dblSrc)
    {
        vt = VT_R8;
        dblVal = dblSrc;
    }
    Variant(LONGLONG nSrc)
    {
        vt = VT_I8;
        llVal = nSrc;
    }
    Variant(ULONGLONG nSrc)
    {
        vt = VT_UI8;
        ullVal = nSrc;
    }
    Variant(IDispatch* pSrc)
    {
        vt = VT_DISPATCH;
        pdispVal = pSrc;

        if (pdispVal)
        {
            pdispVal->AddRef();
        }
    }
    Variant(IUnknown* pSrc)
    {
        vt = VT_UNKNOWN;
        punkVal = pSrc;

        if (punkVal)
        {
            punkVal->AddRef();
        }
    }
    Variant(char cSrc)
    {
        vt = VT_I1;
        cVal = cSrc;
    }
    Variant(uint16_t nSrc)
    {
        vt = VT_UI2;
        uiVal = nSrc;
    }
    Variant(uint32_t nSrc)
    {
        vt = VT_UI4;
        ulVal = nSrc;
    }
    Variant(const std::vector<uint8_t>& src)
    {
        vt = VT_EMPTY;
        punkVal = nullptr;
        operator=(src);
    }
    Variant(std::vector<uint8_t>&& src)
    {
        vt = VT_EMPTY;
        punkVal = nullptr;
        operator=(std::move(src));
    }
    template<class T>
    Variant(const SharedPtr<T>& src)
    {
        vt = VT_EMPTY;
        punkVal = nullptr;
        operator=(src);
    }
    template<class T>
    Variant(SharedPtr<T>&& src)
    {
        vt = VT_EMPTY;
        punkVal = nullptr;
        operator=(std::move(src));
    }
    Variant(long nSrc)
    {
        vt = VT_I4;
        lVal = nSrc;
    }
    template<class T>
    Variant(T nSrc, VARTYPE vtSrc)
    {
        switch (vtSrc)
        {
        case VT_INT:
        case VT_I4:
            lVal = (LONG)nSrc;
            break;
        case VT_UINT:
        case VT_UI4:
            ulVal = (ULONG)nSrc;
            break;
        case VT_I1:
            cVal = (CHAR)nSrc;
            break;
        case VT_UI1:
            bVal = (BYTE)nSrc;
            break;
        case VT_I2:
            iVal = (SHORT)nSrc;
            break;
        case VT_UI2:
            uiVal = (USHORT)nSrc;
            break;
        case VT_I8:
            llVal = (LONGLONG)nSrc;
            break;
        case VT_UI8:
            ullVal = (ULONGLONG)nSrc;
            break;
        case VT_EMPTY:
        case VT_NULL:
            break;
        case VT_BOOL:
            boolVal = nSrc ? VARIANT_TRUE : VARIANT_FALSE;
            break;
        case VT_R4:
            fltVal = (FLOAT)nSrc;
            break;
        case VT_R8:
        case VT_DATE:
            dblVal = (DOUBLE)nSrc;
            break;
        }
        vt = vtSrc;
    }

    // Assignment Operators
public:
    Variant& operator=(const Variant& varSrc)
    {
        if (this != &varSrc)
        {
            Copy(&varSrc);
        }
        return *this;
    }
    Variant& operator=(Variant&& varSrc) noexcept
    {
        memcpy(this, &varSrc, sizeof(Variant));
        ::VariantInit(&varSrc);
        return *this;
    }
    Variant& operator=(const VARIANT& varSrc)
    {
        if (static_cast<VARIANT*>(this) != &varSrc)
        {
            Copy(&varSrc);
        }
        return *this;
    }
    Variant& operator=(VARIANT&& varSrc)
    {
        memcpy(this, &varSrc, sizeof(Variant));
        ::VariantInit(&varSrc);
        return *this;
    }    
    Variant& operator=(LPCOLESTR lpszSrc)
    {
        if (vt != VT_BSTR || bstrVal != lpszSrc)
        {
            Clear();
            bstrVal = SysAllocString(lpszSrc);
            vt = VT_BSTR;
        }
        return *this;
    }
    Variant& operator=(const std::wstring& lpszSrc)
    {
        Clear();

        bstrVal = SysAllocStringLen(lpszSrc.c_str(), static_cast<UINT>(lpszSrc.length()));

        vt = VT_BSTR;
        return *this;
    }
    Variant& operator=(const std::wstring_view& lpszSrc)
    {
        Clear();

        bstrVal = SysAllocStringLen(lpszSrc.data(), static_cast<UINT>(lpszSrc.length()));

        vt = VT_BSTR;
        return *this;
    }
    Variant& operator=(PCSTR lpszSrc)
    {
        return operator=(CA2WEX(lpszSrc));
    }
    Variant& operator=(const std::string& lpszSrc)
    {
        Clear();
        bstrVal = SysAllocString(CA2WEX(lpszSrc).c_str());
        vt = VT_BSTR;
        return *this;
    }
    Variant& operator=(const std::string_view& lpszSrc)
    {
        operator=(std::string(lpszSrc.data(), lpszSrc.length()));
        return *this;
    }
    Variant& operator=(BYTE nSrc)
    {
        if (vt != VT_UI1)
        {
            Clear();
            vt = VT_UI1;
        }
        bVal = nSrc;
        return *this;
    }
    Variant& operator=(int16_t nSrc)
    {
        if (vt != VT_I2)
        {
            Clear();
            vt = VT_I2;
        }
        iVal = nSrc;
        return *this;
    }
    Variant& operator=(int32_t nSrc)
    {
        if (vt != VT_I4)
        {
            Clear();
            vt = VT_I4;
        }
        lVal = nSrc;
        return *this;
    }
    Variant& operator=(float fltSrc)
    {
        if (vt != VT_R4)
        {
            Clear();
            vt = VT_R4;
        }
        fltVal = fltSrc;
        return *this;
    }
    Variant& operator=(double dblSrc)
    {
        if (vt != VT_R8)
        {
            Clear();
            vt = VT_R8;
        }
        dblVal = dblSrc;
        return *this;
    }
    Variant& operator=(LONGLONG nSrc)
    {
        if (vt != VT_I8)
        {
            Clear();
            vt = VT_I8;
        }
        llVal = nSrc;
        return *this;
    }
    Variant& operator=(ULONGLONG nSrc)
    {
        if (vt != VT_UI8)
        {
            Clear();
            vt = VT_UI8;
        }
        ullVal = nSrc;
        return *this;
    }
    Variant& operator=(IDispatch* pSrc)
    {
        if (vt != VT_DISPATCH || pSrc != pdispVal)
        {
            Clear();
            vt = VT_DISPATCH;
            pdispVal = pSrc;

            if (pdispVal)
            {
                pdispVal->AddRef();
            }
        }
        return *this;
    }
    Variant& operator=(IUnknown* pSrc)
    {
        if (vt != VT_DISPATCH || pSrc != punkVal)
        {
            Clear();
            vt = VT_UNKNOWN;
            punkVal = pSrc;

            if (punkVal)
            {
                punkVal->AddRef();
            }
        }
        return *this;
    }
    Variant& operator=(const std::vector<uint8_t>& src);
    Variant& operator=(std::vector<uint8_t>&& src);

    template<class T>
    Variant& operator=(const SharedPtr<T>& src)
    {
        Clear();
        punkVal = src.p;

        if (punkVal)
        {
            punkVal->AddRef();
        }
        vt = VT_UNKNOWN;
        return *this;
    }

    template<class T>
    Variant& operator=(SharedPtr<T>&& src)
    {
        Clear();
        punkVal = src.Detach();
        vt = VT_UNKNOWN;
        return *this;
    }

    Variant& operator=(char cSrc)
    {
        if (vt != VT_I1)
        {
            Clear();
            vt = VT_I1;
        }
        cVal = cSrc;
        return *this;
    }
    Variant& operator=(uint16_t nSrc)
    {
        if (vt != VT_UI2)
        {
            Clear();
            vt = VT_UI2;
        }
        uiVal = nSrc;
        return *this;
    }
    Variant& operator=(uint32_t nSrc)
    {
        if (vt != VT_UI4)
        {
            Clear();
            vt = VT_UI4;
        }
        ulVal = nSrc;
        return *this;
    }
    Variant& operator=(long nSrc)
    {
        if (vt != VT_I4)
        {
            Clear();
            vt = VT_I4;
        }
        lVal = nSrc;
        return *this;
    }

    // Comparison Operators
public:
    inline bool operator==(const VARIANT& varSrc) const noexcept
    {
        return VarCmp(this, &varSrc, LOCALE_USER_DEFAULT, 0) == static_cast<HRESULT>(VARCMP_EQ);
    }

    inline bool operator!=(const VARIANT& varSrc) const noexcept
    {
        return !operator==(varSrc);
    }

    inline bool operator<(const VARIANT& varSrc) const noexcept
    {
        return VarCmp(this, &varSrc, LOCALE_USER_DEFAULT, 0) == static_cast<HRESULT>(VARCMP_LT);
    }

    inline bool operator>(const VARIANT& varSrc) const noexcept
    {
        return VarCmp(this, &varSrc, LOCALE_USER_DEFAULT, 0) == static_cast<HRESULT>(VARCMP_GT);
    }

    inline bool operator<=(const VARIANT& varSrc) const noexcept
    {
        const auto cmp = VarCmp(this, &varSrc, LOCALE_USER_DEFAULT, 0);
        return cmp == static_cast<HRESULT>(VARCMP_LT) || cmp == static_cast<HRESULT>(VARCMP_EQ);
    }

    inline bool operator>=(const VARIANT& varSrc) const noexcept
    {
        const auto cmp = VarCmp(this, &varSrc, LOCALE_USER_DEFAULT, 0);
        return cmp == static_cast<HRESULT>(VARCMP_GT) || cmp == static_cast<HRESULT>(VARCMP_EQ);
    }

public:
    static HRESULT  VarCmp(PCVARIANT pvarLeft, PCVARIANT pvarRight, LCID lcid, ULONG dwFlags) noexcept;
    static int      VarTypePriority(VARTYPE vt) noexcept;

    // Operations
public:
    inline HRESULT Clear() noexcept
    {
        return ::VariantClear(this);
    }
    inline HRESULT Copy(const VARIANT* pSrc) noexcept
    {
        return ::VariantCopy(this, const_cast<VARIANT*>(pSrc));
    }
    inline HRESULT CopyFrom(const VARIANT* pSrc) noexcept
    {
        return ::VariantCopy(this, const_cast<VARIANT*>(pSrc));
    }
    inline HRESULT CopyTo(VARIANT* pDest) noexcept
    {
        return ::VariantCopy(pDest, this);
    }
    inline HRESULT ChangeType(VARTYPE vtNew, const VARIANT* pSrc = nullptr) noexcept
    {
        VARIANT* pVar = const_cast<VARIANT*>(pSrc);

        if (pVar == nullptr)
        {
            pVar = this;
        }
        // Do nothing if doing in place convert and vts not different
        return ::VariantChangeType(this, pVar, 0, vtNew);
    }
};

///////////////////////////////////////////////////////////////////////
/// Variant helpers
/// 
///

// convert to double by correctly handling the floating point separator
bool VariantToFloat(VARIANT& var);

// {504FAF37-DAA2-4ABA-823A-481B701F7E55}
const IID IID_IValueCollection = { 0x504faf37, 0xdaa2, 0x4aba, 0x82, 0x3a, 0x48, 0x1b, 0x70, 0x1f, 0x7e, 0x55 };

class ICollectionKey
{
public:
    virtual const char* Name() const noexcept = 0;
    virtual size_t Id() const noexcept = 0;
};

class IValueCollection
    : public IUnknown
{
public:
    virtual bool Has(const ICollectionKey& key) const noexcept = 0;
    virtual Variant Get(const ICollectionKey& key, const Variant def = {}, bool* success = nullptr) const = 0;
    virtual void Set(const ICollectionKey& key, const Variant& value) = 0;
    virtual void Set(const ICollectionKey& key, Variant&& value) = 0;
    virtual void Remove(const ICollectionKey& key) noexcept = 0;
    virtual void Clear() noexcept = 0;
    virtual size_t Count() const noexcept = 0;
    virtual Variant ByIndex(size_t idx, Variant* key = nullptr) const = 0;
};

class ValueCollection
    : public RefCount<IValueCollection>
{
protected:
    using Key = std::pair<size_t, std::string>;
    struct keyCompareLess
    {
        constexpr bool operator()(const Key& left, const Key& right) const noexcept
        {
            return left.first < right.first;
        }
    };
    using Map = std::map<Key, Variant, keyCompareLess>;

public:
    using ValueType = Map::value_type;

    ValueCollection() = default;

    template<class... Args>
    ValueCollection(Args&&... args)
    {
        (m_valueCollection.emplace(std::forward<Args>(args)), ...);
    }

    bool Has(const ICollectionKey& key) const noexcept override
    {
        const Key id{ key.Id(), {} };
        const std::shared_lock<std::shared_mutex> guard(m_mtx);
        return m_valueCollection.find(id) != m_valueCollection.end();
    }

    Variant Get(const ICollectionKey& key, const Variant def = {}, bool* success = nullptr) const override
    {
        const Key id{ key.Id(), {} };
        const std::shared_lock<std::shared_mutex> guard(m_mtx);

        const auto i = m_valueCollection.find(id);

        if (i != m_valueCollection.end())
        {
            if (success)
            {
                *success = true;
            }
            return i->second;
        }
        if (success)
        {
            *success = false;
        }
        return def;
    }

    void Set(const ICollectionKey& key, const Variant& value) override
    {
        const char* name = key.Name();
		const Key id{ key.Id(), name ? name : "" };
        const std::lock_guard<std::shared_mutex> guard(m_mtx);
        m_valueCollection[id] = value;
    }
    
    void Set(const ICollectionKey& key, Variant&& value) override
    {
        const char* name = key.Name();
		const Key id{ key.Id(), name ? name : "" };        
        const std::lock_guard<std::shared_mutex> guard(m_mtx);
        m_valueCollection[id] = std::move(value);
    }

    void Remove(const ICollectionKey& key) noexcept override
    {
        const Key id{ key.Id(), {} };
        const std::lock_guard<std::shared_mutex> guard(m_mtx);
        m_valueCollection.erase(id);
    }

    void Clear() noexcept override
    {
        const std::lock_guard<std::shared_mutex> guard(m_mtx);
        m_valueCollection.clear();       
    }

    size_t Count() const noexcept override
    {
        const std::shared_lock<std::shared_mutex> guard(m_mtx);
        return m_valueCollection.size();
    }

    Variant ByIndex(size_t idx, Variant* key = nullptr) const override
    {
        const std::shared_lock<std::shared_mutex> guard(m_mtx);

        if (idx < m_valueCollection.size())
        {
            auto i = m_valueCollection.begin();

            std::advance(i, idx);

            if (key)
            {
                if (!i->first.second.empty())
                {
                    *key = i->first.second;
                }
                else
                {
                    *key = i->first.first;
                }
            }
            return i->second;
        }
        if (key)
        {
            key->Clear();
        }
        return {};
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(const IID& iid, void** ppv) override
    {
        assert(ppv);
        *ppv = nullptr;

        if (::InlineIsEqualGUID(iid, IID_IValueCollection))
        {
            *ppv = (IUnknown*)this;
        }
        if (*ppv)
        {
            ((IUnknown*)*ppv)->AddRef();
            return S_OK;
        }
        return RefCount<IValueCollection>::QueryInterface(iid, ppv);
    }

protected:
    Map m_valueCollection;
    mutable std::shared_mutex m_mtx;
};

// {20F4ADE7-B465-4E3A-BFE9-E9DAA8E62DD9}
const IID IID_IFutureValue = { 0x20f4ade7, 0xb465, 0x4e3a, 0xbf, 0xe9, 0xe9, 0xda, 0xa8, 0xe6, 0x2d, 0xd9 };

class IFutureValue 
    : public IUnknown
{
public:
    virtual std::shared_future<Variant> GetSharedFuture() noexcept = 0;
    virtual Variant Get() = 0;
    virtual void Set(const Variant& value) = 0;
    virtual bool Wait(unsigned int ms) const = 0;
};

class FutureValue
    : public RefCount<IFutureValue>
{
public:
    FutureValue(std::future<Variant>&& f)
        : m_f(std::move(f))
    {
    }

    FutureValue()
    {
        m_f = m_p.get_future();
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(const IID& iid, void** ppv) override
    {
        assert(ppv);
        *ppv = nullptr;

        if (::InlineIsEqualGUID(iid, IID_IFutureValue))
        {
            *ppv = (IUnknown*)this;
        }
        if (*ppv)
        {
            ((IUnknown*)*ppv)->AddRef();
            return S_OK;
        }
        return RefCount<IFutureValue>::QueryInterface(iid, ppv);
    }

    std::shared_future<Variant> GetSharedFuture() noexcept override
    {
        return m_f.share();
    }

    Variant Get() override
    {
        const std::lock_guard guard{ m_mtx };

        if (!m_hasValue)
        {
            m_value     = m_f.get();
            m_hasValue  = true;
        }
        return m_value;
    }

    void Set(const Variant& value) override
    {
        const std::lock_guard guard{ m_mtx };
        m_p.set_value(value);
    }

    bool Wait(unsigned int ms) const override
    {
        if (m_hasValue)
        {
            return true;
        }
        try
        {
            return m_f.wait_for(std::chrono::milliseconds(ms)) == std::future_status::ready;
        }
        catch (...)
        {
        }
        return true;
    }

private:
    Variant                         m_value;
    std::atomic_bool                m_hasValue{ false };
    mutable std::mutex              m_mtx;
    mutable std::future<Variant>    m_f;
    std::promise<Variant>           m_p;
};

enum class JsonFormat
{
    compact,
    humanreadable
};

bool FromJson(IValueCollection* valueCollection, IStream* jsonStream);

bool ToJson(const IValueCollection* valueCollection, IStream* stream, JsonFormat format = JsonFormat::compact);
SharedPtr<IStream> ToJson(const IValueCollection* valueCollection, JsonFormat format = JsonFormat::compact);

template<class T>
inline T StringifyStream(IStream* stream)
{
    T result;

    if (stream)
    {
        size_t size = BlobStream::GetSize(stream);

        if (size % sizeof(typename T::value_type))
        {
            throw std::runtime_error("has to align to the item size");
        }
        result.resize(static_cast<typename T::size_type>(size / sizeof(typename T::value_type)));

		if (FAILED(stream->Seek({}, STREAM_SEEK_SET, nullptr)))
        {
            assert(false);
        }

        ULONG read = 0;
        if (S_OK != stream->Read(result.data(), static_cast<ULONG>(size), &read) || read != static_cast<ULONG>(size))
        {
            throw std::runtime_error("failed to read stream");
        }
    }
    return result;
}

template<class T>
inline T Stringify(IUnknown* pUnk)
{
    T result;

    if (pUnk)
    {
        SharedPtr<IStream> stream;
        SharedPtr<IValueCollection> valueCollection;

        if (SUCCEEDED(pUnk->QueryInterface(IID_IValueCollection, (void**)&valueCollection.p)))
        {
            stream = ToJson(valueCollection);
        }
        else
        {
            pUnk->QueryInterface(IID_IStream, (void**)&stream.p);
        }
        if (stream.IsValid())
        {
            result = StringifyStream<T>(stream);
        }
    }
    return result;
}

namespace VariantValue
{
    template<class T>
	inline T Get(const VARIANT& var)
	{
		T result{};

        switch (var.vt)
        {
        case VT_NULL:
        case VT_EMPTY:
        {
        }
        break;

        case VT_UNKNOWN:
        case VT_DISPATCH:
        {
            if (var.punkVal)
            {
                SharedPtr<IFutureValue> futureValue;

                if (SUCCEEDED(var.punkVal->QueryInterface(IID_IFutureValue, (void**)&futureValue.p)))
                {
                    result = Get<T>(futureValue->Get());
                }
            }
        }
        break;

        case VT_BSTR:
        {
            Variant temp(var);

            if (VariantToFloat(temp))
            {
                result = (T)std::llround(temp.dblVal);
            }
            else
            {
                result = (T)std::llround(std::stod(var.bstrVal));
            }
        }
        break;

        case VT_DATE:
        case VT_R8:
        {
            result = (T)std::llround(var.dblVal);
        }
        break;

        case VT_R4:
        {
            result = (T)std::llroundf(var.fltVal);
        }
        break;

        case VT_BOOL:
        {
            result = static_cast<T>(var.boolVal != VARIANT_FALSE ? 1 : 0);
        }
        break;

        case VT_I1:
        {
            result = static_cast<T>(var.cVal);
        }
        break;

        case VT_UI1:
        {
            result = static_cast<T>(var.bVal);
        }
        break;

        case VT_I2:
        {
            result = static_cast<T>(var.iVal);
        }
        break;

        case VT_UI2:
        {
            result = static_cast<T>(var.uiVal);
        }
        break;

        case VT_I4:
        {
            result = static_cast<T>(var.lVal);
        }
        break;

        case VT_UI4:
        {
            result = static_cast<T>(var.ulVal);
        }
        break;

        case VT_I8:
        {
            result = static_cast<T>(var.llVal);
        }
        break;

        case VT_UI8:
        {
            result = static_cast<T>(var.ullVal);
        }
        break;

        default:
        {
            assert(false);
        }
        break;
        }
        return result;
    }
    
    template<>
	inline std::wstring Get(const VARIANT& var)
	{
		std::wstring result;

        switch (var.vt)
        {
        case VT_NULL:
        case VT_EMPTY:
        {
        }
        break;

        case VT_UNKNOWN:
        case VT_DISPATCH:
        {
            if (var.punkVal)
            {
                SharedPtr<IFutureValue> futureValue;

                if (SUCCEEDED(var.punkVal->QueryInterface(IID_IFutureValue, (void**)&futureValue.p)))
                {
                    result = Get<std::wstring>(futureValue->Get());
                }
                else
                {
                    result = Stringify<std::wstring>(var.punkVal);
                }
            }
        }
        break;

        case VT_BSTR:
        {
            result = std::wstring(var.bstrVal, ::SysStringLen(var.bstrVal));
        }
        break;

        case VT_DATE:
        case VT_R8:
        {
            result = std::to_wstring(var.dblVal);
        }
        break;

        case VT_R4:
        {
            result = std::to_wstring(var.fltVal);
        }
        break;

        case VT_BOOL:
        {
            result = var.boolVal != VARIANT_FALSE ? L"true" : L"false";
        }
        break;

        case VT_I1:
        {
            result = std::to_wstring(var.cVal);
        }
        break;

        case VT_UI1:
        {
            result = std::to_wstring(var.bVal);
        }
        break;

        case VT_I2:
        {
            result = std::to_wstring(var.iVal);
        }
        break;

        case VT_UI2:
        {
            result = std::to_wstring(var.uiVal);
        }
        break;

        case VT_I4:
        {
            result = std::to_wstring(var.lVal);
        }
        break;

        case VT_UI4:
        {
            result = std::to_wstring(var.ulVal);
        }
        break;

        case VT_I8:
        {
            result = std::to_wstring(var.llVal);
        }
        break;

        case VT_UI8:
        {
            result = std::to_wstring(var.ullVal);
        }
        break;

        default:
        {
            assert(false);
        }
        break;
        }
        return result;
    }

    template<>
	inline std::string Get(const VARIANT& var)
	{
		std::string result;

        switch (var.vt)
        {
        case VT_NULL:
        case VT_EMPTY:
        {
        }
        break;

        case VT_UNKNOWN:
        case VT_DISPATCH:
        {
            if (var.punkVal)
            {
                SharedPtr<IFutureValue> futureValue;

                if (SUCCEEDED(var.punkVal->QueryInterface(IID_IFutureValue, (void**)&futureValue.p)))
                {
                    result = Get<std::string>(futureValue->Get());
                }
                else
                {           
                    result = Stringify<std::string>(var.punkVal);
                }
            }
        }
        break;

        case VT_BSTR:
        {
            result = CW2AEX(std::wstring(var.bstrVal, ::SysStringLen(var.bstrVal)), CP_UTF8);
        }
        break;

        case VT_DATE:
        case VT_R8:
        {
            result = std::to_string(var.dblVal);
        }
        break;

        case VT_R4:
        {
            result = std::to_string(var.fltVal);
        }
        break;

        case VT_BOOL:
        {
            result = var.boolVal != VARIANT_FALSE ? "true" : "false";
        }
        break;

        case VT_I1:
        {
            result = std::to_string(var.cVal);
        }
        break;

        case VT_UI1:
        {
            result = std::to_string(var.bVal);
        }
        break;

        case VT_I2:
        {
            result = std::to_string(var.iVal);
        }
        break;

        case VT_UI2:
        {
            result = std::to_string(var.uiVal);
        }
        break;

        case VT_I4:
        {
            result = std::to_string(var.lVal);
        }
        break;

        case VT_UI4:
        {
            result = std::to_string(var.ulVal);
        }
        break;

        case VT_I8:
        {
            result = std::to_string(var.llVal);
        }
        break;

        case VT_UI8:
        {
            result = std::to_string(var.ullVal);
        }
        break;

        default:
        {
            assert(false);
        }
        break;
        }
        return result;
    }

    template<>
	inline std::vector<BYTE> Get(const VARIANT& var)
	{
		std::vector<BYTE> result;

        switch (var.vt)
        {
        case VT_NULL:
        case VT_EMPTY:
        {
        }
        break;

        case VT_UNKNOWN:
        case VT_DISPATCH:
        {
            if (var.punkVal)
            {
                SharedPtr<IFutureValue> futureValue;

                if (SUCCEEDED(var.punkVal->QueryInterface(IID_IFutureValue, (void**)&futureValue.p)))
                {
                    result = Get<std::vector<BYTE>>(futureValue->Get());
                }
                else
                {
                    result = Stringify<std::vector<BYTE>>(var.punkVal);
                }
            }
        }
        break;

        case VT_BSTR:
        {
            if (var.bstrVal)
            {
                const size_t size = ::SysStringLen(var.bstrVal) * sizeof(wchar_t);

                result.resize(size);
                memcpy(result.data(), var.bstrVal, size);
            }
        }
        break;

        case VT_DATE:
        case VT_R8:
        {
        }
        break;

        case VT_R4:
        {
        }
        break;

        case VT_BOOL:
        {
        }
        break;

        case VT_I1:
        {
        }
        break;

        case VT_UI1:
        {
        }
        break;

        case VT_I2:
        {
        }
        break;

        case VT_UI2:
        {
        }
        break;

        case VT_I4:
        {
        }
        break;

        case VT_UI4:
        {
        }
        break;

        case VT_I8:
        {
        }
        break;

        case VT_UI8:
        {
        }
        break;

        default:
        {
            assert(false);
        }
        break;
        }
        return result;
    }

    template<>
	inline bool Get(const VARIANT& var)
	{
		bool result = false;

        switch (var.vt)
        {
        case VT_NULL:
        case VT_EMPTY:
        {
        }
        break;

        case VT_UNKNOWN:
        case VT_DISPATCH:
        {
            if (var.punkVal)
            {
                SharedPtr<IFutureValue> futureValue;

                if (SUCCEEDED(var.punkVal->QueryInterface(IID_IFutureValue, (void**)&futureValue.p)))
                {
                    result = Get<bool>(futureValue->Get());
                }
                else
                {
                    result = true;
                }
            }
        }
        break;

        case VT_BSTR:
        {
            result = wcscmp(var.bstrVal, L"false") != 0 ? true : false;
        }
        break;

        case VT_DATE:
        case VT_R8:
        {
            result = !!var.dblVal;
        }
        break;

        case VT_R4:
        {
            result = !!var.fltVal;
        }
        break;

        case VT_BOOL:
        {
            result = var.boolVal != VARIANT_FALSE ? true : false;
        }
        break;

        case VT_I1:
        {
            result = !!var.cVal;
        }
        break;

        case VT_UI1:
        {
            result = !!var.bVal;
        }
        break;

        case VT_I2:
        {
            result = !!var.iVal;
        }
        break;

        case VT_UI2:
        {
            result = !!var.uiVal;
        }
        break;

        case VT_I4:
        {
            result = !!var.lVal;
        }
        break;

        case VT_UI4:
        {
            result = !!var.ulVal;
        }
        break;

        case VT_I8:
        {
            result = !!var.llVal;
        }
        break;

        case VT_UI8:
        {
            result = !!var.ullVal;
        }
        break;

        default:
        {
            assert(false);
        }
        break;
        }
        return result;
    }

    template<>
	inline double Get(const VARIANT& var)
	{
		double result{};

        switch (var.vt)
        {
        case VT_NULL:
        case VT_EMPTY:
        {
        }
        break;

        case VT_UNKNOWN:
        case VT_DISPATCH:
        {
            if (var.punkVal)
            {
                SharedPtr<IFutureValue> futureValue;

                if (SUCCEEDED(var.punkVal->QueryInterface(IID_IFutureValue, (void**)&futureValue.p)))
                {
                    result = Get<double>(futureValue->Get());
                }
            }
        }
        break;

        case VT_BSTR:
        {
            Variant temp(var);

            if (VariantToFloat(temp))
            {
                result = temp.dblVal;
            }
            else
            {
                result = std::stod(var.bstrVal);
            }
        }
        break;

        case VT_DATE:
        case VT_R8:
        {
            result = var.dblVal;
        }
        break;

        case VT_R4:
        {
            result = double(var.fltVal);
        }
        break;

        case VT_BOOL:
        {
            result = double(var.boolVal != VARIANT_FALSE ? 1 : 0);
        }
        break;

        case VT_I1:
        {
            result = double(var.cVal);
        }
        break;

        case VT_UI1:
        {
            result = double(var.bVal);
        }
        break;

        case VT_I2:
        {
            result = double(var.iVal);
        }
        break;

        case VT_UI2:
        {
            result = double(var.uiVal);
        }
        break;

        case VT_I4:
        {
            result = double(var.lVal);
        }
        break;

        case VT_UI4:
        {
            result = double(var.ulVal);
        }
        break;

        case VT_I8:
        {
            result = double(var.llVal);
        }
        break;

        case VT_UI8:
        {
            result = double(var.ullVal);
        }
        break;

        default:
        {
            assert(false);
        }
        break;
        }
        return result;
    }

    template<>
	inline SharedPtr<IValueCollection> Get(const VARIANT& var)
	{
		SharedPtr<IValueCollection> result;

        switch (var.vt)
        {
        case VT_UNKNOWN:
        case VT_DISPATCH:
        {
            if (var.punkVal)
            {
                SharedPtr<IFutureValue> futureValue;

                if (SUCCEEDED(var.punkVal->QueryInterface(IID_IFutureValue, (void**)&futureValue.p)))
                {
                    result = Get<SharedPtr<IValueCollection>>(futureValue->Get());
                }
                else
                {				
                    SharedPtr<IStream> stream;

                    if (SUCCEEDED(var.punkVal->QueryInterface(IID_IStream, (void**)&stream.p)))
                    {
                        result = MakeShared<ValueCollection>();

                        if (SUCCEEDED(stream->Seek({}, STREAM_SEEK_SET, nullptr)))
                        {
                            size_t id = 0;
                            BYTE byte;

                            while (S_OK == stream->Read(&byte, 1, nullptr))
                            {
                                class CollectionKey
                                    : public ICollectionKey
                                {
                                public:
                                    constexpr CollectionKey(size_t id) noexcept
                                        : m_id{ id }
                                    {
                                    }

                                    const char* Name() const noexcept override
                                    {
                                        return "";
                                    }

                                    size_t Id() const noexcept override
                                    {
                                        return m_id;
                                    }

                                private:
                                    const size_t m_id;
                                };
                                result->Set(CollectionKey(id++), byte);
                            }
                        }
                    }
                    else
                    {
                        var.punkVal->QueryInterface(IID_IValueCollection, (void**)&result.p);
                    }
                }
            }
        }
        break;
        }
        return result;
    }

    template<>
	inline SharedPtr<IStream> Get(const VARIANT& var)
	{
		SharedPtr<IStream> result;

        switch (var.vt)
        {
        case VT_UNKNOWN:
        case VT_DISPATCH:
        {
            if (var.punkVal)
            {
                SharedPtr<IFutureValue> futureValue;

                if (SUCCEEDED(var.punkVal->QueryInterface(IID_IFutureValue, (void**)&futureValue.p)))
                {
                    result = Get<SharedPtr<IStream>>(futureValue->Get());
                }
                else
                {               
                    var.punkVal->QueryInterface(IID_IStream, (void**)&result.p);
                }
            }
        }
        break;
        }
        return result;
    }

    template<>
	inline SharedPtr<IUnknown> Get(const VARIANT& var)
	{
		SharedPtr<IUnknown> result;

        switch (var.vt)
        {
        case VT_UNKNOWN:
        case VT_DISPATCH:
        {
            if (var.punkVal)
            {
                SharedPtr<IFutureValue> futureValue;

                if (SUCCEEDED(var.punkVal->QueryInterface(IID_IFutureValue, (void**)&futureValue.p)))
                {
                    result = Get<SharedPtr<IUnknown>>(futureValue->Get());
                }
                else
                {
                    var.punkVal->QueryInterface(IID_IUnknown, (void**)&result.p);
                }
            }
        }
        break;
        }
        return result;
    }

    template<>
	inline Variant Get(const VARIANT& var)
	{
        switch (var.vt)
        {
        case VT_UNKNOWN:
        case VT_DISPATCH:
        {
            if (var.punkVal)
            {
                SharedPtr<IFutureValue> futureValue;

                if (SUCCEEDED(var.punkVal->QueryInterface(IID_IFutureValue, (void**)&futureValue.p)))
                {
                    return futureValue->Get();
                }
            }
        }
        break;
        }        
        return var;
    }

    template<>
    inline SharedPtr<IFutureValue> Get(const VARIANT& var)
    {
        SharedPtr<IFutureValue> result;

        switch (var.vt)
        {
        case VT_UNKNOWN:
        case VT_DISPATCH:
        {
            if (var.punkVal)
            {
                var.punkVal->QueryInterface(IID_IFutureValue, (void**)&result.p);
            }
        }
        break;
        }
        return result;
    }

    class Key
        : public ICollectionKey
    {
	private:
		const char* m_name;
		const size_t m_id;

    public:
		explicit Key(const char* name) noexcept
			: m_name{ name ? name : "" }
			, m_id{ !name || !*name ? 0 : std::hash<std::string>{}(name) }
		{
		}

        explicit Key(const std::string& name) noexcept
            : m_name{ name.c_str()}
            , m_id{ name.empty() ? 0 : std::hash<std::string>{}(name)}
        {
        }

		constexpr explicit Key(size_t id) noexcept
			: m_name{ "" }
			, m_id{ id }
		{
		}

		constexpr Key(int id) noexcept
			: m_name{ "" }
			, m_id{ static_cast<size_t>(id) }
		{
		}

		Key(const Key&) = delete;
		Key& operator=(Key&) = delete;

		const char* Name() const noexcept override
		{
			return m_name;
		}

		size_t Id() const noexcept override
		{
			return m_id;
		}

		operator size_t() const noexcept
		{
			return m_id;
		}

		operator const char*() const noexcept
		{
			return m_name;
		}

        operator std::pair<size_t, std::string>() const
        {
            return { m_id, m_name };
        }

    public:
        bool Has(const IValueCollection* valueCollection) const noexcept
        {
            if (valueCollection)
            {
                return valueCollection->Has(*this);
            }
            return false;
        }

        void Remove(IValueCollection* valueCollection) const noexcept
        {
            if (valueCollection)
            {
                valueCollection->Remove(*this);
            }
        }

        template<class I>
        bool Has(const I* p) const noexcept
        {
            if (p)
            {
                SharedPtr<IValueCollection> valueCollection;

                if (SUCCEEDED(((I*)p)->QueryInterface(IID_IValueCollection, (void**)&valueCollection.p)))
                {
                    return Has(valueCollection);
                }
            }
            return false;
        }
        
        template<class I>
        void Remove(const I* p) const noexcept
        {
            if (p)
            {
                SharedPtr<IValueCollection> valueCollection;

                if (SUCCEEDED(((I*)p)->QueryInterface(IID_IValueCollection, (void**)&valueCollection.p)))
                {
                    return Remove(valueCollection);
                }
            }
        }

        template<class T>
        T Get(const IValueCollection* valueCollection) const
        {
            if (valueCollection)
            {
                return VariantValue::Get<T>(valueCollection->Get(*this));
            }
            return {};
        }

        template<class T>
        std::optional<T> TryGet(const IValueCollection* valueCollection) const
        {
            if (valueCollection)
            {
                bool success = false;
                const auto v = valueCollection->Get(*this, {}, &success);

                if (success)
                {
                    if (v.vt == VT_UNKNOWN && v.punkVal)
                    {
                        SharedPtr<IFutureValue> futureValue;

                        if (SUCCEEDED(v.punkVal->QueryInterface(IID_IFutureValue, (void**)&futureValue.p)))
                        {
                            if (!futureValue->Wait(0))
                            {
                                return {};
                            }
                        }
                    }
                    return VariantValue::Get<T>(v);
                }
            }
            return {};
        }

        template<class T, class I>
        T Get(const I* p) const
        {
            if (p)
            {
                SharedPtr<IValueCollection> valueCollection;

                if (SUCCEEDED(((I*)p)->QueryInterface(IID_IValueCollection, (void**)&valueCollection.p)))
                {
                    return Get<T>(valueCollection);
                }
            }
            return {};
        }

        template<class T>
		void Set(IValueCollection* valueCollection, const T val) const
		{
			if (valueCollection)
			{
				valueCollection->Set(*this, val);
			}
		}

		void Set(IValueCollection* valueCollection, const nullptr_t&) const
		{
			if (valueCollection)
			{
                Variant varNull;
                varNull.vt = VT_NULL;
				valueCollection->Set(*this, std::move(varNull));
			}
		}

		void Set(IValueCollection* valueCollection, Variant&& val) const
		{
			if (valueCollection)
			{
				valueCollection->Set(*this, std::move(val));
			}
		}

        template<class T>
		void Set(IValueCollection* valueCollection, const SharedPtr<T>& val) const
		{
			if (valueCollection)
			{
				valueCollection->Set(*this, val.p);
			}
		}

        template<class T>
		void Set(IValueCollection* valueCollection, SharedPtr<T>&& val) const
		{
			if (valueCollection)
			{
				valueCollection->Set(*this, val.Detach());
			}
		}

        template<class T>
		void Set(IValueCollection* valueCollection, const std::vector<uint8_t>& val) const
		{
			if (valueCollection)
			{
				valueCollection->Set(*this, val);
			}
		}

        template<class T>
		void Set(IValueCollection* valueCollection, std::vector<uint8_t>&& val) const
		{
			if (valueCollection)
			{
				valueCollection->Set(*this, std::move(val));
			}
		}

        template<class I, class T>
		void Set(I* p, const T val) const
		{
			if (p)
			{
				SharedPtr<IValueCollection> valueCollection;

				if (SUCCEEDED(p->QueryInterface(IID_IValueCollection, (void**)&valueCollection.p)))
				{
					Set(valueCollection.p, val);
				}
			}
		}

        template<class I>
		void Set(I* p, Variant&& val) const
		{
			if (p)
			{
				SharedPtr<IValueCollection> valueCollection;

				if (SUCCEEDED(p->QueryInterface(IID_IValueCollection, (void**)&valueCollection.p)))
				{
					Set(valueCollection.p, std::move(val));
				}
			}
		}
        
        template<class I, class T>
		void Set(I* p, const SharedPtr<T>& val) const
		{
			if (p)
			{
				SharedPtr<IValueCollection> valueCollection;

				if (SUCCEEDED(p->QueryInterface(IID_IValueCollection, (void**)&valueCollection.p)))
				{
					Set(valueCollection.p, val);
				}
			}
		}
        
        template<class I, class T>
		void Set(I* p, SharedPtr<T>&& val) const
		{
			if (p)
			{
				SharedPtr<IValueCollection> valueCollection;

				if (SUCCEEDED(p->QueryInterface(IID_IValueCollection, (void**)&valueCollection.p)))
				{
					Set(valueCollection.p, std::move(val));
				}
			}
		}

        template<class I, class T>
		void Set(I* p, std::vector<uint8_t>& val) const
		{
			if (p)
			{
				SharedPtr<IValueCollection> valueCollection;

				if (SUCCEEDED(p->QueryInterface(IID_IValueCollection, (void**)&valueCollection.p)))
				{
					Set(valueCollection.p, val);
				}
			}
		}
        
        template<class I, class T>
		void Set(I* p, std::vector<uint8_t>&& val) const
		{
			if (p)
			{
				SharedPtr<IValueCollection> valueCollection;

				if (SUCCEEDED(p->QueryInterface(IID_IValueCollection, (void**)&valueCollection.p)))
				{
					Set(valueCollection.p, std::move(val));
				}
			}
		}
    };
} // namespace VariantValue

inline std::string GetHomeDirectoryA()
{
    char path[2049] = { 0 };

    DWORD offset = 0;

    offset = GetEnvironmentVariableA(
        "HOMEDRIVE"
        , path, 2048);

    if (offset >= 2048)
    {
        throw std::runtime_error("buffer overflow");
    }
    GetEnvironmentVariableA(
        "HOMEPATH"
        , path+offset, 2048-offset);
    return path;
}