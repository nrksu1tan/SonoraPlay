#include "airplay2/Ap2AudioSession.h"
#include "airplay2/PtpClock.h"
#include "audio/PlaySound.h"
#include "audio/WaveHeader.h"
#include "SuspendInhibitor.h"
#include "sockpp/tcp_acceptor.h"
#include "sockpp/inet_address.h"
#include <spdlog/spdlog.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <winsock2.h>
#include <ws2tcpip.h>
#include <mmsystem.h>
#pragma comment(lib, "winmm.lib")

// Timed playback
// --------------
// Every audio frame carries an RTP timestamp; the anchor (SETRATEANCHORTIME for buffered streams,
// the sync packets of the control port for realtime streams) says at which PTP network time a
// given RTP timestamp is to be heard. The PTP clock converts that to local time (with the offset it
// tracks continuously, so the drift of the sender's clock is followed).
// The player keeps PipeTargetNs of decoded audio in the pipe to the audio output. The next sample
// written to the pipe will be heard at
//      now + (audio in the pipe) + (latency reported by the output),
// it is due at the anchor's time for its RTP timestamp. Playback starts with silence of exactly
// the right length (or skips what is due already); afterwards the difference is measured
// continuously and corrected by the DriftController with single-frame slips (inaudible): this keeps
// the playback within about a millisecond of the sender's schedule, whatever the drift of the PTP,
// local and audio device clocks, which is what keeps several speakers of a group in sync.
// The output's latency report is only trusted once it has been running for OutputSettleNs (before
// its first render period it covers just its input buffer). The output takes the pipe in chunks of
// a render period, so a single measurement is off by up to +- half a period: before the start, the
// time at which the stream written so far will have been heard is filtered the same way as the
// drift measurements (middle of the range over 100 ms), and the start is computed from it.
//
// Audio format
// ------------
// No resampling: the output runs at the stream's rate. ALAC is written as 16 or 24 bit integer PCM
// (bit-perfect in exclusive mode at 0 dB, except for the single-frame drift slips and the fades
// after gaps), AAC as 32-bit float. Internally the player works with float samples.
//
// Latency
// -------
// The end-to-end latency is decided by the sender, the receiver plays at the anchor time:
//  - buffered (music apps): iOS anchors the start (and every resume after a pause) ahead of the
//    current time and sends audio far ahead of that, so the latency from pressing play to hearing
//    it is iOS' choice (typically ~0.5 - 2 s); the output's own latency is compensated.
//  - realtime: the protocol uses a fixed ~2 s (77175 frames + RealtimeLatencyFudge at 44.1 kHz).
// Pause, skip and stop take effect immediately (the pipe and the device buffer are discarded),
// independent of the latency.

using namespace std;
using namespace std::chrono_literals;

namespace AirPlay2
{
    namespace
    {
        constexpr size_t MaxHistoryFrames = 1024;

        // without a latency report of the output the playback starts after this time anyway
        constexpr int64_t TimingTimeoutNs = 500'000'000;
        // the output's latency report covers only its input buffer until it has rendered a period:
        // it's trusted this long after the output started reading
        constexpr int64_t OutputSettleNs = 100'000'000;
        // after a discard the output refills its device buffer
        constexpr int64_t DiscardSettleNs = 30'000'000;
        // assumed if the output doesn't report its latency (shared mode WASAPI is about this)
        constexpr int64_t DefaultOutputLatencyNs = 40'000'000;
        // an anchor further ahead than this is wrong (clock problems): play without synchronization
        constexpr int64_t MaxAnchorLeadNs = 10'000'000'000LL;
        // a resume continues from the pause position if the sender's anchor is at most this much before it
        constexpr int64_t MaxResumeLeadNs = 5'000'000'000LL;
        // realtime: wait this long (queued audio) for the sender's timing before playing without it
        constexpr int64_t RealtimeSyncWaitNs = 2'000'000'000LL;
        // a timestamp jump without timing information from the sender: restart the playback
        constexpr int64_t TimelineJumpNs = 2'000'000'000LL;

        // after a restart without the sender's timing: frames up to this far before the heard position count as heard
        // (the history holds about 8 s; further back is another timeline, e.g. the next track)
        constexpr int64_t HeardWindowNs = 30'000'000'000LL;
        constexpr int64_t VolumeCheckNs = 20'000'000;
        constexpr int64_t InactiveNs = 1'000'000'000LL;

        constexpr int FadeInFrames = 128;           // ~3 ms: after starts and gaps
        constexpr int ConcealFadeFrames = 256;      // ~6 ms: missing audio fades out
        constexpr int ConcealTailFrames = 512;      // audio kept for the concealment

        uint32_t ReadBE32(const uint8_t* p) noexcept
        {
            return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
        }

        // true if timestamp a is before b (RTP timestamps wrap around)
        bool TsBefore(uint32_t a, uint32_t b) noexcept
        {
            return static_cast<int32_t>(a - b) < 0;
        }

        double Ms(int64_t ns) noexcept
        {
            return static_cast<double>(ns) / 1e6;
        }
    }

    bool DecryptAudioPacket(const uint8_t* packet, size_t len, const Bytes& key, AudioFrame& frame)
    {
        // header (12) + tag (16) + nonce (8)
        if (len < 12 + 16 + 8 || key.size() != 32)
        {
            return false;
        }
        frame.seq = ReadBE32(packet) & 0x7fffff;
        frame.timestamp = ReadBE32(packet + 4);
        frame.ssrc = ReadBE32(packet + 8);

        const size_t cipherLen = len - 12 - 16 - 8;
        uint8_t nonce[12] = {};
        memcpy(nonce + 4, packet + len - 8, 8);

        frame.payload.resize(cipherLen);

        return Crypto::ChaChaDecrypt(key.data(), nonce, packet + 4, 8,
            packet + 12, cipherLen, packet + 12 + cipherLen, frame.payload.data());
    }

    bool WaitReadable(const sockpp::socket& socket, int ms) noexcept
    {
        const auto handle = socket.handle();
        fd_set set;
        FD_ZERO(&set);
        FD_SET(handle, &set);
        timeval tv{ ms / 1000, (ms % 1000) * 1000 };
        return ::select(0, &set, nullptr, nullptr, &tv) > 0;
    }

    bool IsPeerAddress(const sockpp::socket& socket, const string& host) noexcept
    {
        string ip = host;

        // IPv4 mapped IPv6 address
        if (ip.rfind("::ffff:", 0) == 0 || ip.rfind("::FFFF:", 0) == 0)
        {
            ip.erase(0, 7);
        }
        in_addr expected{};

        if (ip.empty() || inet_pton(AF_INET, ip.c_str(), &expected) != 1)
        {
            // not an IPv4 address: nothing to compare with
            return true;
        }
        sockaddr_storage addr{};
        socklen_t addrLen = static_cast<socklen_t>(sizeof(addr));

        if (::getpeername(socket.handle(), reinterpret_cast<sockaddr*>(&addr), &addrLen) != 0)
        {
            return false;
        }
        if (addr.ss_family != AF_INET)
        {
            return true;
        }
        return memcmp(&reinterpret_cast<const sockaddr_in*>(&addr)->sin_addr, &expected, sizeof(expected)) == 0;
    }

    int32_t SeqDiff(uint32_t a, uint32_t b) noexcept
    {
        // sign extend the 23 bit difference
        const uint32_t d = (a - b) & 0x7fffff;
        return (d & 0x400000) ? static_cast<int32_t>(d) - 0x800000 : static_cast<int32_t>(d);
    }

    void FlushTracker::Immediate(uint32_t untilSeq)
    {
        m_immediateUntil = untilSeq & 0x7fffff;
        // pending deferred flushes are obsolete (that's what shairport-sync does, too)
        m_deferred.clear();
    }

    void FlushTracker::Deferred(uint32_t fromSeq, uint32_t untilSeq)
    {
        fromSeq &= 0x7fffff;
        untilSeq &= 0x7fffff;

        if (SeqDiff(untilSeq, fromSeq) > 0)
        {
            // every flush request adds a range which is checked for every frame: keep the list short
            while (m_deferred.size() >= MaxDeferred)
            {
                m_deferred.pop_front();
            }
            m_deferred.push_back({ fromSeq, untilSeq });
        }
    }

    bool FlushTracker::IsFlushed(uint32_t seq) const noexcept
    {
        if (m_immediateUntil.has_value() && SeqDiff(seq, m_immediateUntil.value()) < 0)
        {
            return true;
        }
        for (const auto& range : m_deferred)
        {
            if (SeqDiff(seq, range.from) >= 0 && SeqDiff(seq, range.until) < 0)
            {
                return true;
            }
        }
        return false;
    }

    void FlushTracker::OnFrame(uint32_t seq) noexcept
    {
        if (m_immediateUntil.has_value() && SeqDiff(seq, m_immediateUntil.value()) >= 0)
        {
            spdlog::debug("AirPlay2: immediate flush until seq {} completed at seq {}", m_immediateUntil.value(), seq);
            m_immediateUntil.reset();
        }
        for (auto i = m_deferred.begin(); i != m_deferred.end();)
        {
            if (SeqDiff(seq, i->until) >= 0)
            {
                spdlog::debug("AirPlay2: deferred flush [{}, {}) completed at seq {}", i->from, i->until, seq);
                i = m_deferred.erase(i);
            }
            else
            {
                ++i;
            }
        }
    }

    void FlushTracker::Clear() noexcept
    {
        m_immediateUntil.reset();
        m_deferred.clear();
    }


    Ap2AudioSession::Ap2AudioSession(SharedPtr<IValueCollection> config, Ap2SessionParams params, shared_ptr<PtpClock> clock)
        : m_config(move(config))
        , m_params(move(params))
        , m_clock(move(clock))
        , m_audioDevice(VariantValue::Key("AudioDevice").TryGet<string>(m_config).value_or("default"s))
        , m_drift(m_params.format.sampleRate)
    {
        if (m_params.sharedKey.size() != 32)
        {
            throw runtime_error("invalid stream key");
        }
        if (!Ap2Decoder::IsAvailable())
        {
            throw runtime_error("no audio decoder available");
        }
        m_rtpRate = m_params.format.sampleRate > 0 ? m_params.format.sampleRate : 44100;
        m_pcmFormat = OutputFormatFor(m_params.format);

        try
        {
            // realtime: resend requests are sent to the sender's control port
            const uint16_t remoteControlPort = m_params.type == StreamType::Realtime ? m_params.remoteControlPort : 0;

            m_controlEndpoint = make_unique<RtpEndpoint>(this, m_params.clientID, remoteControlPort);
            m_controlEndpointPtr = m_controlEndpoint.get();

            if (m_params.type == StreamType::Realtime)
            {
                m_realtimeEndpoint = make_unique<RtpEndpoint>(this, m_params.clientID);
                m_realtimeEndpointPtr = m_realtimeEndpoint.get();
                m_dataPort = m_realtimeEndpoint->GetPort();

                // realtime audio doesn't wait for SETRATEANCHORTIME
                m_rate = 1.;
            }
            else
            {
                m_acceptor = make_unique<sockpp::tcp_acceptor>();

                if (!m_acceptor->open(sockpp::inet_address(static_cast<in_port_t>(0))))
                {
                    throw runtime_error("could not open the buffered audio port");
                }
                m_dataPort = sockpp::inet_address(m_acceptor->address()).port();
                m_receiverThread = thread([this]() { RunBufferedReceiver(); });
            }
            m_playerThread = thread([this]() { RunPlayer(); });
        }
        catch (...)
        {
            // the destructor isn't called: stop the endpoint threads (which call back into this object)
            // and join the threads already started (a joinable std::thread would terminate the program)
            Stop();
            throw;
        }
        spdlog::info("AirPlay2: {} audio session for {} on data port {}",
            m_params.type == StreamType::Realtime ? "realtime" : "buffered", m_params.clientID, m_dataPort);
    }

    Ap2AudioSession::~Ap2AudioSession()
    {
        Stop();
    }

    void Ap2AudioSession::Stop() noexcept
    {
        if (m_stop.exchange(true))
        {
            return;
        }
        {
            const lock_guard<mutex> guard(m_mtx);
            m_cond.notify_all();
            m_condSpace.notify_all();
        }
        m_realtimeEndpointPtr = nullptr;
        m_controlEndpointPtr = nullptr;

        // the realtime endpoint first: its thread may send resend requests with the control endpoint
        m_realtimeEndpoint.reset();
        m_controlEndpoint.reset();

        try
        {
            if (m_receiverThread.joinable())
            {
                m_receiverThread.join();
            }
            if (m_playerThread.joinable())
            {
                m_playerThread.join();
            }
        }
        catch (...)
        {
        }
        if (m_acceptor)
        {
            m_acceptor->close();
        }
    }

    uint16_t Ap2AudioSession::GetControlPort() const noexcept
    {
        return m_controlEndpoint ? m_controlEndpoint->GetPort() : 0;
    }

    void Ap2AudioSession::OnRequest(RtpEndpoint* endpoint, unique_ptr<RtpPacket>&& packet)
    {
        if (endpoint && endpoint == m_realtimeEndpointPtr.load())
        {
            // realtime packets: RTP header (version, payload type, 16-bit sequence number)
            OnAudioPacket(packet->data(), packet->size(), false);
        }
        else if (endpoint && endpoint == m_controlEndpointPtr.load())
        {
            OnControlPacket(packet->data(), packet->size());
        }
        PutPacketToPool(move(packet));
    }

    bool Ap2AudioSession::OnPacket(const uint8_t* data, size_t len)
    {
        return OnAudioPacket(data, len, false);
    }

    bool Ap2AudioSession::OnAudioPacket(const uint8_t* data, size_t len, bool resent)
    {
        AudioFrame frame;

        if (!DecryptAudioPacket(data, len, m_params.sharedKey, frame))
        {
            spdlog::debug("AirPlay2: failed to decrypt {}audio packet ({} bytes)", resent ? "resent "s : ""s, len);
            return false;
        }
        if (m_params.type == StreamType::Realtime)
        {
            // realtime packets carry a random SSRC, the format is defined by SETUP
            frame.ssrc = 0xffffffff;

            // realtime packets: 2 byte sequence number
            frame.seq &= 0xffff;
        }
        optional<SequenceGapDetector::Gap> gap;
        EnqueueFrame(move(frame), resent ? nullptr : &gap);

        if (gap.has_value())
        {
            SendResendRequest(gap->first, gap->count);
        }
        return true;
    }

    void Ap2AudioSession::OnControlPacket(const uint8_t* data, size_t len)
    {
        if (m_params.type != StreamType::Realtime || !data || len < 4)
        {
            // buffered streams: nothing of interest on the control port
            return;
        }
        const uint8_t type = data[1] & 0x7f;

        if (type == 0x57)
        {
            // timing announcement (0xD7)
            RealtimeSync sync;

            if (ParseRealtimeSync(data, len, sync))
            {
                SetRealtimeSync(sync);
            }
        }
        else if (type == 0x56)
        {
            // resent audio packet (0xD6): 4 byte header followed by the original packet
            OnAudioPacket(data + 4, len - 4, true);
        }
    }

    void Ap2AudioSession::SendResendRequest(uint16_t first, uint16_t count) noexcept
    {
        RtpEndpoint* const endpoint = m_controlEndpointPtr.load();

        if (!endpoint || m_params.remoteControlPort == 0)
        {
            if (!m_noResendLogged)
            {
                m_noResendLogged = true;
                spdlog::debug("AirPlay2: {} packets lost, the sender's control port is unknown: no resend request", count);
            }
            return;
        }
        const auto request = BuildResendRequest(first, count);

        if (endpoint->SendTo(request.data(), request.size()))
        {
            spdlog::debug("AirPlay2: requested {} lost packets from seq {}", count, first);
        }
        else
        {
            spdlog::debug("AirPlay2: failed to send a resend request");
        }
    }

    void Ap2AudioSession::PopQueueFront() noexcept
    {
        m_bufferedBytes -= min(m_bufferedBytes, m_queue.front().payload.size());
        m_queue.pop_front();
    }

    void Ap2AudioSession::RecountBufferedBytes() noexcept
    {
        m_bufferedBytes = 0;

        for (const auto* frames : { &m_queue, &m_history })
        {
            for (const auto& f : *frames)
            {
                m_bufferedBytes += f.payload.size();
            }
        }
    }

    void Ap2AudioSession::RequeueHistory()
    {
        // frames which went to the output (but maybe weren't heard) are played again if the next
        // anchor asks for them, e.g. after a pause; the others are dropped when they're too late
        m_queue.insert(m_queue.begin(), make_move_iterator(m_history.begin()), make_move_iterator(m_history.end()));
        m_history.clear();
    }

    void Ap2AudioSession::TrimHistory() noexcept
    {
        while (m_history.size() > MaxHistoryFrames)
        {
            m_bufferedBytes -= min(m_bufferedBytes, m_history.front().payload.size());
            m_history.pop_front();
        }
    }

    size_t Ap2AudioSession::GetBufferedBytes() const
    {
        const lock_guard<mutex> guard(m_mtx);
        return m_bufferedBytes;
    }

    void Ap2AudioSession::EnqueueFrame(AudioFrame&& frame, optional<SequenceGapDetector::Gap>* gap)
    {
        unique_lock<mutex> lock(m_mtx);
        const size_t size = frame.payload.size();

        // (the queue may always take one frame if it's empty: the player can't make room otherwise)
        const auto hasSpace = [this, size]()
            {
                return m_queue.empty() || (m_queue.size() < MaxQueuedFrames && m_bufferedBytes + size <= MaxBufferedBytes);
            };

        if (m_params.type == StreamType::Buffered)
        {
            // backpressure: let TCP throttle the sender
            m_condSpace.wait(lock, [this, &hasSpace]() { return m_stop || hasSpace(); });
        }
        else
        {
            while (!hasSpace())
            {
                PopQueueFront();
            }
        }
        if (m_stop)
        {
            return;
        }
        if (m_params.type == StreamType::Buffered)
        {
            m_lastReceivedSeq = frame.seq;
            m_flush.OnFrame(frame.seq);
        }
        else if (gap)
        {
            // lost packets are requested again (they arrive in time: the latency is ~2 s)
            *gap = m_gapDetector.OnPacket(static_cast<uint16_t>(frame.seq));
        }
        if (IsFlushed(frame))
        {
            return;
        }
        if (m_params.type == StreamType::Realtime && !m_queue.empty() && TsBefore(frame.timestamp, m_queue.back().timestamp))
        {
            // out of order UDP packet (or a resent one)
            auto i = m_queue.end();

            while (i != m_queue.begin() && TsBefore(frame.timestamp, (i - 1)->timestamp))
            {
                --i;
            }
            m_queue.insert(i, move(frame));
        }
        else
        {
            m_queue.emplace_back(move(frame));
        }
        m_bufferedBytes += size;
        m_cond.notify_all();
    }

    bool Ap2AudioSession::IsFlushed(const AudioFrame& frame) const noexcept
    {
        return m_params.type == StreamType::Buffered && m_flush.IsFlushed(frame.seq);
    }

    size_t Ap2AudioSession::GetQueuedFrames() const
    {
        const lock_guard<mutex> guard(m_mtx);
        return m_queue.size();
    }

    void Ap2AudioSession::RunBufferedReceiver() noexcept
    {
        while (!m_stop)
        {
            try
            {
                if (!WaitReadable(*m_acceptor, 200))
                {
                    continue;
                }
                sockpp::tcp_socket socket = m_acceptor->accept();

                if (!socket)
                {
                    continue;
                }
                if (!IsPeerAddress(socket, m_params.clientID))
                {
                    // only the sender of the session may connect: anyone else could block the port
                    spdlog::warn("AirPlay2: rejected buffered audio connection from another host than {}", m_params.clientID);
                    socket.close();
                    continue;
                }
                spdlog::debug("AirPlay2: buffered audio connection established");
                ReadBufferedConnection(socket);
                spdlog::debug("AirPlay2: buffered audio connection closed");
            }
            catch (const exception& e)
            {
                spdlog::error("AirPlay2: buffered audio receiver: {}", e.what());
            }
        }
    }

    void Ap2AudioSession::ReadBufferedConnection(sockpp::tcp_socket& socket)
    {
        vector<uint8_t> buffer;
        buffer.reserve(64 * 1024);
        uint8_t chunk[16 * 1024];

        while (!m_stop)
        {
            if (!WaitReadable(socket, 200))
            {
                continue;
            }
            const auto n = socket.read(chunk, sizeof(chunk));

            if (n <= 0)
            {
                return;
            }
            buffer.insert(buffer.end(), chunk, chunk + n);

            size_t pos = 0;

            // [uint16 BE length including these 2 bytes][packet]
            while (buffer.size() - pos >= 2)
            {
                const size_t packetLen = (size_t(buffer[pos]) << 8) | buffer[pos + 1];

                if (packetLen < 2)
                {
                    spdlog::error("AirPlay2: invalid buffered audio packet length");
                    return;
                }
                if (buffer.size() - pos < packetLen)
                {
                    break;
                }
                OnPacket(buffer.data() + pos + 2, packetLen - 2);
                pos += packetLen;

                if (m_stop)
                {
                    return;
                }
            }
            buffer.erase(buffer.begin(), buffer.begin() + pos);
        }
    }

    optional<int64_t> Ap2AudioSession::AnchorBase(const Anchor& anchor) const
    {
        if (anchor.networkNs.has_value() && m_clock)
        {
            int64_t localNs = 0;

            if (m_clock->NetworkToLocal(anchor.clockId, anchor.networkNs.value(), localNs))
            {
                return localNs;
            }
        }
        return anchor.localNs;
    }

    optional<int64_t> Ap2AudioSession::DueTime(uint32_t rtp)
    {
        if (!m_anchor.has_value())
        {
            return nullopt;
        }
        const auto base = AnchorBase(m_anchor.value());

        if (!base.has_value())
        {
            return nullopt;
        }
        // kept in case the clock gets lost
        m_anchor->localNs = base;
        return RtpToLocalNs(base.value(), m_anchor->rtp, rtp, m_rtpRate);
    }

    void Ap2AudioSession::SetAnchor(Anchor anchor, bool playing)
    {
        if (anchor.networkNs.has_value() && m_clock)
        {
            int64_t localNs = 0;

            if (m_clock->NetworkToLocal(anchor.clockId, anchor.networkNs.value(), localNs))
            {
                anchor.localNs = localNs;
            }
        }
        if (playing && m_anchor.has_value())
        {
            // the sender re-anchors while playing: a refinement of the same timeline is followed
            // smoothly (drift correction), a jump (seeking) restarts the playback at the new position
            const auto oldBase = AnchorBase(m_anchor.value());
            const auto newBase = AnchorBase(anchor);

            if (!newBase.has_value() && oldBase.has_value())
            {
                // the new anchor can't be placed (no PTP lock for its clock): the playback goes on
                // as it is (e.g. unsynchronized realtime audio, which gets a sync packet every second)
                return;
            }
            bool agree = false;

            if (oldBase.has_value() && newBase.has_value())
            {
                const int64_t moveNs = newBase.value() - RtpToLocalNs(oldBase.value(), m_anchor->rtp, anchor.rtp, m_rtpRate);
                agree = llabs(moveNs) <= AnchorToleranceNs;

                if (!agree)
                {
                    spdlog::debug("AirPlay2: the new anchor moves the playback by {:.1f} ms: restarting", Ms(moveNs));
                }
            }
            if (!agree)
            {
                m_restartPending = true;
            }
        }
        m_anchor = move(anchor);
    }

    void Ap2AudioSession::SetRateAnchor(double rate, optional<uint32_t> rtpTime, optional<int64_t> networkTimeNs, uint64_t clockId)
    {
        const lock_guard<mutex> guard(m_mtx);
        const bool wasPlaying = m_rate > 0.;

        if (rtpTime.has_value())
        {
            Anchor anchor;
            anchor.rtp = rtpTime.value();
            anchor.networkNs = networkTimeNs;
            anchor.clockId = clockId;
            SetAnchor(move(anchor), wasPlaying && rate > 0.);
        }
        m_rate = rate;

        optional<int64_t> dueInNs;

        if (m_anchor.has_value())
        {
            const auto base = AnchorBase(m_anchor.value());

            if (base.has_value())
            {
                dueInNs = base.value() - LocalTimeNs();
            }
        }
        spdlog::debug("AirPlay2: rate {} anchor rtp {} ({}, due in {} ms), queue {} frames, front seq {} ts {}", rate,
            m_anchor.has_value() ? to_string(m_anchor->rtp) : "-"s,
            m_anchor.has_value() && m_anchor->networkNs.has_value() && dueInNs.has_value() ? "ptp" : "local timing",
            dueInNs.has_value() ? to_string(dueInNs.value() / 1'000'000) : "-"s,
            m_queue.size(), m_queue.empty() ? "-"s : to_string(m_queue.front().seq), m_queue.empty() ? "-"s : to_string(m_queue.front().timestamp));
        m_cond.notify_all();
    }

    void Ap2AudioSession::SetRealtimeSync(const RealtimeSync& sync)
    {
        Anchor anchor;
        // the sample "rtpTime" is to be heard at "networkNs" (with shairport-sync's correction)
        anchor.rtp = sync.rtpTime - RealtimeLatencyFudge;
        anchor.networkNs = sync.networkNs;
        anchor.clockId = sync.clockId;

        const lock_guard<mutex> guard(m_mtx);

        if (!m_realtimeSyncLogged)
        {
            m_realtimeSyncLogged = true;
            spdlog::info("AirPlay2: realtime timing from the sender, stream latency {} frames, PTP clock {:016x}",
                RtpDiff(sync.currentRtp, sync.rtpTime), sync.clockId);
        }
        SetAnchor(move(anchor), true);
        m_cond.notify_all();
    }

    optional<Anchor> Ap2AudioSession::GetAnchor() const
    {
        const lock_guard<mutex> guard(m_mtx);
        return m_anchor;
    }

    void Ap2AudioSession::FlushBuffered(const FlushRequest& request)
    {
        const lock_guard<mutex> guard(m_mtx);
        const size_t queuedBefore = m_queue.size();

        if (!request.fromSeq.has_value())
        {
            if (request.untilSeq.has_value() && request.untilSeq.value() != 0)
            {
                m_flush.Immediate(request.untilSeq.value());
            }
            else
            {
                // nothing to compare with: drop everything we have
                m_flush.Clear();
                m_queue.clear();
            }
            // stop the output at once, wait for a new anchor
            m_history.clear();
            m_restartPending = true;
            m_anchor.reset();

            // a skip or a seek: the position before it doesn't matter any more (a plain pause and resume
            // come without an immediate flush), and a frame being played right now is dropped
            m_resumeRtp.reset();
            m_playedRtp.reset();
            ++m_flushGeneration;
        }
        else if (request.untilSeq.has_value())
        {
            m_flush.Deferred(request.fromSeq.value(), request.untilSeq.value());
        }
        const auto isFlushed = [this](const AudioFrame& f) { return IsFlushed(f); };

        m_queue.erase(remove_if(m_queue.begin(), m_queue.end(), isFlushed), m_queue.end());
        m_history.erase(remove_if(m_history.begin(), m_history.end(), isFlushed), m_history.end());
        RecountBufferedBytes();

        // the sender may already have sent the end of the flushed range
        if (m_lastReceivedSeq.has_value())
        {
            m_flush.OnFrame(m_lastReceivedSeq.value());
        }
        spdlog::debug("AirPlay2: {} flush from seq {} ts {} until seq {} ts {}: {} of {} queued frames dropped, last received seq {}, queue front seq {} ts {}",
            request.fromSeq.has_value() ? "deferred" : "immediate",
            request.fromSeq.has_value() ? to_string(request.fromSeq.value()) : "-"s,
            request.fromTimestamp.has_value() ? to_string(request.fromTimestamp.value()) : "-"s,
            request.untilSeq.has_value() ? to_string(request.untilSeq.value()) : "-"s,
            request.untilTimestamp,
            queuedBefore - m_queue.size(), queuedBefore,
            m_lastReceivedSeq.has_value() ? to_string(m_lastReceivedSeq.value()) : "-"s,
            m_queue.empty() ? "-"s : to_string(m_queue.front().seq),
            m_queue.empty() ? "-"s : to_string(m_queue.front().timestamp));

        m_condSpace.notify_all();
        m_cond.notify_all();
    }

    void Ap2AudioSession::Flush(unsigned int) noexcept
    {
        try
        {
            const lock_guard<mutex> guard(m_mtx);
            m_queue.clear();
            m_history.clear();
            RecountBufferedBytes();
            m_restartPending = true;
            m_resumeRtp.reset();
            m_playedRtp.reset();
            ++m_flushGeneration;
            m_condSpace.notify_all();
            m_cond.notify_all();
        }
        catch (...)
        {
        }
    }

    bool Ap2AudioSession::ShouldPlay() const noexcept
    {
        if (m_params.type == StreamType::Realtime)
        {
            return true;
        }
        return m_rate > 0. && m_anchor.has_value();
    }

    void Ap2AudioSession::ResetProgess() noexcept
    {
        m_progressFrames = 0;
    }

    int Ap2AudioSession::GetProgressTime() const noexcept
    {
        const int64_t frames = m_progressFrames.load();
        const int rate = m_rtpRate.load();

        if (frames <= 0 || rate <= 0)
        {
            return 0;
        }
        return static_cast<int>(frames / rate);
    }

    bool Ap2AudioSession::IsPlaying() const noexcept
    {
        return m_outputActive;
    }

    uint64_t Ap2AudioSession::GetSamplingFreq() const noexcept
    {
        // the rate of the RTP timestamps (progress) is the rate of the stream
        return static_cast<uint64_t>(m_rtpRate.load());
    }

    bool Ap2AudioSession::GetSyncError(int64_t& errorNs) const noexcept
    {
        if (!m_syncValid)
        {
            return false;
        }
        errorNs = m_syncErrorNs;
        return true;
    }

    string Ap2AudioSession::GetConnectionInfo() const
    {
        AudioFormat format = m_params.format;
        bool decoding = false;
        {
            const lock_guard<mutex> guard(m_mtxInfo);

            if (m_activeFormat.has_value())
            {
                format = m_activeFormat.value();
                decoding = true;
            }
        }
        const bool buffered = m_params.type == StreamType::Buffered;

        string info = "AirPlay 2 | "s + (buffered ? "buffered (TCP)"s : "realtime (RTP/UDP)"s) + " | "s +
            (format.codec == AudioCodec::AAC ? "AAC"s : "ALAC"s) + " "s + to_string(format.sampleRate) + " Hz, "s +
            to_string(format.bitDepth) + "-bit, "s + to_string(format.channels) + " ch"s +
            (decoding ? " -> "s + to_string(format.sampleRate) + " Hz "s + DescribeSampleFormat(OutputFormatFor(format)) : " (announced)"s) +
            " | ChaCha20-Poly1305"s;

        bool ptp = false;
        {
            const lock_guard<mutex> guard(m_mtx);

            if (!m_anchor.has_value())
            {
                return info + (buffered ? " | no anchor yet"s : " | no timing yet"s);
            }
            if (m_anchor->fromSender && m_anchor->networkNs.has_value() && m_clock)
            {
                int64_t localNs = 0;
                ptp = m_clock->NetworkToLocal(m_anchor->clockId, m_anchor->networkNs.value(), localNs);
            }
        }
        if (!ptp)
        {
            return info + " | local timing (no PTP lock)"s;
        }
        info += " | PTP timing"s;

        int64_t errorNs = 0;

        if (GetSyncError(errorNs))
        {
            char buf[64];
            snprintf(buf, sizeof(buf), " (in sync: %+.2f ms)", Ms(errorNs));
            info += buf;
        }
        return info;
    }

    AudioFormat Ap2AudioSession::FormatOf(const AudioFrame& frame)
    {
        AudioFormat format = m_params.format;

        if (frame.ssrc != 0xffffffff && frame.ssrc != 0 && !AudioFormatFromSsrc(frame.ssrc, format))
        {
            // unknown format id: assume the format announced by SETUP
            if (!m_unknownSsrcLogged)
            {
                m_unknownSsrcLogged = true;
                spdlog::warn("AirPlay2: unknown audio SSRC 0x{:08x}, using the SETUP format", frame.ssrc);
            }
            format = m_params.format;
        }
        return format;
    }

    bool Ap2AudioSession::StartOutput(const AudioFormat& format)
    {
        m_pcmFormat = OutputFormatFor(format);
        m_rtpRate = m_pcmFormat.sampleRate;
        m_drift.SetSampleRate(m_pcmFormat.sampleRate);
        m_drift.Reset();

        m_pcm = MakeShared<BlobStream>();
        m_pcm->SetMode(BlobStream::Mode::pipeOpen);

        // the stream's own rate and sample format (ALAC: integer PCM, AAC: float): nothing is lost
        Audio::WaveHeader hdrWav;
        hdrWav.init(static_cast<uint32_t>(m_pcmFormat.sampleRate), static_cast<uint8_t>(m_pcmFormat.bitsPerSample),
            static_cast<uint8_t>(m_pcmFormat.channels), m_pcmFormat.isFloat);
        m_pcm->Write(&hdrWav, hdrWav.mySize(), nullptr);
        m_headerSize = hdrWav.mySize();

        // the volume is applied by the output (smoothly, before its conversion to the device format)
        UpdateGain(true);

        m_audioStarted = false;
        m_outputActive = false;
        m_outputStartNs = LocalTimeNs();
        m_lastAudioNs = m_outputStartNs;
        m_settleFromNs = 0;
        m_discardNs = 0;
        m_timingResetNs = m_outputStartNs;
        m_writtenFrames = 0;
        m_outputDelay.SetSampleRate(m_pcmFormat.sampleRate);
        m_outputDelay.Reset();

        if (!m_inhibitor)
        {
            m_inhibitor = make_unique<SuspendInhibitor>("Sonora Play", "Playing");
        }
        // the player waits a few ms at a time: the default timer resolution (15.6 ms) is too coarse
        if (!m_timerResolution)
        {
            m_timerResolution = timeBeginPeriod(1) == TIMERR_NOERROR;
        }
        // the output starts with silence right away: the audio starts when it's due (in sync)
        WriteSilence(NsToFrames(PipeTargetNs, m_pcmFormat.sampleRate));
        m_playAudio = Audio::Play(m_pcm, m_audioDevice);

        spdlog::info("AirPlay2: audio output opened: {} Hz, {}, {} channels", m_pcmFormat.sampleRate, DescribeSampleFormat(m_pcmFormat), m_pcmFormat.channels);
        return true;
    }

    void Ap2AudioSession::StopOutput() noexcept
    {
        try
        {
            if (m_pcm)
            {
                // drop what's not been played yet (the output drops its device buffer) and end the stream
                m_pcm->Discard(m_headerSize);
                m_pcm->SetMode(BlobStream::Mode::pipeClosed);

                if (m_playAudio.valid())
                {
                    m_playAudio.wait_for(2s);
                }
            }
        }
        catch (...)
        {
        }
        try
        {
            m_playAudio = {};
        }
        catch (...)
        {
        }
        m_pcm.Clear();
        m_outputActive = false;
        m_audioStarted = false;
        m_pendingFrames = 0;
        m_syncValid = false;
        m_decoderNeedsReset = true;
        m_concealing = false;
        m_lastBlock.clear();
        m_primer.reset();
        m_inhibitor.reset();
        if (m_timerResolution)
        {
            timeEndPeriod(1);
            m_timerResolution = false;
        }
    }

    void Ap2AudioSession::DiscardOutput() noexcept
    {
        try
        {
            if (m_pcm)
            {
                // the output stops at once (it drops its device buffer as well) and stays open
                m_pcm->Discard(m_headerSize);

                if (m_audioStarted)
                {
                    // audio which will never be heard doesn't count as progress
                    m_progressFrames = max<int64_t>(m_progressFrames.load() - m_pendingFrames.load(), 0);
                }
                TopUpSilence(MeasureOutput(LocalTimeNs()));

                // the output refills its device buffer: its timing is measured again after a moment
                m_discardNs = LocalTimeNs();
                m_timingResetNs = m_discardNs;
                m_outputDelay.Reset();
            }
        }
        catch (...)
        {
        }
        m_audioStarted = false;
        m_outputActive = false;
        m_pendingFrames = 0;
        m_syncValid = false;
        m_decoderNeedsReset = true;
        m_concealing = false;
        m_lastBlock.clear();
        m_primer.reset();
        m_drift.Reset();
    }

    bool Ap2AudioSession::CheckOutput()
    {
        if (m_playAudio.valid() && m_playAudio.wait_for(0s) == future_status::ready)
        {
            spdlog::warn("AirPlay2: the audio output has stopped (result {})", m_playAudio.get());
            return false;
        }
        UpdateGain(false);
        return true;
    }

    void Ap2AudioSession::UpdateGain(bool force)
    {
        const int64_t now = LocalTimeNs();

        if (!m_pcm || (!force && now - m_lastVolumeCheckNs < VolumeCheckNs))
        {
            return;
        }
        m_lastVolumeCheckNs = now;

        // -144 dB (mute) ... 0 dB, set by SET_PARAMETER or the app
        const int64_t volume = VariantValue::Key("Volume").TryGet<int64_t>(m_config).value_or(0);

        if (force || !m_volumeValid || volume != m_volume)
        {
            m_volume = volume;
            m_volumeValid = true;
            m_pcm->SetGain(VolumeToGain(volume));
        }
    }

    Ap2AudioSession::OutputTiming Ap2AudioSession::MeasureOutput(int64_t nowNs) const
    {
        OutputTiming timing;

        if (!m_pcm)
        {
            timing.nextHeardNs = nowNs;
            return timing;
        }
        const uint64_t totalRead = m_pcm->GetTotalRead();
        const uint64_t size = m_pcm->GetSize();
        const uint64_t unreadHeader = totalRead < m_headerSize ? m_headerSize - totalRead : 0;
        const uint64_t audioBytes = size > unreadHeader ? size - unreadHeader : 0;
        const int bytesPerFrame = m_pcmFormat.BytesPerFrame();

        timing.pipeNs = FramesToNs(static_cast<int64_t>(audioBytes / static_cast<uint64_t>(bytesPerFrame)), m_pcmFormat.sampleRate);
        const int64_t reportedNs = m_pcm->GetOutputLatencyNs();
        timing.latencyReported = reportedNs > 0;
        timing.latencyNs = timing.latencyReported ? reportedNs : DefaultOutputLatencyNs;
        timing.nextHeardNs = nowNs + timing.latencyNs + timing.pipeNs;
        timing.reading = totalRead > m_headerSize;
        return timing;
    }

    optional<uint32_t> Ap2AudioSession::HeardPosition() const
    {
        // the frame being heard right now: the frames written but not yet heard are before the cursor
        if (!m_pcm || !m_audioStarted)
        {
            return nullopt;
        }
        const int64_t now = LocalTimeNs();
        const OutputTiming timing = MeasureOutput(now);
        const int64_t nextHeardNs = m_outputDelay.HasEstimate() ?
            FramesToNs(m_writtenFrames, m_pcmFormat.sampleRate) + m_outputDelay.ErrorNs() : timing.nextHeardNs;
        const int64_t unheardFrames = max<int64_t>(NsToFrames(nextHeardNs - now, m_pcmFormat.sampleRate), 0);

        return m_cursorRtp - static_cast<uint32_t>(unheardFrames);
    }

    void Ap2AudioSession::TrackOutputDelay(const OutputTiming& timing, int64_t nowNs)
    {
        if (!timing.reading)
        {
            return;
        }
        if (m_settleFromNs == 0)
        {
            m_settleFromNs = nowNs;
        }
        // before its first render period the output's latency report covers just its input buffer,
        // right after a discard it refills its device buffer
        if (nowNs - m_settleFromNs < OutputSettleNs || (m_discardNs != 0 && nowNs - m_discardNs < DiscardSettleNs))
        {
            return;
        }
        // when the next sample written will be heard, relative to the stream written so far: constant
        // for a running output (apart from the drift of the device's clock), whatever we write
        m_outputDelay.AddMeasurement(nowNs, timing.nextHeardNs - FramesToNs(m_writtenFrames, m_pcmFormat.sampleRate));
    }

    void Ap2AudioSession::TopUpSilence(const OutputTiming& timing)
    {
        const int64_t frames = NsToFrames(PipeTargetNs - timing.pipeNs, m_pcmFormat.sampleRate);

        if (frames > 0)
        {
            WriteSilence(frames);
        }
    }

    void Ap2AudioSession::WriteSilence(int64_t frames)
    {
        if (frames <= 0 || !m_pcm)
        {
            return;
        }
        // at most one second at a time
        frames = min<int64_t>(frames, m_pcmFormat.sampleRate);
        m_scratch.assign(static_cast<size_t>(frames) * static_cast<size_t>(m_pcmFormat.channels), 0.f);
        WritePcm(m_scratch);
    }

    void Ap2AudioSession::WriteGap(int frames)
    {
        if (frames <= 0)
        {
            return;
        }
        m_scratch.clear();

        if (!m_concealing)
        {
            // the audio before the gap fades out (no click), then silence until audio is there again
            ConcealGap(m_lastBlock, m_pcmFormat.channels, frames, ConcealFadeFrames, m_scratch);
            m_concealing = true;
        }
        else
        {
            m_scratch.assign(static_cast<size_t>(frames) * static_cast<size_t>(m_pcmFormat.channels), 0.f);
        }
        WritePcm(m_scratch);
    }

    void Ap2AudioSession::WritePcm(const vector<float>& pcm)
    {
        if (!m_pcm || pcm.empty())
        {
            return;
        }
        m_writtenFrames += static_cast<int64_t>(pcm.size() / static_cast<size_t>(m_pcmFormat.channels));

        if (m_pcmFormat.isFloat)
        {
            m_pcm->Write(pcm.data(), static_cast<ULONG>(pcm.size() * sizeof(float)), nullptr);
            return;
        }
        m_outBytes.clear();
        ConvertToOutput(pcm.data(), pcm.size(), m_pcmFormat, m_outBytes);
        m_pcm->Write(m_outBytes.data(), static_cast<ULONG>(m_outBytes.size()), nullptr);
    }

    void Ap2AudioSession::AdvanceCursor(uint32_t rtp) noexcept
    {
        // never backwards (a frame which was mostly due already)
        if (RtpDiff(rtp, m_cursorRtp) > 0)
        {
            m_cursorRtp = rtp;
        }
    }

    void Ap2AudioSession::PlayFrame(const AudioFrame& frame, int skipFrames)
    {
        const AudioFormat format = FormatOf(frame);
        const int channels = m_pcmFormat.channels;

        if (!m_decoder || m_decoder->Format() != format)
        {
            m_decoder = Ap2Decoder::Create(format);
            m_decoderNeedsReset = false;
            m_skipNextBlock = format.codec == AudioCodec::AAC;

            if (m_decoder)
            {
                spdlog::info("AirPlay2: decoding {} {} Hz, {}-bit, {} ch", format.codec == AudioCodec::AAC ? "AAC" : "ALAC",
                    format.sampleRate, format.bitDepth, format.channels);

                const lock_guard<mutex> guard(m_mtxInfo);
                m_activeFormat = format;
            }
        }
        else if (m_decoderNeedsReset)
        {
            // the previous frame wasn't the one before this one
            m_decoder->Reset();
            m_decoderNeedsReset = false;
            m_skipNextBlock = format.codec == AudioCodec::AAC;
        }
        if (!m_decoder)
        {
            m_primer.reset();
            WriteGap(max(format.framesPerPacket - skipFrames, 0));
            AdvanceCursor(frame.timestamp + static_cast<uint32_t>(format.framesPerPacket));
            return;
        }
        if (m_primer.has_value())
        {
            // AAC: the decoder needs the previous frame to decode the first one cleanly
            if (format.codec == AudioCodec::AAC && FormatOf(m_primer.value()) == format)
            {
                vector<float> discard;

                if (m_decoder->Decode(m_primer->payload.data(), m_primer->payload.size(), discard))
                {
                    m_skipNextBlock = false;
                }
            }
            m_primer.reset();
        }
        vector<float>& pcm = m_scratch;
        pcm.clear();

        if (!m_decoder->Decode(frame.payload.data(), frame.payload.size(), pcm) || pcm.size() < static_cast<size_t>(channels))
        {
            // a damaged frame: its time is concealed
            spdlog::debug("AirPlay2: failed to decode audio frame {} ({} bytes)", frame.seq, frame.payload.size());
            WriteGap(max(format.framesPerPacket - skipFrames, 0));
            AdvanceCursor(frame.timestamp + static_cast<uint32_t>(format.framesPerPacket));
            return;
        }
        int frames = static_cast<int>(pcm.size() / static_cast<size_t>(channels));

        if (!m_firstFrameDecoded)
        {
            m_firstFrameDecoded = true;
            spdlog::info("AirPlay2: first audio frame decoded ({} samples)", frames);
        }
        if (m_skipNextBlock)
        {
            // the first decoded AAC block (without its predecessor) contains a glitch
            m_skipNextBlock = false;
            fill(pcm.begin(), pcm.end(), 0.f);
        }
        // the frame covers [timestamp, timestamp + frames) of the stream
        AdvanceCursor(frame.timestamp + static_cast<uint32_t>(frames));

        if (skipFrames > 0)
        {
            // partly due already (late start, overlap after a gap)
            if (skipFrames >= frames)
            {
                return;
            }
            pcm.erase(pcm.begin(), pcm.begin() + static_cast<ptrdiff_t>(skipFrames) * channels);
            frames -= skipFrames;
        }
        if (m_fadeIn || m_concealing)
        {
            FadeIn(pcm.data(), channels, frames, FadeInFrames);
            m_fadeIn = false;
            m_concealing = false;
        }
        // keep in sync: slip single frames now and then
        const int correction = m_drift.TakeCorrection(frames);

        if (correction != 0)
        {
            ApplyDriftCorrection(pcm, channels, correction);
            frames = static_cast<int>(pcm.size() / static_cast<size_t>(channels));
        }
        // the end of the block (concealment of missing audio after it)
        const int tail = min(frames, ConcealTailFrames);
        m_lastBlock.assign(pcm.end() - static_cast<ptrdiff_t>(tail) * channels, pcm.end());

        WritePcm(pcm);

        m_progressFrames += frames;
        m_lastAudioNs = LocalTimeNs();
        m_outputActive = true;
    }

    void Ap2AudioSession::StartAudio(unique_lock<mutex>& lock, int64_t startFillNs)
    {
        const int64_t now = LocalTimeNs();
        const OutputTiming timing = MeasureOutput(now);
        const int rate = m_pcmFormat.sampleRate;

        // the output has to run and its delay has to be known, otherwise the start can't be in sync
        // (without a usable latency report it starts after a while anyway)
        TrackOutputDelay(timing, now);
        const bool timingKnown = m_outputDelay.HasEstimate() || (timing.reading && now - m_timingResetNs > TimingTimeoutNs);

        // frames which won't be played: flushed, without audio, before the anchor (buffered)
        const bool skipBeforeAnchor = m_params.type == StreamType::Buffered && m_anchor.has_value() && m_anchor->fromSender;

        // after a pause: the resume continues where the pause stopped, if the anchor is a little before it
        if (m_resumeRtp.has_value())
        {
            const int32_t lead = skipBeforeAnchor ? RtpDiff(m_resumeRtp.value(), m_anchor->rtp) : 0;

            if (lead <= 0 || lead > NsToFrames(MaxResumeLeadNs, rate))
            {
                // another position (or no timing to place it): the anchor decides
                m_resumeRtp.reset();
            }
        }
        // a frame which has been heard before the pause
        const auto heard = [this](const AudioFrame& f)
            {
                return m_resumeRtp.has_value() && RtpDiff(f.timestamp + static_cast<uint32_t>(FormatOf(f).framesPerPacket), m_resumeRtp.value()) <= 0;
            };
        // without the sender's timing (local timing, no PTP): frames heard before the restart aren't played again
        // (a resynchronization, a new device, timestamps which jumped to the next track)
        const int64_t heardWindow = NsToFrames(HeardWindowNs, rate);
        const auto played = [&](const AudioFrame& f)
            {
                if (skipBeforeAnchor || !m_playedRtp.has_value())
                {
                    return false;
                }
                const int32_t end = RtpDiff(f.timestamp + static_cast<uint32_t>(FormatOf(f).framesPerPacket), m_playedRtp.value());
                return end <= 0 && end > -heardWindow;
            };
        const auto past = [&](const AudioFrame& f)
            {
                return (skipBeforeAnchor && TsBefore(f.timestamp, m_anchor->rtp)) || heard(f) || played(f);
            };
        optional<AudioFrame> lastSkipped;
        size_t skipped = 0;

        while (!m_queue.empty())
        {
            const AudioFrame& f = m_queue.front();
            const bool isPast = past(f);

            if (!IsFlushed(f) && f.ssrc != 0 && !isPast)
            {
                break;
            }
            if (isPast && !IsFlushed(f) && m_queue.size() > 1 && !past(m_queue[1]))
            {
                // the last frame before the start: primes the decoder
                lastSkipped = f;
            }
            PopQueueFront();
            ++skipped;
        }
        if (skipped > 0)
        {
            spdlog::debug("AirPlay2: skipped {} frames before the anchor rtp {}{}", skipped, m_anchor.has_value() ? m_anchor->rtp : 0,
                m_resumeRtp.has_value() ? fmt::format(" and the pause position rtp {}", m_resumeRtp.value()) : ""s);
            m_condSpace.notify_all();
        }
        const auto idle = [this, &lock, &timing]()
            {
                // keep the device busy with silence until the audio is due
                lock.unlock();
                TopUpSilence(timing);
                lock.lock();
                m_cond.wait_for(lock, 2ms);
            };

        if (m_queue.empty() || !timingKnown)
        {
            idle();
            return;
        }
        const AudioFrame& front = m_queue.front();

        // the first sample to play: within the front frame after a pause
        uint32_t startRtp = front.timestamp;

        if (m_resumeRtp.has_value() && RtpDiff(m_resumeRtp.value(), front.timestamp) > 0)
        {
            startRtp = m_resumeRtp.value();
        }

        // the output rate follows the stream
        if (OutputFormatFor(FormatOf(front)) != m_pcmFormat)
        {
            lock.unlock();
            StopOutput();
            lock.lock();
            return;
        }
        if (m_anchor.has_value() && !m_anchor->fromSender)
        {
            // made up for the previous start: meaningless now
            m_anchor.reset();
        }
        if (!m_anchor.has_value() && m_params.type == StreamType::Realtime)
        {
            // realtime: wait for the sender's timing (sync packets), without it for the start fill
            const int64_t queuedNs = FramesToNs(static_cast<int64_t>(m_queue.size()) * m_params.format.framesPerPacket, rate);
            const int64_t waitNs = m_clock && m_clock->IsListening() ? max(startFillNs, RealtimeSyncWaitNs) : startFillNs;

            if (queuedNs < waitNs)
            {
                idle();
                return;
            }
        }
        optional<int64_t> due = DueTime(startRtp);

        // when the next sample written will be heard (filtered: a single measurement is off by up to half a period)
        const int64_t nextHeardNs = m_outputDelay.HasEstimate() ?
            FramesToNs(m_writtenFrames, m_pcmFormat.sampleRate) + m_outputDelay.ErrorNs() : timing.nextHeardNs;

        if (due.has_value() && due.value() - nextHeardNs > MaxAnchorLeadNs)
        {
            spdlog::warn("AirPlay2: the anchor is {} ms ahead, ignoring it", (due.value() - nextHeardNs) / 1'000'000);
            due.reset();
        }
        if (!due.has_value())
        {
            // no (usable) timing from the sender: play right away, without synchronization
            spdlog::info("AirPlay2: {}: playing without synchronization", !m_anchor.has_value() ? "no timing from the sender" : "no PTP lock for the anchor's clock");

            Anchor anchor;
            anchor.rtp = startRtp;
            anchor.localNs = nextHeardNs;
            anchor.fromSender = false;
            m_anchor = anchor;
            due = nextHeardNs;
        }
        const int64_t gapNs = due.value() - nextHeardNs;

        if (gapNs > PipeTargetNs)
        {
            // not yet
            idle();
            return;
        }
        // start in sync: the first sample is heard when it's due (or skip what's due already)
        m_audioStarted = true;
        m_startGeneration = m_flushGeneration;
        m_cursorRtp = startRtp;
        m_resumeRtp.reset();
        m_playedRtp.reset();

        if (gapNs < 0)
        {
            m_cursorRtp += static_cast<uint32_t>(NsToFrames(-gapNs, rate));
        }
        if (lastSkipped.has_value() && RtpDiff(front.timestamp, lastSkipped->timestamp) > 0 &&
            RtpDiff(front.timestamp, lastSkipped->timestamp) <= 2 * m_params.format.framesPerPacket)
        {
            m_primer = move(lastSkipped);
        }
        m_fadeIn = true;
        m_concealing = false;
        m_drift.Reset();

        int64_t queuedFrames = 0;

        for (const auto& f : m_queue)
        {
            queuedFrames += FormatOf(f).framesPerPacket;
        }
        spdlog::info("AirPlay2: playback starts at rtp {} ({}): due in {:.1f} ms, {} {:.1f} ms, output delay {:.1f} ms (latency {:.1f} ms{}), {:.1f} s of audio queued",
            startRtp, m_anchor->fromSender ? (m_anchor->networkNs.has_value() ? "PTP timing" : "sender's timing") : "local timing",
            Ms(due.value() - now), gapNs >= 0 ? "silence" : "skipping", Ms(llabs(gapNs)), Ms(nextHeardNs - now), Ms(timing.latencyNs),
            timing.latencyReported ? "" : ", assumed", static_cast<double>(queuedFrames) / rate);

        if (gapNs > 0)
        {
            lock.unlock();
            WriteSilence(NsToFrames(gapNs, rate));
            lock.lock();
        }
    }

    void Ap2AudioSession::PlayStep(unique_lock<mutex>& lock)
    {
        const int64_t now = LocalTimeNs();
        const OutputTiming timing = MeasureOutput(now);
        const int rate = m_pcmFormat.sampleRate;
        const auto due = DueTime(m_cursorRtp);

        if (due.has_value())
        {
            m_drift.AddMeasurement(now, timing.nextHeardNs - due.value());
            TrackOutputDelay(timing, now);

            if (m_drift.HasEstimate())
            {
                m_syncErrorNs = m_drift.ErrorNs();
                m_syncValid = m_anchor.has_value() && m_anchor->fromSender;
            }
            if (m_drift.NeedsResync())
            {
                spdlog::warn("AirPlay2: playback is {:.1f} ms off the schedule: resynchronizing", Ms(m_drift.ErrorNs()));
                m_restartPending = true;
                return;
            }
        }
        m_pendingFrames = NsToFrames(timing.pipeNs + timing.latencyNs, rate);

        if (timing.pipeNs >= PipeTargetNs)
        {
            // enough audio in the pipe
            m_cond.wait_for(lock, 2ms);
            return;
        }
        const bool senderTiming = m_anchor.has_value() && m_anchor->fromSender;
        const int64_t jumpFrames = NsToFrames(TimelineJumpNs, rate);

        // frames which can't be played anymore
        while (!m_queue.empty())
        {
            const AudioFrame& f = m_queue.front();

            if (IsFlushed(f) || f.ssrc == 0)
            {
                PopQueueFront();
                m_condSpace.notify_all();
                continue;
            }
            const int32_t d = RtpDiff(f.timestamp, m_cursorRtp);

            if (!senderTiming && (d > jumpFrames || d < -jumpFrames))
            {
                // The timestamps jumped (e.g. the next track on a new timeline) and there's no timing from the sender
                // to place them: the playback goes on seamlessly with the new timeline. (A restart would drop what's
                // in the output and play it again, and again at the same jump.)
                spdlog::info("AirPlay2: the stream's timestamps jumped by {} frames: continuing on the new timeline", d);

                if (m_anchor.has_value())
                {
                    // (the local anchor moves along: the schedule stays the same)
                    m_anchor->rtp += static_cast<uint32_t>(d);
                }
                m_cursorRtp = f.timestamp;

                // the frames of the old timeline are never needed again
                m_history.clear();
                RecountBufferedBytes();
                continue;
            }
            if (d + FormatOf(f).framesPerPacket <= 0)
            {
                // too late (e.g. after a Wi-Fi drop longer than the buffer)
                PopQueueFront();
                m_condSpace.notify_all();
                continue;
            }
            break;
        }
        const int maxGapFrames = static_cast<int>(max<int64_t>(NsToFrames(PipeTargetNs - timing.pipeNs, rate), 1));

        if (m_queue.empty())
        {
            // underrun: no audio from the sender (Wi-Fi drop, end of the stream) - the timeline goes on,
            // so the audio continues at the right position as soon as it's there again
            lock.unlock();
            WriteGap(maxGapFrames);
            m_cursorRtp += static_cast<uint32_t>(maxGapFrames);

            if (now - m_lastAudioNs > InactiveNs)
            {
                m_outputActive = false;
            }
            if (now - m_lastAudioNs > LingerNs)
            {
                spdlog::info("AirPlay2: no audio for {} s: closing the output", LingerNs / NsPerSecond);
                StopOutput();
            }
            lock.lock();
            m_cond.wait_for(lock, 2ms);
            return;
        }
        const AudioFrame& front = m_queue.front();

        if (OutputFormatFor(FormatOf(front)) != m_pcmFormat)
        {
            // another sample rate or sample format: the output is reopened (and the playback restarts in sync)
            spdlog::info("AirPlay2: the stream changes its format: reopening the output");
            lock.unlock();
            StopOutput();
            lock.lock();
            return;
        }
        const int32_t d = RtpDiff(front.timestamp, m_cursorRtp);

        if (d > 0)
        {
            // audio is missing before this frame (lost packets): conceal it until the frame is due
            const int frames = min(d, maxGapFrames);
            lock.unlock();
            WriteGap(frames);
            lock.lock();
            m_cursorRtp += static_cast<uint32_t>(frames);
            return;
        }
        // the frame stays accounted in m_bufferedBytes while it's being played
        AudioFrame frame = move(m_queue.front());
        m_queue.pop_front();
        m_condSpace.notify_all();

        const uint64_t flushGeneration = m_flushGeneration;
        lock.unlock();
        PlayFrame(frame, -d);
        lock.lock();

        if (flushGeneration != m_flushGeneration)
        {
            // flushed while it was played: it belongs to the old position (the flush has recounted the bytes
            // without it), it mustn't come back with the history
            return;
        }
        m_history.emplace_back(move(frame));
        TrimHistory();
    }

    void Ap2AudioSession::RunPlayer() noexcept
    {
        // realtime streams without timing information from the sender start after this much audio
        const int64_t startFillNs = max<int64_t>(static_cast<int64_t>(VariantValue::Key("StartFill").TryGet<size_t>(m_config).value_or(500)), 100) * 1'000'000;

        unique_lock<mutex> lock(m_mtx);

        while (!m_stop)
        {
            try
            {
                if (m_restartPending)
                {
                    // pause, flush, seek, resynchronization: what's in the output is dropped at once
                    m_restartPending = false;

                    // (not after a flush: that's a new position)
                    if (m_audioStarted && m_startGeneration == m_flushGeneration)
                    {
                        m_playedRtp = HeardPosition();
                    }
                    if (m_pcm)
                    {
                        lock.unlock();
                        DiscardOutput();
                        lock.lock();
                    }
                    RequeueHistory();
                    m_audioStarted = false;
                    continue;
                }
                if (m_pcm)
                {
                    const bool started = m_audioStarted && m_startGeneration == m_flushGeneration;
                    const uint32_t cursor = m_cursorRtp;
                    lock.unlock();
                    const bool alive = CheckOutput();

                    if (!alive)
                    {
                        // the device failed (e.g. unplugged): reopen it after a while
                        StopOutput();
                    }
                    lock.lock();

                    if (!alive)
                    {
                        if (started)
                        {
                            // (what was in the failed device is lost: close enough)
                            m_playedRtp = cursor;
                        }
                        RequeueHistory();
                        m_cond.wait_for(lock, 1s);
                        continue;
                    }
                }
                if (!ShouldPlay())
                {
                    if (m_audioStarted)
                    {
                        // Paused: stop at once. The sender anchors the resume a little (about 0.6 s) before
                        // the pause position, to give the receiver time to start, and expects the playback
                        // to continue with the first frame that hasn't been heard: what's before it isn't
                        // played again.
                        m_resumeRtp = HeardPosition();
                        m_restartPending = true;
                        continue;
                    }
                    if (m_pcm)
                    {
                        // the device keeps running with silence for a while, so the playback resumes at once
                        lock.unlock();
                        const int64_t now = LocalTimeNs();

                        if (now - m_lastAudioNs > LingerNs)
                        {
                            spdlog::debug("AirPlay2: closing the idle output");
                            StopOutput();
                        }
                        else
                        {
                            const OutputTiming timing = MeasureOutput(now);
                            TrackOutputDelay(timing, now);
                            TopUpSilence(timing);
                        }
                        lock.lock();
                    }
                    m_cond.wait_for(lock, m_pcm ? 5ms : 200ms);
                    continue;
                }
                if (!m_pcm)
                {
                    while (!m_queue.empty() && (IsFlushed(m_queue.front()) || m_queue.front().ssrc == 0))
                    {
                        PopQueueFront();
                        m_condSpace.notify_all();
                    }
                    if (m_queue.empty())
                    {
                        m_cond.wait_for(lock, 100ms);
                        continue;
                    }
                    const AudioFormat format = FormatOf(m_queue.front());

                    lock.unlock();
                    const bool opened = StartOutput(format);
                    lock.lock();

                    if (!opened)
                    {
                        m_cond.wait_for(lock, 1s);
                    }
                    continue;
                }
                if (!m_audioStarted)
                {
                    StartAudio(lock, startFillNs);
                }
                else
                {
                    PlayStep(lock);
                }
            }
            catch (const exception& e)
            {
                spdlog::error("AirPlay2: player: {}", e.what());

                if (!lock.owns_lock())
                {
                    lock.lock();
                }
                // a frame being played may have been dropped
                RecountBufferedBytes();
                m_condSpace.notify_all();
                m_cond.wait_for(lock, 100ms);
            }
        }
        lock.unlock();
        StopOutput();
    }
}
