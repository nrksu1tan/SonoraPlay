// Regression tests for pausing and resuming.
//
// AirPlay 1: a paused sender may end its session (FLUSH, then TEARDOWN): its remote control (DACP) must stay, so the
// buttons, the media keys and the Windows media overlay can resume it. A real RaopServer on localhost is driven over
// RTSP (it publishes its RAOP service for the time of the test, under the name "SonoraPlay-UnitTest").
//
// AirPlay 2: the playback of an Ap2AudioSession continues where it was paused, a flush while paused starts at the new
// position, and timestamps which jump without the sender's timing don't make the playback restart over and over.
// These tests play (muted) on the default audio device, they're skipped without one (e.g. on CI runners).

// (winsock2.h before windows.h)
#include <winsock2.h>
#include <ws2tcpip.h>

#include <gtest/gtest.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#include "RaopServer.h"
#include "dnssd.h"
#include "airplay2/Ap2AudioSession.h"
#include "airplay2/Ap2Crypto.h"
#include "airplay2/Ap2Decoder.h"
#include "airplay2/Ap2Playback.h"
#include "airplay2/PtpClock.h"
#include "audio/PlaySound.h"

using namespace std;
using namespace std::literals;

namespace
{
    //
    // AirPlay 1
    //

    // what the server reports to the app
    class RecordingEvents
        : public IRaopEvents
    {
    public:
        void OnCreateRaopService(bool) noexcept override
        {
        }

        void OnSetCurrentDacpID(DacpID&& dacpID) noexcept override
        {
            const lock_guard<mutex> guard(m_mtx);
            m_dacpIds.push_back(move(dacpID));
        }

        void OnSetCurrentDmapInfo(DmapInfo&& dmapInfo) noexcept override
        {
            const lock_guard<mutex> guard(m_mtx);
            m_dmapInfos.push_back(move(dmapInfo));
        }

        void OnSetCurrentImage(const char*, size_t dataLen, string&& imageType) noexcept override
        {
            const lock_guard<mutex> guard(m_mtx);
            m_images.emplace_back(dataLen, move(imageType));
        }

        vector<DacpID> DacpIds() const
        {
            const lock_guard<mutex> guard(m_mtx);
            return m_dacpIds;
        }

        // "the remote control is gone": an empty DACP ID
        size_t ClearedDacpIds() const
        {
            const lock_guard<mutex> guard(m_mtx);
            return static_cast<size_t>(count_if(m_dacpIds.begin(), m_dacpIds.end(), [](const DacpID& d) { return d.id == 0; }));
        }

        // "the track info is gone": empty track info and no image
        size_t ClearedTrackInfos() const
        {
            const lock_guard<mutex> guard(m_mtx);
            return static_cast<size_t>(count_if(m_dmapInfos.begin(), m_dmapInfos.end(), [](const DmapInfo& i)
                {
                    return i.album.empty() && i.track.empty() && i.artist.empty();
                }));
        }

        size_t ClearedImages() const
        {
            const lock_guard<mutex> guard(m_mtx);
            return static_cast<size_t>(count_if(m_images.begin(), m_images.end(), [](const pair<size_t, string>& i)
                {
                    return i.first == 0 && i.second == "NONE";
                }));
        }

    private:
        mutable mutex               m_mtx;
        vector<DacpID>              m_dacpIds;
        vector<DmapInfo>            m_dmapInfos;
        vector<pair<size_t, string>> m_images;
    };

    // a RaopServer with AirPlay 1 only, on the first free port from 5000 on
    class TestReceiver
    {
    public:
        TestReceiver()
            : m_config{ MakeShared<ValueCollection>() }
        {
            VariantValue::Key("APname").Set(m_config, "SonoraPlay-UnitTest"s);
            VariantValue::Key("HWaddress").Set(m_config, vector<uint8_t>{ 0x02, 0x5A, 0x7E, 0x51, 0x00, 0x01 });
            VariantValue::Key("EnableAirPlay2").Set(m_config, false);
            VariantValue::Key("Volume").Set(m_config, static_cast<int64_t>(-144000));   // muted
            VariantValue::Key("StartFill").Set(m_config, 500);
            VariantValue::Key("LowLevelRTP").Set(m_config, 64);
            VariantValue::Key("LevelOffsetRTP").Set(m_config, 64);

            m_server = make_unique<RaopServer>(m_config, MakeShared<DnsSD>(false), &m_events);

            // the port is known once the server listens on it
            for (int i = 0; i < 200 && m_port == 0; ++i)
            {
                m_port = VariantValue::Key("RaopPort").TryGet<int>(m_config).value_or(0);

                if (m_port == 0)
                {
                    this_thread::sleep_for(50ms);
                }
            }
        }

        ~TestReceiver()
        {
            m_server.reset();
        }

        int Port() const noexcept
        {
            return m_port;
        }

        RaopServer& Server() noexcept
        {
            return *m_server;
        }

        const RecordingEvents& Events() const noexcept
        {
            return m_events;
        }

        // a session is active, and from whom
        optional<string> Session() const
        {
            int duration = 0;
            int position = 0;
            string clientID;

            if (!m_server->GetProgress(duration, position, clientID))
            {
                return nullopt;
            }
            return clientID;
        }

    private:
        const SharedPtr<IValueCollection>   m_config;
        RecordingEvents                     m_events;
        unique_ptr<RaopServer>              m_server;
        int                                 m_port{ 0 };
    };

    struct RtspResponse
    {
        int                 status{ 0 };
        map<string, string> headers;    // keys in lowercase

        string Header(const string& lowerCaseKey) const
        {
            const auto i = headers.find(lowerCaseKey);
            return i != headers.end() ? i->second : string{};
        }
    };

    // an RTSP client like iOS (one TCP connection per session), from a given loopback address
    class RtspClient
    {
    public:
        RtspClient(int port, const char* localAddress = "127.0.0.1")
        {
            WSADATA wsaData{};
            m_wsa = ::WSAStartup(MAKEWORD(2, 2), &wsaData) == 0;
            m_sock = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);

            if (m_sock == INVALID_SOCKET)
            {
                return;
            }
            sockaddr_in local{};
            local.sin_family = AF_INET;
            ::inet_pton(AF_INET, localAddress, &local.sin_addr);

            if (::bind(m_sock, reinterpret_cast<const sockaddr*>(&local), static_cast<int>(sizeof(local))) != 0)
            {
                return;
            }
            sockaddr_in server{};
            server.sin_family = AF_INET;
            server.sin_port = htons(static_cast<u_short>(port));
            ::inet_pton(AF_INET, "127.0.0.1", &server.sin_addr);
            m_connected = ::connect(m_sock, reinterpret_cast<const sockaddr*>(&server), static_cast<int>(sizeof(server))) == 0;
        }

        ~RtspClient()
        {
            if (m_sock != INVALID_SOCKET)
            {
                ::closesocket(m_sock);
            }
            if (m_wsa)
            {
                ::WSACleanup();
            }
        }

        RtspClient(const RtspClient&) = delete;
        RtspClient& operator=(const RtspClient&) = delete;

        bool Connected() const noexcept
        {
            return m_connected;
        }

        RtspResponse Request(const string& method, const vector<pair<string, string>>& headers, const string& body = {},
            const string& contentType = {})
        {
            string request = method + (method == "OPTIONS" ? " * "s : " rtsp://127.0.0.1/3413821438 "s) + "RTSP/1.0\r\n"s;
            request += "CSeq: "s + to_string(++m_cseq) + "\r\n"s;

            for (const auto& header : headers)
            {
                request += header.first + ": "s + header.second + "\r\n"s;
            }
            if (!body.empty())
            {
                request += "Content-Type: "s + contentType + "\r\n"s;
                request += "Content-Length: "s + to_string(body.size()) + "\r\n"s;
            }
            request += "\r\n"s + body;

            RtspResponse response;

            if (!Send(request))
            {
                return response;
            }
            // the header of the response
            string data;
            const auto deadline = chrono::steady_clock::now() + 10s;

            while (data.find("\r\n\r\n") == string::npos && chrono::steady_clock::now() < deadline && !m_closed)
            {
                ReadSome(data);
            }
            const size_t end = data.find("\r\n\r\n");

            if (end == string::npos)
            {
                return response;
            }
            size_t lineStart = 0;
            bool first = true;

            while (lineStart < end)
            {
                size_t lineEnd = data.find("\r\n", lineStart);
                const string line = data.substr(lineStart, lineEnd - lineStart);
                lineStart = lineEnd + 2;

                if (first)
                {
                    // "RTSP/1.0 200 OK"
                    first = false;
                    const size_t space = line.find(' ');
                    response.status = space != string::npos ? atoi(line.c_str() + space + 1) : 0;
                    continue;
                }
                const size_t colon = line.find(':');

                if (colon != string::npos)
                {
                    string key = line.substr(0, colon);
                    transform(key.begin(), key.end(), key.begin(), [](char c) { return static_cast<char>(tolower(static_cast<unsigned char>(c))); });
                    string value = line.substr(colon + 1);
                    value.erase(0, value.find_first_not_of(' '));
                    response.headers[key] = value;
                }
            }
            // (a body, if any, isn't needed)
            const size_t contentLength = static_cast<size_t>(atoi(response.Header("content-length").c_str()));
            string rest = data.substr(end + 4);

            while (rest.size() < contentLength && chrono::steady_clock::now() < deadline && !m_closed)
            {
                ReadSome(rest);
            }
            return response;
        }

        // closes the connection (as iOS does after a TEARDOWN) and waits until the server has closed its side:
        // by then it has handled the end of the connection as well
        bool Close(chrono::milliseconds timeout)
        {
            if (::shutdown(m_sock, SD_SEND) != 0)
            {
                return false;
            }
            string ignored;
            const auto deadline = chrono::steady_clock::now() + timeout;

            while (!m_closed && chrono::steady_clock::now() < deadline)
            {
                ReadSome(ignored);
            }
            return m_closed;
        }

    private:
        bool Send(const string& data)
        {
            size_t offset = 0;

            while (offset < data.size())
            {
                const int n = ::send(m_sock, data.data() + offset, static_cast<int>(data.size() - offset), 0);

                if (n <= 0)
                {
                    return false;
                }
                offset += static_cast<size_t>(n);
            }
            return true;
        }

        void ReadSome(string& data)
        {
            fd_set readable;
            FD_ZERO(&readable);
            FD_SET(m_sock, &readable);
            timeval timeout{ 0, 50000 };

            if (::select(0, &readable, nullptr, nullptr, &timeout) <= 0)
            {
                return;
            }
            char buffer[4096];
            const int n = ::recv(m_sock, buffer, static_cast<int>(sizeof(buffer)), 0);

            if (n <= 0)
            {
                m_closed = true;
                return;
            }
            data.append(buffer, static_cast<size_t>(n));
        }

        SOCKET  m_sock{ INVALID_SOCKET };
        bool    m_wsa{ false };
        bool    m_connected{ false };
        bool    m_closed{ false };
        int     m_cseq{ 0 };
    };

    // the DACP-ID and Active-Remote of the test sender (an iPhone sends them with ANNOUNCE and SETUP)
    const string DacpId = "14413BE4996FEA4D"s;
    const uint64_t DacpIdValue = 0x14413BE4996FEA4DULL;
    const string ActiveRemote = "2543110914"s;

    const string Sdp =
        "v=0\r\n"
        "o=iTunes 3413821438 0 IN IP4 127.0.0.1\r\n"
        "s=iTunes\r\n"
        "c=IN IP4 127.0.0.1\r\n"
        "t=0 0\r\n"
        "i=Unit Test iPhone\r\n"
        "m=audio 0 RTP/AVP 96\r\n"
        "a=rtpmap:96 AppleLossless\r\n"
        "a=fmtp:96 352 0 16 40 10 14 2 255 0 0 44100\r\n"s;

    // ANNOUNCE, SETUP and RECORD of an (unencrypted) AirPlay 1 session; true if all of them succeeded
    bool StartSession(RtspClient& client, bool withDacp)
    {
        vector<pair<string, string>> headers = { { "User-Agent"s, "AirPlay/770.8.1"s } };

        if (withDacp)
        {
            headers.emplace_back("DACP-ID"s, DacpId);
            headers.emplace_back("Active-Remote"s, ActiveRemote);
        }
        if (client.Request("ANNOUNCE"s, headers, Sdp, "application/sdp"s).status != 200)
        {
            return false;
        }
        auto setupHeaders = headers;
        setupHeaders.emplace_back("Transport"s, "RTP/AVP/UDP;unicast;interleaved=0-1;mode=record;control_port=6001;timing_port=6002"s);
        const auto setup = client.Request("SETUP"s, setupHeaders);

        if (setup.status != 200 || setup.Header("transport").find("server_port="s) == string::npos)
        {
            return false;
        }
        return client.Request("RECORD"s, { { "RTP-Info"s, "seq=1000;rtptime=88200"s }, { "Range"s, "npt=0-"s } }).status == 200;
    }

    // the sender ends its session (also on a pause, after a while) and closes the connection
    bool EndSession(RtspClient& client)
    {
        return client.Request("TEARDOWN"s, {}).status == 200 && client.Close(5s);
    }

    // a second loopback address for "another sender" (Windows routes all of 127.0.0.0/8 to the loopback interface)
    bool CanUseSecondLoopbackAddress(int port)
    {
        RtspClient probe(port, "127.0.0.2");
        return probe.Connected() && probe.Close(5s);
    }

    //
    // AirPlay 2
    //

    // an ALAC frame in "escape" (uncompressed) mode: 352 stereo 16-bit samples of silence
    AirPlay2::Bytes SilentAlacFrame()
    {
        vector<bool> bits;
        const auto put = [&bits](uint32_t v, int n)
            {
                for (int i = n - 1; i >= 0; --i)
                {
                    bits.push_back((v >> i) & 1);
                }
            };
        put(1, 3);      // element type: CPE (stereo)
        put(0, 4);      // element instance tag
        put(0, 12);     // unused
        put(0, 1);      // no explicit frame size
        put(0, 2);      // no shifted bytes
        put(1, 1);      // not compressed
        bits.insert(bits.end(), 352 * 32, false);
        put(7, 3);      // end element

        AirPlay2::Bytes frame((bits.size() + 7) / 8, 0);

        for (size_t i = 0; i < bits.size(); ++i)
        {
            if (bits[i])
            {
                frame[i / 8] |= static_cast<uint8_t>(0x80 >> (i % 8));
            }
        }
        return frame;
    }

    // an encrypted AirPlay 2 audio packet: [4 seq][4 timestamp][4 ssrc][ciphertext][16 tag][8 nonce]
    AirPlay2::Bytes AudioPacket(const AirPlay2::Bytes& key, uint32_t seq, uint32_t timestamp, const AirPlay2::Bytes& payload)
    {
        // SSRC 0xFACE: ALAC, 44.1 kHz, 16-bit, stereo
        constexpr uint32_t ssrc = 0x0000FACE;

        AirPlay2::Bytes packet(12 + payload.size() + 16 + 8);
        const uint32_t values[3] = { 0x80000000 | seq, timestamp, ssrc };

        for (int i = 0; i < 3; ++i)
        {
            for (int b = 0; b < 4; ++b)
            {
                packet[i * 4 + b] = static_cast<uint8_t>(values[i] >> (24 - 8 * b));
            }
        }
        uint8_t nonce8[8] = { static_cast<uint8_t>(seq), static_cast<uint8_t>(seq >> 8), static_cast<uint8_t>(seq >> 16), 0, 0, 0, 0, 0 };
        uint8_t nonce12[12]{};
        memcpy(nonce12 + 4, nonce8, 8);

        AirPlay2::Crypto::ChaChaEncrypt(key.data(), nonce12, packet.data() + 4, 8, payload.data(), payload.size(),
            packet.data() + 12, packet.data() + 12 + payload.size());
        memcpy(packet.data() + packet.size() - 8, nonce8, 8);
        return packet;
    }

    constexpr int Rate = 44100;
    constexpr uint32_t FramesPerPacket = 352;
    constexpr uint64_t ClockId = 0x42;
    constexpr int64_t SenderNetworkNs = 7'000'000'000LL;   // (no PTP clock in the tests: the sender's time isn't used)

    uint32_t Frames(chrono::milliseconds ms)
    {
        return static_cast<uint32_t>(static_cast<int64_t>(ms.count()) * Rate / 1000);
    }

    // a buffered AirPlay 2 stream, muted, without a PTP clock (as with a sender whose timing can't be used)
    class TestStream
    {
    public:
        TestStream()
            : m_config{ MakeShared<ValueCollection>() }
            , m_payload{ SilentAlacFrame() }
        {
            VariantValue::Key("Volume").Set(m_config, static_cast<int64_t>(-144000));
            VariantValue::Key("StartFill").Set(m_config, 500);

            AirPlay2::Ap2SessionParams params;
            params.type = AirPlay2::StreamType::Buffered;
            params.sharedKey = AirPlay2::Crypto::RandomBytes(32);
            params.clientID = "127.0.0.1";
            AirPlay2::AudioFormatFromAirPlayFormat(0x40000, params.format);
            m_key = params.sharedKey;

            m_session = make_unique<AirPlay2::Ap2AudioSession>(m_config, params, nullptr);
        }

        ~TestStream()
        {
            m_session->Stop();
        }

        AirPlay2::Ap2AudioSession& Session() noexcept
        {
            return *m_session;
        }

        // the sender sends "duration" of audio from the RTP time "timestamp" on (sequence numbers go on)
        void Send(uint32_t timestamp, chrono::milliseconds duration)
        {
            const uint32_t packets = Frames(duration) / FramesPerPacket;

            for (uint32_t i = 0; i < packets; ++i, ++m_seq, timestamp += FramesPerPacket)
            {
                const auto packet = AudioPacket(m_key, m_seq, timestamp, m_payload);
                ASSERT_TRUE(m_session->OnPacket(packet.data(), packet.size()));
            }
        }

        uint32_t NextSeq() const noexcept
        {
            return m_seq;
        }

        // the playback has started (the session made up its own anchor: there's no usable timing from the sender)
        optional<AirPlay2::Anchor> WaitForStart(chrono::milliseconds timeout = 5s) const
        {
            const auto deadline = chrono::steady_clock::now() + timeout;

            while (chrono::steady_clock::now() < deadline)
            {
                const auto anchor = m_session->GetAnchor();

                if (anchor.has_value() && !anchor->fromSender && anchor->localNs.has_value() && m_session->IsPlaying())
                {
                    return anchor;
                }
                this_thread::sleep_for(5ms);
            }
            return nullopt;
        }

        // the RTP time heard right now, by the schedule of a (local) anchor
        static uint32_t HeardNow(const AirPlay2::Anchor& anchor)
        {
            const int64_t elapsedNs = AirPlay2::LocalTimeNs() - anchor.localNs.value();
            return anchor.rtp + static_cast<uint32_t>(AirPlay2::NsToFrames(elapsedNs, Rate));
        }

    private:
        const SharedPtr<IValueCollection>           m_config;
        const AirPlay2::Bytes                       m_payload;
        AirPlay2::Bytes                             m_key;
        unique_ptr<AirPlay2::Ap2AudioSession>       m_session;
        uint32_t                                    m_seq{ 1000 };
    };

    bool CanPlayAirPlay2()
    {
        return AirPlay2::Ap2Decoder::IsAvailable() && !Audio::ListDevices().empty();
    }

    // the same anchor: no restart in between
    bool SameAnchor(const optional<AirPlay2::Anchor>& a, const optional<AirPlay2::Anchor>& b)
    {
        return a.has_value() && b.has_value() && a->rtp == b->rtp && a->localNs == b->localNs && a->fromSender == b->fromSender;
    }
}

//
// AirPlay 1
//

// The sender pauses (FLUSH) and ends its session after a while (TEARDOWN), then resumes with a new session.
// Its remote control must stay all along: the buttons and the media keys resume it.
TEST(PauseResume, AirPlay1RemoteControlSurvivesPauseAndTeardown)
{
    TestReceiver receiver;
    ASSERT_NE(receiver.Port(), 0) << "the RAOP server didn't start";

    {
        RtspClient iPhone(receiver.Port());
        ASSERT_TRUE(iPhone.Connected());
        ASSERT_TRUE(StartSession(iPhone, true));

        const auto ids = receiver.Events().DacpIds();
        ASSERT_EQ(ids.size(), 1u);
        EXPECT_EQ(ids[0].id, DacpIdValue);
        EXPECT_EQ(ids[0].activeRemote, ActiveRemote);
        EXPECT_EQ(ids[0].remoteIP, "127.0.0.1");
        EXPECT_EQ(receiver.Session(), "127.0.0.1"s);

        // pause
        EXPECT_EQ(iPhone.Request("FLUSH"s, { { "RTP-Info"s, "seq=1100;rtptime=123456"s } }).status, 200);
        EXPECT_EQ(receiver.Events().ClearedDacpIds(), 0u) << "a pause has dropped the remote control";
        EXPECT_EQ(receiver.Session(), "127.0.0.1"s) << "a pause has ended the session";

        // the sender ends its session while paused
        ASSERT_TRUE(EndSession(iPhone));
        EXPECT_EQ(receiver.Events().ClearedDacpIds(), 0u) << "the end of a paused session has dropped the remote control";
        EXPECT_FALSE(receiver.Session().has_value());
    }

    // resumed (from here): the sender comes back with a new session
    {
        RtspClient iPhone(receiver.Port());
        ASSERT_TRUE(iPhone.Connected());
        ASSERT_TRUE(StartSession(iPhone, true));
        EXPECT_EQ(receiver.Session(), "127.0.0.1"s);

        const auto ids = receiver.Events().DacpIds();
        ASSERT_FALSE(ids.empty());
        EXPECT_EQ(ids.back().id, DacpIdValue);
        EXPECT_EQ(receiver.Events().ClearedDacpIds(), 0u);

        ASSERT_TRUE(EndSession(iPhone));
    }
    EXPECT_EQ(receiver.Events().ClearedDacpIds(), 0u);
}

// A session without remote control (no DACP-ID: another app, an older sender) doesn't take away the remote control
// of the sender before it, neither from the same address nor from another one.
TEST(PauseResume, AirPlay1SetupWithoutDacpIdKeepsTheRemoteControl)
{
    TestReceiver receiver;
    ASSERT_NE(receiver.Port(), 0) << "the RAOP server didn't start";

    {
        RtspClient iPhone(receiver.Port());
        ASSERT_TRUE(iPhone.Connected());
        ASSERT_TRUE(StartSession(iPhone, true));
        ASSERT_TRUE(EndSession(iPhone));
    }
    {
        RtspClient sameAddress(receiver.Port());
        ASSERT_TRUE(sameAddress.Connected());
        ASSERT_TRUE(StartSession(sameAddress, false));
        EXPECT_EQ(receiver.Events().ClearedDacpIds(), 0u) << "a SETUP without DACP-ID has dropped the remote control";
        ASSERT_TRUE(EndSession(sameAddress));
    }
    if (!CanUseSecondLoopbackAddress(receiver.Port()))
    {
        GTEST_SKIP() << "no second loopback address (127.0.0.2)";
    }
    {
        RtspClient otherSender(receiver.Port(), "127.0.0.2");
        ASSERT_TRUE(otherSender.Connected());
        ASSERT_TRUE(StartSession(otherSender, false));
        EXPECT_EQ(receiver.Session(), "127.0.0.2"s);
        EXPECT_EQ(receiver.Events().ClearedDacpIds(), 0u) << "another sender without DACP-ID has dropped the remote control";
        ASSERT_TRUE(EndSession(otherSender));
    }
    const auto ids = receiver.Events().DacpIds();
    ASSERT_EQ(ids.size(), 1u);
    EXPECT_EQ(ids[0].id, DacpIdValue);
}

// The track info (title, artist, cover) of a sender is cleared when another sender starts a session, not when the
// same sender comes back (e.g. resuming after a pause, which ended its session).
TEST(PauseResume, AirPlay1TrackInfoIsClearedOnlyForAnotherSender)
{
    TestReceiver receiver;
    ASSERT_NE(receiver.Port(), 0) << "the RAOP server didn't start";

    const auto session = [&receiver](const char* address)
        {
            RtspClient sender(receiver.Port(), address);
            ASSERT_TRUE(sender.Connected());
            ASSERT_TRUE(StartSession(sender, true));
            EXPECT_EQ(receiver.Session(), string(address));
            ASSERT_TRUE(EndSession(sender));
        };

    session("127.0.0.1");
    EXPECT_EQ(receiver.Events().ClearedTrackInfos(), 0u) << "the first session has nothing to clear";

    // the same sender again (resumed after a pause)
    session("127.0.0.1");
    EXPECT_EQ(receiver.Events().ClearedTrackInfos(), 0u) << "the track info of a resuming sender has been cleared";
    EXPECT_EQ(receiver.Events().ClearedImages(), 0u);

    if (!CanUseSecondLoopbackAddress(receiver.Port()))
    {
        GTEST_SKIP() << "no second loopback address (127.0.0.2)";
    }
    // another sender: the previous track info doesn't belong to it
    session("127.0.0.2");
    EXPECT_EQ(receiver.Events().ClearedTrackInfos(), 1u);
    EXPECT_EQ(receiver.Events().ClearedImages(), 1u);

    // and back
    session("127.0.0.1");
    EXPECT_EQ(receiver.Events().ClearedTrackInfos(), 2u);
    EXPECT_EQ(receiver.Events().ClearedImages(), 2u);
}

//
// AirPlay 2
//

// Play, pause, resume: the sender anchors the resume a little before the pause position, the playback continues with
// the first frame that hasn't been heard (not again from the anchor, not from the start), the progress goes on.
TEST(PauseResume, AirPlay2ResumesWhereThePauseStopped)
{
    if (!CanPlayAirPlay2())
    {
        GTEST_SKIP() << "no AirPlay 2 decoder or no audio output device";
    }
    TestStream stream;
    auto& session = stream.Session();
    constexpr uint32_t start = 1'000'000u;

    stream.Send(start, 12s);
    session.SetRateAnchor(1., start, SenderNetworkNs, ClockId);

    const auto anchor = stream.WaitForStart();
    ASSERT_TRUE(anchor.has_value()) << "the playback didn't start";
    EXPECT_EQ(anchor->rtp, start);

    this_thread::sleep_for(2500ms);
    EXPECT_TRUE(SameAnchor(session.GetAnchor(), anchor)) << "the playback has restarted while playing";
    const int playedSeconds = session.GetProgressTime();
    EXPECT_GE(playedSeconds, 1);

    // pause: the position heard right now
    const uint32_t pausedAt = TestStream::HeardNow(anchor.value());
    session.SetRateAnchor(0., nullopt, nullopt, 0);

    this_thread::sleep_for(300ms);
    EXPECT_FALSE(session.IsPlaying());
    const int pausedProgress = session.GetProgressTime();
    this_thread::sleep_for(1200ms);
    EXPECT_EQ(session.GetProgressTime(), pausedProgress) << "the progress goes on while paused";
    // (the audio which was in the output when the pause came isn't counted)
    EXPECT_GE(pausedProgress, playedSeconds - 1);

    // resume: anchored 0.6 s before the pause position (as iOS does)
    const uint32_t resumeAnchor = pausedAt - Frames(600ms);
    session.SetRateAnchor(1., resumeAnchor, SenderNetworkNs + 4'000'000'000LL, ClockId);

    const auto resumed = stream.WaitForStart();
    ASSERT_TRUE(resumed.has_value()) << "the playback didn't resume";

    // (a little tolerance: when the player noticed the pause, how the output delay was measured)
    const int32_t fromPause = AirPlay2::RtpDiff(resumed->rtp, pausedAt);
    EXPECT_LE(abs(fromPause), static_cast<int32_t>(Frames(150ms)))
        << "the playback resumed " << fromPause * 1000 / Rate << " ms away from the pause position";
    EXPECT_GT(AirPlay2::RtpDiff(resumed->rtp, resumeAnchor), static_cast<int32_t>(Frames(400ms)))
        << "the audio before the pause position is played again";

    // and it goes on, without restarting
    this_thread::sleep_for(2500ms);
    EXPECT_TRUE(SameAnchor(session.GetAnchor(), resumed)) << "the playback has restarted after the resume";
    EXPECT_TRUE(session.IsPlaying());
    EXPECT_GE(session.GetProgressTime(), pausedProgress + 1) << "the progress doesn't go on after the resume";
}

// While paused, the user skips (or seeks): FLUSHBUFFERED drops the old audio, the resume starts at the new position.
TEST(PauseResume, AirPlay2FlushWhilePausedStartsAtTheNewPosition)
{
    if (!CanPlayAirPlay2())
    {
        GTEST_SKIP() << "no AirPlay 2 decoder or no audio output device";
    }
    TestStream stream;
    auto& session = stream.Session();
    constexpr uint32_t start = 2'000'000u;

    stream.Send(start, 10s);
    session.SetRateAnchor(1., start, SenderNetworkNs, ClockId);
    ASSERT_TRUE(stream.WaitForStart().has_value()) << "the playback didn't start";
    this_thread::sleep_for(1500ms);

    session.SetRateAnchor(0., nullopt, nullopt, 0);
    this_thread::sleep_for(500ms);

    // the next track: flushed up to the new audio, which starts on another timeline
    const uint32_t next = start + Frames(120s);
    AirPlay2::FlushRequest flush;
    flush.untilSeq = stream.NextSeq();
    flush.untilTimestamp = next;
    session.FlushBuffered(flush);
    EXPECT_EQ(session.GetQueuedFrames(), 0u) << "audio of the old position is left";

    stream.Send(next, 6s);
    const size_t queued = session.GetQueuedFrames();
    EXPECT_EQ(queued, Frames(6s) / FramesPerPacket);

    session.SetRateAnchor(1., next, SenderNetworkNs + 9'000'000'000LL, ClockId);
    const auto resumed = stream.WaitForStart();
    ASSERT_TRUE(resumed.has_value()) << "the playback didn't start at the new position";
    EXPECT_EQ(resumed->rtp, next) << "the playback didn't start at the beginning of the new audio";

    this_thread::sleep_for(2000ms);
    EXPECT_TRUE(SameAnchor(session.GetAnchor(), resumed)) << "the playback has restarted";
    EXPECT_TRUE(session.IsPlaying());
    EXPECT_LT(session.GetQueuedFrames(), queued);
}

// While paused, the user goes back a little (seeking on the same timeline): the resume starts at the seek position,
// not at the old pause position (which is within reach of the new anchor, but belongs to the position before the flush).
TEST(PauseResume, AirPlay2SeekBackWhilePausedStartsAtTheSeekPosition)
{
    if (!CanPlayAirPlay2())
    {
        GTEST_SKIP() << "no AirPlay 2 decoder or no audio output device";
    }
    TestStream stream;
    auto& session = stream.Session();
    constexpr uint32_t start = 4'000'000u;

    stream.Send(start, 10s);
    session.SetRateAnchor(1., start, SenderNetworkNs, ClockId);

    const auto anchor = stream.WaitForStart();
    ASSERT_TRUE(anchor.has_value()) << "the playback didn't start";
    this_thread::sleep_for(3000ms);

    const uint32_t pausedAt = TestStream::HeardNow(anchor.value());
    session.SetRateAnchor(0., nullopt, nullopt, 0);
    this_thread::sleep_for(500ms);

    // 2 s back: the sender flushes and sends the audio from there again
    const uint32_t seekTo = pausedAt - Frames(2000ms);
    AirPlay2::FlushRequest flush;
    flush.untilSeq = stream.NextSeq();
    flush.untilTimestamp = seekTo;
    session.FlushBuffered(flush);
    EXPECT_EQ(session.GetQueuedFrames(), 0u);

    stream.Send(seekTo, 6s);
    session.SetRateAnchor(1., seekTo, SenderNetworkNs + 9'000'000'000LL, ClockId);

    const auto resumed = stream.WaitForStart();
    ASSERT_TRUE(resumed.has_value()) << "the playback didn't start at the seek position";
    EXPECT_EQ(resumed->rtp, seekTo) << "the playback started " << AirPlay2::RtpDiff(resumed->rtp, seekTo) * 1000 / Rate
        << " ms after the seek position";

    this_thread::sleep_for(1500ms);
    EXPECT_TRUE(SameAnchor(session.GetAnchor(), resumed)) << "the playback has restarted";
    EXPECT_TRUE(session.IsPlaying());
}

// The timestamps jump (the next track on a new timeline) without timing from the sender: the playback goes on with
// the new timeline, it doesn't restart (a restart replays the output's audio and meets the same jump again).
TEST(PauseResume, AirPlay2TimestampJumpWithoutTimingDoesNotRestart)
{
    if (!CanPlayAirPlay2())
    {
        GTEST_SKIP() << "no AirPlay 2 decoder or no audio output device";
    }
    TestStream stream;
    auto& session = stream.Session();
    constexpr uint32_t start = 3'000'000u;
    constexpr uint32_t jumped = 900'000'000u;

    stream.Send(start, 1500ms);
    const uint32_t beforeJump = Frames(1500ms) / FramesPerPacket * FramesPerPacket;
    stream.Send(jumped, 8s);
    session.SetRateAnchor(1., start, SenderNetworkNs, ClockId);

    const auto anchor = stream.WaitForStart();
    ASSERT_TRUE(anchor.has_value()) << "the playback didn't start";

    // past the jump: the anchor has moved along once, then it stays
    this_thread::sleep_for(2500ms);
    const auto afterJump = session.GetAnchor();
    ASSERT_TRUE(afterJump.has_value());
    EXPECT_FALSE(afterJump->fromSender);
    EXPECT_EQ(afterJump->localNs, anchor->localNs) << "the schedule has changed at the jump";
    // the first frame of the new timeline is heard right after the last one of the old timeline
    EXPECT_EQ(afterJump->rtp, jumped - beforeJump);
    const int progress = session.GetProgressTime();

    this_thread::sleep_for(2000ms);
    EXPECT_TRUE(SameAnchor(session.GetAnchor(), afterJump)) << "the playback restarts after the jump";
    EXPECT_TRUE(session.IsPlaying());
    EXPECT_GE(session.GetProgressTime(), progress + 1) << "the playback doesn't go on after the jump";
}
