#pragma once

#include "IAudioSession.h"
#include "LayerCake.h"
#include "RaopEndpoint.h"
#include "airplay2/Ap2Crypto.h"
#include "airplay2/Ap2Decoder.h"
#include "airplay2/Ap2Playback.h"
#include <atomic>
#include <condition_variable>
#include <deque>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>

#include "sockpp/tcp_acceptor.h"

class SuspendInhibitor;

namespace AirPlay2
{
    class PtpClock;

    enum class StreamType : int
    {
        Realtime = 96,
        Buffered = 103,
    };

    // one decrypted (but still encoded) audio packet
    struct AudioFrame
    {
        uint32_t    seq{ 0 };
        uint32_t    timestamp{ 0 };
        uint32_t    ssrc{ 0 };
        Bytes       payload;
    };

    // decrypts an AirPlay 2 audio packet:
    // [4 seq/flags][4 timestamp][4 ssrc][ciphertext][16 tag][8 nonce] (AAD = timestamp + ssrc)
    bool DecryptAudioPacket(const uint8_t* packet, size_t len, const Bytes& key, AudioFrame& frame);

    // difference a - b of two 23 bit sequence numbers of buffered audio (in the range [-2^22, 2^22))
    int32_t SeqDiff(uint32_t a, uint32_t b) noexcept;

    // true if the peer of the connected socket has the IP address "host" (the RTSP client's address),
    // which is only compared if it is a numeric IPv4 address
    bool IsPeerAddress(const sockpp::socket& socket, const std::string& host) noexcept;

    // waits up to "ms" milliseconds until the socket is readable (or has a pending connection)
    bool WaitReadable(const sockpp::socket& socket, int ms) noexcept;

    // FLUSHBUFFERED requests are based on sequence numbers: RTP timestamps may jump arbitrarily
    // (e.g. when skipping to the next track) but the sequence numbers of the stream are continuous
    class FlushTracker
    {
    public:
        // immediate flush: everything before untilSeq is dropped
        void Immediate(uint32_t untilSeq);
        // deferred flush: [fromSeq, untilSeq) is dropped
        void Deferred(uint32_t fromSeq, uint32_t untilSeq);
        bool IsFlushed(uint32_t seq) const noexcept;
        // the stream reached seq (in receive order): finished flushes are removed
        void OnFrame(uint32_t seq) noexcept;
        bool Empty() const noexcept { return !m_immediateUntil.has_value() && m_deferred.empty(); }
        void Clear() noexcept;

        // at most this many deferred flushes are pending (the oldest are dropped)
        static constexpr size_t MaxDeferred = 64;

    private:
        struct Range
        {
            uint32_t from;
            uint32_t until;
        };
        std::optional<uint32_t> m_immediateUntil;
        std::deque<Range>       m_deferred;
    };

    struct FlushRequest
    {
        std::optional<uint32_t> fromSeq;
        std::optional<uint32_t> fromTimestamp;
        std::optional<uint32_t> untilSeq;
        uint32_t                untilTimestamp{ 0 };
    };

    struct Ap2SessionParams
    {
        StreamType  type{ StreamType::Buffered };
        AudioFormat format;             // initial / realtime format
        Bytes       sharedKey;          // "shk" (32 bytes)
        std::string clientID;           // remote address of the sender
        uint16_t    remoteControlPort{ 0 }; // the sender's control port (realtime resend requests), 0 = unknown
    };

    // maps the RTP timestamps of the stream to the (local) time the audio is due to be heard
    struct Anchor
    {
        uint32_t                rtp{ 0 };
        std::optional<int64_t>  networkNs;          // PTP time, converted with the current clock offset when used
        uint64_t                clockId{ 0 };       // PTP clock (timeline) of networkNs
        std::optional<int64_t>  localNs;            // without PTP: local time (or the last conversion of networkNs)
        bool                    fromSender{ true }; // false: made up locally, the sender gave no usable timing
    };

    // AirPlay 2 audio stream: receives (buffered: TCP, realtime: RTP/UDP), decrypts and queues the
    // encoded audio; the player thread decodes it and plays every frame at the time the anchor
    // (SETRATEANCHORTIME, or the realtime sync packets) asks for, in sync with the other speakers
    // of a group (see Ap2AudioSession.cpp)
    class Ap2AudioSession
        : public IAudioSession
        , public IRtpRequestHandler
    {
    public:
        Ap2AudioSession(SharedPtr<IValueCollection> config, Ap2SessionParams params, std::shared_ptr<PtpClock> clock);
        ~Ap2AudioSession() override;

        Ap2AudioSession(const Ap2AudioSession&) = delete;
        Ap2AudioSession& operator=(const Ap2AudioSession&) = delete;

        uint16_t GetDataPort() const noexcept { return m_dataPort; }
        uint16_t GetControlPort() const noexcept;

        // announced to the sender: iOS sends buffered audio up to this far ahead (minutes of AAC),
        // which covers Wi-Fi drops
        static constexpr uint64_t AudioBufferSize = 8 * 1024 * 1024;

        // upper limit of the (encoded) audio held in the queue and the history: a sender that
        // respects "audioBufferSize" never gets close, a malicious one is throttled (buffered) or
        // its oldest frames are dropped (realtime)
        static constexpr size_t MaxBufferedBytes = 3 * AudioBufferSize;
        // the frame count is limited as well (each frame has some overhead): > 4 minutes of
        // 352-frame ALAC packets, the byte limit is reached first with real audio
        static constexpr size_t MaxQueuedFrames = 32768;

        // decoded audio kept in the pipe to the audio output (the time between decoding and the device)
        static constexpr int64_t PipeTargetNs = 40'000'000;
        // a new anchor which moves the playback by less than this is a refinement (no restart)
        static constexpr int64_t AnchorToleranceNs = 20'000'000;
        // without audio the output stays open this long (silence), so playback resumes at once
        static constexpr int64_t LingerNs = 30'000'000'000LL;
        // realtime sync packets: the anchor is shifted by this many frames (found by shairport-sync)
        static constexpr uint32_t RealtimeLatencyFudge = 11025;

        // SETRATEANCHORTIME
        void SetRateAnchor(double rate, std::optional<uint32_t> rtpTime, std::optional<int64_t> networkTimeNs, uint64_t clockId);

        // realtime streams: timing announcement of the sender (control port)
        void SetRealtimeSync(const RealtimeSync& sync);

        // FLUSHBUFFERED
        void FlushBuffered(const FlushRequest& request);

        // number of queued (not yet played) frames - for testing
        size_t GetQueuedFrames() const;

        // stops the session (TEARDOWN of the stream)
        void Stop() noexcept;

        // IAudioSession
        void Flush(unsigned int seq = 0) noexcept override;
        const std::string& GetClientID() const noexcept override { return m_params.clientID; }
        void ResetProgess() noexcept override;
        int GetProgressTime() const noexcept override;
        bool IsPlaying() const noexcept override;
        uint64_t GetSamplingFreq() const noexcept override;
        std::string GetConnectionInfo() const override;

        // feeds a raw (encrypted) audio packet - exposed for testing
        // returns false if the packet couldn't be decrypted
        bool OnPacket(const uint8_t* data, size_t len);

        // feeds a packet of the control port (realtime sync / resent audio) - exposed for testing
        void OnControlPacket(const uint8_t* data, size_t len);

        // encoded audio held by the session (queue and history) - for testing
        size_t GetBufferedBytes() const;

        // the current anchor (for testing)
        std::optional<Anchor> GetAnchor() const;

        // smoothed timing error of the playback [ns], positive = late; false if not playing in sync
        bool GetSyncError(int64_t& errorNs) const noexcept;

    protected:
        // IRtpRequestHandler (realtime data and control port)
        void OnRequest(RtpEndpoint* endpoint, std::unique_ptr<RtpPacket>&& packet) override;

    private:
        bool OnAudioPacket(const uint8_t* data, size_t len, bool resent);
        void SendResendRequest(uint16_t first, uint16_t count) noexcept;

        void RunBufferedReceiver() noexcept;
        void ReadBufferedConnection(sockpp::tcp_socket& socket);   // may throw (caught by RunBufferedReceiver)
        void RunPlayer() noexcept;

        void EnqueueFrame(AudioFrame&& frame, std::optional<SequenceGapDetector::Gap>* gap);
        bool ShouldPlay() const noexcept;
        bool IsFlushed(const AudioFrame& frame) const noexcept;

        // anchor handling (m_mtx held)
        void SetAnchor(Anchor anchor, bool playing);
        std::optional<int64_t> AnchorBase(const Anchor& anchor) const;
        std::optional<int64_t> DueTime(uint32_t rtp);

        // m_queue / m_history modifications which keep m_bufferedBytes up to date (m_mtx held)
        void PopQueueFront() noexcept;
        void RecountBufferedBytes() noexcept;
        void RequeueHistory();
        void TrimHistory() noexcept;

        // player thread, called with m_mtx held (released in between)
        void StartAudio(std::unique_lock<std::mutex>& lock, int64_t startFillNs);
        void PlayStep(std::unique_lock<std::mutex>& lock);

        // player thread helpers (called without holding m_mtx)
        struct OutputTiming
        {
            int64_t pipeNs{ 0 };        // audio in the pipe, not yet taken by the output
            int64_t latencyNs{ 0 };     // reported by the output (or a default)
            bool    latencyReported{ false };
            int64_t nextHeardNs{ 0 };   // when the next sample written to the pipe will be heard
            bool    reading{ false };   // the output has started to take audio
        };
        bool StartOutput(const AudioFormat& format);
        void StopOutput() noexcept;
        void DiscardOutput() noexcept;
        bool CheckOutput();
        void UpdateGain(bool force);
        OutputTiming MeasureOutput(int64_t nowNs) const;
        std::optional<uint32_t> HeardPosition() const;
        void TrackOutputDelay(const OutputTiming& timing, int64_t nowNs);
        void TopUpSilence(const OutputTiming& timing);
        void WriteSilence(int64_t frames);
        void WriteGap(int frames);
        void WritePcm(const std::vector<float>& pcm);
        void PlayFrame(const AudioFrame& frame, int skipFrames);
        void AdvanceCursor(uint32_t rtp) noexcept;
        AudioFormat FormatOf(const AudioFrame& frame);

    private:
        const SharedPtr<IValueCollection>   m_config;
        const Ap2SessionParams              m_params;
        const std::shared_ptr<PtpClock>     m_clock;
        const std::string                   m_audioDevice;

        std::unique_ptr<RtpEndpoint>        m_controlEndpoint;
        std::unique_ptr<RtpEndpoint>        m_realtimeEndpoint;
        // the endpoints for the endpoint threads (the unique_ptrs change in Stop())
        std::atomic<RtpEndpoint*>           m_realtimeEndpointPtr{ nullptr };
        std::atomic<RtpEndpoint*>           m_controlEndpointPtr{ nullptr };
        std::unique_ptr<sockpp::tcp_acceptor> m_acceptor;
        uint16_t                            m_dataPort{ 0 };

        std::atomic_bool                    m_stop{ false };
        std::thread                         m_receiverThread;
        std::thread                         m_playerThread;

        mutable std::mutex                  m_mtx;
        std::condition_variable             m_cond;
        std::condition_variable             m_condSpace;
        std::deque<AudioFrame>              m_queue;
        std::deque<AudioFrame>              m_history;
        size_t                              m_bufferedBytes{ 0 };   // payload bytes in m_queue, m_history and the frame being played

        // playback state (guarded by m_mtx)
        double                              m_rate{ 0. };
        std::optional<Anchor>               m_anchor;
        bool                                m_restartPending{ false };
        FlushTracker                        m_flush;
        std::optional<uint32_t>             m_lastReceivedSeq;
        SequenceGapDetector                 m_gapDetector;
        bool                                m_realtimeSyncLogged{ false };
        bool                                m_audioStarted{ false };    // written by the player only
        uint32_t                            m_cursorRtp{ 0 };           // RTP time of the next sample to write (player)

        // output (player thread only)
        SharedPtr<BlobStream>               m_pcm;
        std::future<int>                    m_playAudio;
        PcmFormat                           m_pcmFormat;
        uint64_t                            m_headerSize{ 0 };
        int64_t                             m_outputStartNs{ 0 };
        int64_t                             m_settleFromNs{ 0 };    // 0: the output hasn't started reading yet
        int64_t                             m_discardNs{ 0 };       // last discard of the output
        int64_t                             m_timingResetNs{ 0 };   // the output was opened / discarded
        int64_t                             m_writtenFrames{ 0 };   // written to the pipe since the output was opened
        DriftController                     m_outputDelay;          // (filters when the stream written will be heard)
        int64_t                             m_lastAudioNs{ 0 };
        int64_t                             m_lastVolumeCheckNs{ 0 };
        int64_t                             m_volume{ 0 };
        bool                                m_volumeValid{ false };
        bool                                m_timerResolution{ false };
        std::unique_ptr<SuspendInhibitor>   m_inhibitor;
        std::unique_ptr<Ap2Decoder>         m_decoder;
        bool                                m_decoderNeedsReset{ false };
        bool                                m_skipNextBlock{ false };
        std::optional<AudioFrame>           m_primer;       // the frame before the start (AAC decoder priming)
        std::optional<uint32_t>             m_resumeRtp;    // after a pause: the first frame which hasn't been heard
        std::optional<uint32_t>             m_playedRtp;    // after a restart: what has been heard (the start without the
                                                            // sender's timing doesn't play it again)
        uint64_t                            m_flushGeneration{ 0 };  // counts the flushes (a frame being played meanwhile is dropped)
        uint64_t                            m_startGeneration{ 0 };  // m_flushGeneration when the playback started (player)
        bool                                m_fadeIn{ false };
        bool                                m_concealing{ false };
        std::vector<float>                  m_lastBlock;    // end of the last audio written (concealment)
        std::vector<float>                  m_scratch;
        std::vector<uint8_t>                m_outBytes;     // integer PCM for the output
        DriftController                     m_drift;
        bool                                m_firstFrameDecoded{ false };
        bool                                m_unknownSsrcLogged{ false };

        // format currently being decoded (for GetConnectionInfo)
        mutable std::mutex                  m_mtxInfo;
        std::optional<AudioFormat>          m_activeFormat;

        std::atomic_int                     m_rtpRate{ 44100 };
        std::atomic_bool                    m_outputActive{ false };
        std::atomic_int64_t                 m_progressFrames{ 0 };
        std::atomic_int64_t                 m_pendingFrames{ 0 };
        std::atomic_bool                    m_syncValid{ false };
        std::atomic_bool                    m_noResendLogged{ false };
        std::atomic_int64_t                 m_syncErrorNs{ 0 };
    };
}
