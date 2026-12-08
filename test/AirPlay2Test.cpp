#include <gtest/gtest.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>
#include <vector>
#include "airplay2/AirPlay2Handler.h"
#include "airplay2/Ap2AudioSession.h"
#include "airplay2/Ap2Crypto.h"
#include "airplay2/Ap2Decoder.h"
#include "airplay2/Ap2Playback.h"
#include "airplay2/FairPlaySetup.h"
#include "airplay2/Pairing.h"
#include "airplay2/Plist.h"
#include "airplay2/PtpClock.h"
#include "airplay2/SecureChannel.h"
#include "airplay2/Srp.h"
#include "airplay2/Tlv8.h"
#include "RaopServer.h"
#include "dnssd.h"
#include <chrono>
#include <cstdlib>
#include <thread>
#include <spdlog/spdlog.h>
#include "sockpp/tcp_acceptor.h"
#include "sockpp/tcp_connector.h"

using namespace std;
using namespace AirPlay2;

namespace
{
    Bytes FromString(const string& s)
    {
        return Bytes(s.begin(), s.end());
    }

    // runs pair-setup M1 to M4 with the correct PIN, returns the SRP session key (empty on failure)
    Bytes RunPairSetupM1ToM4(Pairing& pairing, uint8_t flags)
    {
        Tlv8 m1;
        m1.Add(TlvType::Method, 0);
        m1.Add(TlvType::State, 1);

        if (flags)
        {
            m1.Add(TlvType::Flags, flags);
        }
        auto data = m1.Encode();
        Bytes response;
        Tlv8 m2;

        if (!pairing.HandlePairSetup(data.data(), data.size(), response) || !Tlv8::Decode(response.data(), response.size(), m2)
            || !m2.Get(TlvType::Salt) || !m2.Get(TlvType::PublicKey))
        {
            return {};
        }
        SrpClient client("Pair-Setup", Pairing::SetupPin);
        Bytes proof;

        if (!client.ProcessChallenge(*m2.Get(TlvType::Salt), *m2.Get(TlvType::PublicKey), proof))
        {
            return {};
        }
        Tlv8 m3;
        m3.Add(TlvType::State, 3);
        m3.Add(TlvType::PublicKey, client.PublicKey());
        m3.Add(TlvType::Proof, proof);
        data = m3.Encode();
        Tlv8 m4;

        if (!pairing.HandlePairSetup(data.data(), data.size(), response) || !Tlv8::Decode(response.data(), response.size(), m4)
            || !m4.Get(TlvType::Proof) || !client.VerifyServer(*m4.Get(TlvType::Proof)))
        {
            return {};
        }
        return client.SessionKey();
    }

    // encrypted AirPlay 2 audio packet
    Bytes MakeAudioPacket(const Bytes& key, uint32_t seq, uint32_t timestamp, uint32_t ssrc = 0x16000000, size_t payloadSize = 32)
    {
        const Bytes payload(payloadSize, 0);
        Bytes packet(12 + payload.size() + 16 + 8);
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
}

TEST(AirPlay2, SeqDiff)
{
    EXPECT_EQ(SeqDiff(10, 5), 5);
    EXPECT_EQ(SeqDiff(5, 10), -5);
    EXPECT_EQ(SeqDiff(2, 0x7ffffe), 4);
    EXPECT_EQ(SeqDiff(0x7ffffe, 2), -4);
}

TEST(AirPlay2, FlushTrackerImmediate)
{
    FlushTracker flush;
    EXPECT_TRUE(flush.Empty());

    flush.Immediate(100);
    EXPECT_TRUE(flush.IsFlushed(50));
    EXPECT_TRUE(flush.IsFlushed(99));
    EXPECT_FALSE(flush.IsFlushed(100));
    EXPECT_FALSE(flush.IsFlushed(101));

    // still receiving old frames
    flush.OnFrame(99);
    EXPECT_FALSE(flush.Empty());

    // the stream reached the end of the flush
    flush.OnFrame(100);
    EXPECT_TRUE(flush.Empty());
    EXPECT_FALSE(flush.IsFlushed(50));

    // wrap around
    flush.Immediate(5);
    EXPECT_TRUE(flush.IsFlushed(0x7ffff0));
    EXPECT_FALSE(flush.IsFlushed(5));
    flush.OnFrame(0x7fffff);
    EXPECT_FALSE(flush.Empty());
    flush.OnFrame(6);
    EXPECT_TRUE(flush.Empty());
}

TEST(AirPlay2, FlushTrackerDeferred)
{
    FlushTracker flush;
    flush.Deferred(200, 300);
    EXPECT_FALSE(flush.IsFlushed(199));
    EXPECT_TRUE(flush.IsFlushed(200));
    EXPECT_TRUE(flush.IsFlushed(299));
    EXPECT_FALSE(flush.IsFlushed(300));

    flush.OnFrame(250);
    EXPECT_FALSE(flush.Empty());
    flush.OnFrame(300);
    EXPECT_TRUE(flush.Empty());

    // invalid range is ignored
    flush.Deferred(300, 300);
    EXPECT_TRUE(flush.Empty());

    // an immediate flush cancels deferred flushes
    flush.Deferred(400, 500);
    flush.Immediate(350);
    EXPECT_FALSE(flush.IsFlushed(450));
    flush.Clear();
    EXPECT_TRUE(flush.Empty());
}

TEST(AirPlay2, FlushBufferedWithTimestampJump)
{
    if (!Ap2Decoder::IsAvailable())
    {
        GTEST_SKIP() << "no AirPlay 2 decoder";
    }
    auto config = MakeShared<ValueCollection>();

    Ap2SessionParams params;
    params.type = StreamType::Buffered;
    params.sharedKey = AirPlay2::Crypto::RandomBytes(32);
    params.clientID = "127.0.0.1";
    ASSERT_TRUE(AudioFormatFromAirPlayFormat(0x800000, params.format));

    Ap2AudioSession session(config, params, nullptr);

    // first track: rtp timestamps around 1616863876
    uint32_t ts = 1616863876u;

    for (uint32_t seq = 1000; seq < 1100; ++seq, ts += 1024)
    {
        const auto packet = MakeAudioPacket(params.sharedKey, seq, ts);
        session.OnPacket(packet.data(), packet.size());
    }
    EXPECT_EQ(session.GetQueuedFrames(), 100u);

    // the user skips to the next track: everything before 1100 is flushed
    FlushRequest request;
    request.untilSeq = 1100;
    request.untilTimestamp = ts;
    session.FlushBuffered(request);
    EXPECT_EQ(session.GetQueuedFrames(), 0u);

    // the next track has completely different timestamps (more than 2^31 apart)
    ts = 4129416191u;

    for (uint32_t seq = 1100; seq < 1150; ++seq, ts += 1024)
    {
        const auto packet = MakeAudioPacket(params.sharedKey, seq, ts);
        session.OnPacket(packet.data(), packet.size());
    }
    // the new frames must not be dropped
    EXPECT_EQ(session.GetQueuedFrames(), 50u);

    // a later flush with a deferred range
    request = {};
    request.fromSeq = 1120;
    request.untilSeq = 1130;
    request.untilTimestamp = ts;
    session.FlushBuffered(request);
    EXPECT_EQ(session.GetQueuedFrames(), 40u);

    session.Stop();
}

TEST(AirPlay2, MediaRemoteCommands)
{
    EXPECT_EQ(Service::MediaRemoteCommand("play"), 0);
    EXPECT_EQ(Service::MediaRemoteCommand("pause"), 1);
    EXPECT_EQ(Service::MediaRemoteCommand("playpause"), 2);
    EXPECT_EQ(Service::MediaRemoteCommand("stop"), 3);
    EXPECT_EQ(Service::MediaRemoteCommand("nextitem"), 4);
    EXPECT_EQ(Service::MediaRemoteCommand("previtem"), 5);
    EXPECT_EQ(Service::MediaRemoteCommand("volumeup"), -1);
}

TEST(AirPlay2, EventChannelCommand)
{
    const Bytes secret = AirPlay2::Crypto::RandomBytes(32);

    sockpp::tcp_acceptor acceptor;
    ASSERT_TRUE(acceptor.open(sockpp::inet_address("127.0.0.1", 0)));
    const auto port = sockpp::inet_address(acceptor.address()).port();

    // the sender (controller) connects to our event port
    sockpp::tcp_connector sender;
    ASSERT_TRUE(sender.connect(sockpp::inet_address("127.0.0.1", port)));
    auto accepted = acceptor.accept();
    ASSERT_TRUE(accepted.is_open());

    EventChannel channel(move(accepted), secret, "127.0.0.1");

    thread senderThread([&sender, &secret]()
        {
            auto cipher = SecureChannel::ForEvents(secret, true);
            string request;
            uint8_t buffer[4096];

            for (;;)
            {
                const auto n = sender.read(buffer, sizeof(buffer));

                if (n <= 0 || !cipher.Decrypt(buffer, static_cast<size_t>(n), request))
                {
                    return;
                }
                const auto headerEnd = request.find("\r\n\r\n");

                if (headerEnd != string::npos)
                {
                    const auto cl = request.find("Content-Length: ");
                    const size_t length = cl == string::npos ? 0 : strtoul(request.c_str() + cl + 16, nullptr, 10);

                    if (request.size() >= headerEnd + 4 + length)
                    {
                        break;
                    }
                }
            }
            EXPECT_EQ(request.rfind("POST /command RTSP/1.0\r\n", 0), 0u);
            EXPECT_NE(request.find("Content-Type: application/x-apple-binary-plist"), string::npos);

            Plist command;
            ASSERT_TRUE(Plist::FromBinary(request.substr(request.find("\r\n\r\n") + 4), command));
            EXPECT_EQ(command.Get("type").AsString(), "sendMediaRemoteCommand");
            EXPECT_EQ(command.Get("modernMediaRemoteCommand").AsUInt(), 4u);

            const string response = "RTSP/1.0 200 OK\r\nContent-Length: 0\r\n\r\n";
            string encrypted;
            cipher.Encrypt(reinterpret_cast<const uint8_t*>(response.data()), response.size(), encrypted);
            sender.write_n(encrypted.data(), encrypted.size());
        });

    auto command = Plist::Dict();
    command.Set("type", Plist::String("sendMediaRemoteCommand"));
    command.Set("modernMediaRemoteCommand", Plist::UInteger(4));
    EXPECT_EQ(channel.PostCommand(command), 200);
    senderThread.join();

    EXPECT_TRUE(channel.Poll());

    // the sender closes the connection
    sender.close();

    for (int i = 0; i < 50 && channel.Poll(); ++i)
    {
        this_thread::sleep_for(10ms);
    }
    EXPECT_FALSE(channel.Poll());
    EXPECT_EQ(channel.PostCommand(command), -1);
}

TEST(AirPlay2, Tlv8Fragmentation)
{
    Bytes large(700);

    for (size_t i = 0; i < large.size(); ++i)
    {
        large[i] = static_cast<uint8_t>(i);
    }
    Tlv8 tlv;
    tlv.Add(TlvType::State, 3);
    tlv.Add(TlvType::PublicKey, large);
    tlv.Add(TlvType::Proof, Bytes{ 1, 2, 3 });

    const auto encoded = tlv.Encode();
    // 700 bytes need 3 fragments
    EXPECT_EQ(encoded.size(), 3u + (2u * 3u + 700u) + 5u);

    Tlv8 decoded;
    ASSERT_TRUE(Tlv8::Decode(encoded.data(), encoded.size(), decoded));

    uint8_t state = 0;
    EXPECT_TRUE(decoded.GetByte(TlvType::State, state));
    EXPECT_EQ(state, 3);
    ASSERT_NE(decoded.Get(TlvType::PublicKey), nullptr);
    EXPECT_EQ(*decoded.Get(TlvType::PublicKey), large);
    ASSERT_NE(decoded.Get(TlvType::Proof), nullptr);
    EXPECT_EQ(decoded.Get(TlvType::Proof)->size(), 3u);
    EXPECT_EQ(decoded.Get(TlvType::Salt), nullptr);

    // truncated data
    EXPECT_FALSE(Tlv8::Decode(encoded.data(), 10, decoded));
}

TEST(AirPlay2, PlistRoundTrip)
{
    auto dict = Plist::Dict();
    dict.Set("bool", Plist::Bool(true));
    dict.Set("small", Plist::Integer(42));
    dict.Set("negative", Plist::Integer(-5));
    dict.Set("big", Plist::UInteger(0x18340405C4A00ULL));
    dict.Set("huge", Plist::UInteger(0xF7FE018E00E00000ULL));
    dict.Set("real", Plist::Real(-18.5));
    dict.Set("string", Plist::String("hello"));
    dict.Set("data", Plist::Data(Bytes{ 0, 1, 2, 255 }));

    auto arr = Plist::Array();
    auto inner = Plist::Dict();
    inner.Set("type", Plist::Integer(103));
    arr.Append(move(inner));
    arr.Append(Plist::String("x"));
    dict.Set("streams", move(arr));

    const auto binary = dict.ToBinary();
    ASSERT_GE(binary.size(), 40u);
    EXPECT_EQ(memcmp(binary.data(), "bplist00", 8), 0);

    Plist parsed;
    ASSERT_TRUE(Plist::FromBinary(binary.data(), binary.size(), parsed));
    ASSERT_TRUE(parsed.IsDict());
    EXPECT_TRUE(parsed.Get("bool").AsBool());
    EXPECT_EQ(parsed.Get("small").AsInt(), 42);
    EXPECT_EQ(parsed.Get("negative").AsInt(), -5);
    EXPECT_EQ(parsed.Get("big").AsUInt(), 0x18340405C4A00ULL);
    EXPECT_EQ(parsed.Get("huge").AsUInt(), 0xF7FE018E00E00000ULL);
    EXPECT_DOUBLE_EQ(parsed.Get("real").AsReal(), -18.5);
    EXPECT_EQ(parsed.Get("string").AsString(), "hello");
    EXPECT_EQ(parsed.Get("data").AsData(), (Bytes{ 0, 1, 2, 255 }));
    ASSERT_TRUE(parsed.Get("streams").IsArray());
    ASSERT_EQ(parsed.Get("streams").Size(), 2u);
    EXPECT_EQ(parsed.Get("streams")[0].Get("type").AsInt(), 103);
    EXPECT_EQ(parsed.Get("streams")[1].AsString(), "x");
    EXPECT_TRUE(parsed.Get("missing").IsNull());

    // garbage
    const string garbage = "bplist00garbage";
    EXPECT_FALSE(Plist::FromBinary(garbage, parsed));
}

TEST(AirPlay2, Srp)
{
    SrpServer server("Pair-Setup", "3939");
    SrpClient client("Pair-Setup", "3939");

    Bytes M1;
    ASSERT_TRUE(client.ProcessChallenge(server.Salt(), server.PublicKey(), M1));

    Bytes proof;
    ASSERT_TRUE(server.VerifyClient(client.PublicKey(), M1, proof));
    EXPECT_TRUE(client.VerifyServer(proof));
    EXPECT_EQ(server.SessionKey().size(), 64u);
    EXPECT_EQ(server.SessionKey(), client.SessionKey());

    // wrong password
    SrpServer server2("Pair-Setup", "3939");
    SrpClient wrong("Pair-Setup", "1234");
    ASSERT_TRUE(wrong.ProcessChallenge(server2.Salt(), server2.PublicKey(), M1));
    EXPECT_FALSE(server2.VerifyClient(wrong.PublicKey(), M1, proof));
}

TEST(AirPlay2, TransientPairSetupAndControlChannel)
{
    const auto identity = AirPlay2::Crypto::Ed25519Key::Generate();
    Pairing pairing(identity, "AA:BB:CC:DD:EE:FF");

    // M1
    Tlv8 m1;
    m1.Add(TlvType::Method, 0);
    m1.Add(TlvType::State, 1);
    m1.Add(TlvType::Flags, 0x10);
    auto data = m1.Encode();

    Bytes response;
    ASSERT_TRUE(pairing.HandlePairSetup(data.data(), data.size(), response));

    Tlv8 m2;
    ASSERT_TRUE(Tlv8::Decode(response.data(), response.size(), m2));
    uint8_t state = 0;
    ASSERT_TRUE(m2.GetByte(TlvType::State, state));
    EXPECT_EQ(state, 2);
    ASSERT_NE(m2.Get(TlvType::Salt), nullptr);
    ASSERT_NE(m2.Get(TlvType::PublicKey), nullptr);

    // M3
    SrpClient client("Pair-Setup", Pairing::SetupPin);
    Bytes proof;
    ASSERT_TRUE(client.ProcessChallenge(*m2.Get(TlvType::Salt), *m2.Get(TlvType::PublicKey), proof));

    Tlv8 m3;
    m3.Add(TlvType::State, 3);
    m3.Add(TlvType::PublicKey, client.PublicKey());
    m3.Add(TlvType::Proof, proof);
    data = m3.Encode();

    Bytes secret;
    EXPECT_FALSE(pairing.TakeEncryptionSecret(secret));
    ASSERT_TRUE(pairing.HandlePairSetup(data.data(), data.size(), response));

    Tlv8 m4;
    ASSERT_TRUE(Tlv8::Decode(response.data(), response.size(), m4));
    ASSERT_TRUE(m4.GetByte(TlvType::State, state));
    EXPECT_EQ(state, 4);
    EXPECT_EQ(m4.Get(TlvType::Error), nullptr);
    ASSERT_NE(m4.Get(TlvType::Proof), nullptr);
    EXPECT_TRUE(client.VerifyServer(*m4.Get(TlvType::Proof)));

    ASSERT_TRUE(pairing.TakeEncryptionSecret(secret));
    EXPECT_FALSE(pairing.TakeEncryptionSecret(secret));
    EXPECT_EQ(secret, client.SessionKey());

    // encrypted control channel (controller <-> accessory)
    auto controller = SecureChannel::ForControl(client.SessionKey(), false);
    auto accessory = SecureChannel::ForControl(secret, true);

    string request = "SETUP rtsp://1.2.3.4/123 RTSP/1.0\r\nCSeq: 3\r\n\r\n";
    request += string(3000, 'x'); // more than one frame

    string wire;
    controller.Encrypt(reinterpret_cast<const uint8_t*>(request.data()), request.size(), wire);
    const size_t frames = (request.size() + SecureChannel::MaxFrameSize - 1) / SecureChannel::MaxFrameSize;
    EXPECT_EQ(frames, 3u);
    EXPECT_EQ(wire.size(), request.size() + frames * (2 + 16));

    // feed in small pieces to test partial frames
    string plain;

    for (size_t i = 0; i < wire.size(); i += 7)
    {
        const size_t n = min<size_t>(7, wire.size() - i);
        ASSERT_TRUE(accessory.Decrypt(reinterpret_cast<const uint8_t*>(wire.data()) + i, n, plain));
    }
    EXPECT_FALSE(accessory.HasPartialFrame());
    EXPECT_EQ(plain, request);

    // and back
    const string reply = "RTSP/1.0 200 OK\r\nCSeq: 3\r\n\r\n";
    wire.clear();
    accessory.Encrypt(reinterpret_cast<const uint8_t*>(reply.data()), reply.size(), wire);
    plain.clear();
    ASSERT_TRUE(controller.Decrypt(reinterpret_cast<const uint8_t*>(wire.data()), wire.size(), plain));
    EXPECT_EQ(plain, reply);

    // tampering is detected
    wire.clear();
    accessory.Encrypt(reinterpret_cast<const uint8_t*>(reply.data()), reply.size(), wire);
    wire[5] ^= 1;
    plain.clear();
    EXPECT_FALSE(controller.Decrypt(reinterpret_cast<const uint8_t*>(wire.data()), wire.size(), plain));
}

TEST(AirPlay2, WrongPinIsRejected)
{
    Pairing pairing(AirPlay2::Crypto::Ed25519Key::Generate(), "AA:BB:CC:DD:EE:FF");

    Tlv8 m1;
    m1.Add(TlvType::Method, 0);
    m1.Add(TlvType::State, 1);
    auto data = m1.Encode();

    Bytes response;
    ASSERT_TRUE(pairing.HandlePairSetup(data.data(), data.size(), response));
    Tlv8 m2;
    ASSERT_TRUE(Tlv8::Decode(response.data(), response.size(), m2));

    SrpClient client("Pair-Setup", "0000");
    Bytes proof;
    ASSERT_TRUE(client.ProcessChallenge(*m2.Get(TlvType::Salt), *m2.Get(TlvType::PublicKey), proof));

    Tlv8 m3;
    m3.Add(TlvType::State, 3);
    m3.Add(TlvType::PublicKey, client.PublicKey());
    m3.Add(TlvType::Proof, proof);
    data = m3.Encode();
    ASSERT_TRUE(pairing.HandlePairSetup(data.data(), data.size(), response));

    Tlv8 m4;
    ASSERT_TRUE(Tlv8::Decode(response.data(), response.size(), m4));
    uint8_t error = 0;
    EXPECT_TRUE(m4.GetByte(TlvType::Error, error));
    EXPECT_EQ(error, static_cast<uint8_t>(TlvError::Authentication));

    Bytes secret;
    EXPECT_FALSE(pairing.TakeEncryptionSecret(secret));
}

TEST(AirPlay2, PairVerify)
{
    const auto identity = AirPlay2::Crypto::Ed25519Key::Generate();
    const string deviceId = "AA:BB:CC:DD:EE:FF";
    Pairing pairing(identity, deviceId);

    Bytes clientPriv, clientPub;
    AirPlay2::Crypto::X25519Generate(clientPriv, clientPub);

    Tlv8 m1;
    m1.Add(TlvType::State, 1);
    m1.Add(TlvType::PublicKey, clientPub);
    auto data = m1.Encode();

    Bytes response;
    ASSERT_TRUE(pairing.HandlePairVerify(data.data(), data.size(), response));

    Tlv8 m2;
    ASSERT_TRUE(Tlv8::Decode(response.data(), response.size(), m2));
    ASSERT_NE(m2.Get(TlvType::PublicKey), nullptr);
    ASSERT_NE(m2.Get(TlvType::EncryptedData), nullptr);

    const Bytes serverPub = *m2.Get(TlvType::PublicKey);
    const Bytes shared = AirPlay2::Crypto::X25519Shared(clientPriv, serverPub);
    const Bytes key = AirPlay2::Crypto::HkdfSha512(shared, "Pair-Verify-Encrypt-Salt", "Pair-Verify-Encrypt-Info");

    const Bytes& enc = *m2.Get(TlvType::EncryptedData);
    ASSERT_GT(enc.size(), 16u);
    Bytes plain(enc.size() - 16);
    uint8_t nonce[12];
    AirPlay2::Crypto::MakeLabelNonce("PV-Msg02", nonce);
    ASSERT_TRUE(AirPlay2::Crypto::ChaChaDecrypt(key.data(), nonce, nullptr, 0, enc.data(), plain.size(), enc.data() + plain.size(), plain.data()));

    Tlv8 sub;
    ASSERT_TRUE(Tlv8::Decode(plain.data(), plain.size(), sub));
    ASSERT_NE(sub.Get(TlvType::Identifier), nullptr);
    EXPECT_EQ(*sub.Get(TlvType::Identifier), FromString(deviceId));
    ASSERT_NE(sub.Get(TlvType::Signature), nullptr);

    Bytes info = serverPub;
    const Bytes id = FromString(deviceId);
    info.insert(info.end(), id.begin(), id.end());
    info.insert(info.end(), clientPub.begin(), clientPub.end());
    EXPECT_TRUE(AirPlay2::Crypto::Ed25519Key::Verify(identity.PublicKey(), info, *sub.Get(TlvType::Signature)));

    // M3
    const auto controllerKey = AirPlay2::Crypto::Ed25519Key::Generate();
    Bytes info3 = clientPub;
    const Bytes controllerId = FromString("controller");
    info3.insert(info3.end(), controllerId.begin(), controllerId.end());
    info3.insert(info3.end(), serverPub.begin(), serverPub.end());

    Tlv8 sub3;
    sub3.Add(TlvType::Identifier, controllerId);
    sub3.Add(TlvType::Signature, controllerKey.Sign(info3));
    const auto plain3 = sub3.Encode();

    Bytes enc3(plain3.size() + 16);
    AirPlay2::Crypto::MakeLabelNonce("PV-Msg03", nonce);
    ASSERT_TRUE(AirPlay2::Crypto::ChaChaEncrypt(key.data(), nonce, nullptr, 0, plain3.data(), plain3.size(), enc3.data(), enc3.data() + plain3.size()));

    Tlv8 m3;
    m3.Add(TlvType::State, 3);
    m3.Add(TlvType::EncryptedData, enc3);
    data = m3.Encode();
    ASSERT_TRUE(pairing.HandlePairVerify(data.data(), data.size(), response));

    Tlv8 m4;
    ASSERT_TRUE(Tlv8::Decode(response.data(), response.size(), m4));
    uint8_t state = 0;
    ASSERT_TRUE(m4.GetByte(TlvType::State, state));
    EXPECT_EQ(state, 4);
    EXPECT_EQ(m4.Get(TlvType::Error), nullptr);

    // pair-verify doesn't enable the encryption, the transient pair-setup follows on the plain connection
    Bytes secret;
    EXPECT_FALSE(pairing.TakeEncryptionSecret(secret));

    const Bytes setupKey = RunPairSetupM1ToM4(pairing, 0x10);
    ASSERT_FALSE(setupKey.empty());
    ASSERT_TRUE(pairing.TakeEncryptionSecret(secret));
    EXPECT_EQ(secret, setupKey);
}

TEST(AirPlay2, FullPairSetup)
{
    const auto identity = AirPlay2::Crypto::Ed25519Key::Generate();
    const string deviceId = "AA:BB:CC:DD:EE:FF";
    Pairing pairing(identity, deviceId);

    // M1 without the transient flag
    const Bytes setupKey = RunPairSetupM1ToM4(pairing, 0);
    ASSERT_FALSE(setupKey.empty());

    // M5 is sent on the plain connection
    Bytes secret;
    EXPECT_FALSE(pairing.TakeEncryptionSecret(secret));

    const Bytes key = AirPlay2::Crypto::HkdfSha512(setupKey, "Pair-Setup-Encrypt-Salt", "Pair-Setup-Encrypt-Info");
    const auto controllerKey = AirPlay2::Crypto::Ed25519Key::Generate();
    const Bytes controllerId = FromString("controller");

    auto makeM5 = [&](const Bytes& signedKey)
    {
        Bytes info = AirPlay2::Crypto::HkdfSha512(setupKey, "Pair-Setup-Controller-Sign-Salt", "Pair-Setup-Controller-Sign-Info");
        info.insert(info.end(), controllerId.begin(), controllerId.end());
        info.insert(info.end(), signedKey.begin(), signedKey.end());

        Tlv8 sub;
        sub.Add(TlvType::Identifier, controllerId);
        sub.Add(TlvType::PublicKey, controllerKey.PublicKey());
        sub.Add(TlvType::Signature, controllerKey.Sign(info));
        const auto plain = sub.Encode();

        Bytes enc(plain.size() + 16);
        uint8_t nonce[12];
        AirPlay2::Crypto::MakeLabelNonce("PS-Msg05", nonce);
        EXPECT_TRUE(AirPlay2::Crypto::ChaChaEncrypt(key.data(), nonce, nullptr, 0, plain.data(), plain.size(), enc.data(), enc.data() + plain.size()));

        Tlv8 m5;
        m5.Add(TlvType::State, 5);
        m5.Add(TlvType::EncryptedData, enc);
        return m5.Encode();
    };
    auto data = makeM5(controllerKey.PublicKey());

    Bytes response;
    ASSERT_TRUE(pairing.HandlePairSetup(data.data(), data.size(), response));

    Tlv8 m6;
    ASSERT_TRUE(Tlv8::Decode(response.data(), response.size(), m6));
    uint8_t state = 0;
    ASSERT_TRUE(m6.GetByte(TlvType::State, state));
    EXPECT_EQ(state, 6);
    EXPECT_EQ(m6.Get(TlvType::Error), nullptr);
    ASSERT_NE(m6.Get(TlvType::EncryptedData), nullptr);

    const Bytes& enc = *m6.Get(TlvType::EncryptedData);
    ASSERT_GT(enc.size(), 16u);
    Bytes plain(enc.size() - 16);
    uint8_t nonce[12];
    AirPlay2::Crypto::MakeLabelNonce("PS-Msg06", nonce);
    ASSERT_TRUE(AirPlay2::Crypto::ChaChaDecrypt(key.data(), nonce, nullptr, 0, enc.data(), plain.size(), enc.data() + plain.size(), plain.data()));

    Tlv8 sub;
    ASSERT_TRUE(Tlv8::Decode(plain.data(), plain.size(), sub));
    ASSERT_NE(sub.Get(TlvType::Identifier), nullptr);
    EXPECT_EQ(*sub.Get(TlvType::Identifier), FromString(deviceId));
    ASSERT_NE(sub.Get(TlvType::PublicKey), nullptr);
    EXPECT_EQ(*sub.Get(TlvType::PublicKey), identity.PublicKey());
    ASSERT_NE(sub.Get(TlvType::Signature), nullptr);

    Bytes info = AirPlay2::Crypto::HkdfSha512(setupKey, "Pair-Setup-Accessory-Sign-Salt", "Pair-Setup-Accessory-Sign-Info");
    const Bytes id = FromString(deviceId);
    info.insert(info.end(), id.begin(), id.end());
    info.insert(info.end(), identity.PublicKey().begin(), identity.PublicKey().end());
    EXPECT_TRUE(AirPlay2::Crypto::Ed25519Key::Verify(identity.PublicKey(), info, *sub.Get(TlvType::Signature)));

    // the full pair-setup doesn't enable the encryption
    EXPECT_FALSE(pairing.TakeEncryptionSecret(secret));

    // an invalid controller signature is rejected
    Pairing pairing2(identity, deviceId);
    const Bytes setupKey2 = RunPairSetupM1ToM4(pairing2, 0);
    ASSERT_FALSE(setupKey2.empty());
    data = makeM5(AirPlay2::Crypto::Ed25519Key::Generate().PublicKey()); // wrong session key and signed key
    ASSERT_TRUE(pairing2.HandlePairSetup(data.data(), data.size(), response));
    Tlv8 m6b;
    ASSERT_TRUE(Tlv8::Decode(response.data(), response.size(), m6b));
    uint8_t error = 0;
    EXPECT_TRUE(m6b.GetByte(TlvType::Error, error));
    EXPECT_EQ(error, static_cast<uint8_t>(TlvError::Authentication));
}

TEST(AirPlay2, FairPlaySetup)
{
    // first message: "FPLY", version 3, type 1, seq 1, mode at offset 14
    Bytes setup1{ 'F', 'P', 'L', 'Y', 3, 1, 1, 0, 0, 0, 0, 4, 2, 0, 2, 0 };
    Bytes response;
    ASSERT_TRUE(HandleFairPlaySetup(setup1.data(), setup1.size(), response));
    ASSERT_EQ(response.size(), 142u);
    EXPECT_EQ(memcmp(response.data(), "FPLY", 4), 0);
    EXPECT_EQ(response[13], 2); // the reply for mode 2

    setup1[14] = 4;
    EXPECT_FALSE(HandleFairPlaySetup(setup1.data(), setup1.size(), response));

    // second message: seq 3, the reply ends with the last 20 bytes of the request
    Bytes setup2(164);
    memcpy(setup2.data(), "FPLY", 4);
    setup2[4] = 3;
    setup2[5] = 1;
    setup2[6] = 3;

    for (size_t i = 0; i < 20; ++i)
    {
        setup2[144 + i] = static_cast<uint8_t>(i + 1);
    }
    ASSERT_TRUE(HandleFairPlaySetup(setup2.data(), setup2.size(), response));
    ASSERT_EQ(response.size(), 32u);
    EXPECT_EQ(memcmp(response.data(), "FPLY", 4), 0);
    EXPECT_TRUE(equal(response.begin() + 12, response.end(), setup2.begin() + 144));

    // garbage
    const Bytes garbage{ 1, 2, 3 };
    EXPECT_FALSE(HandleFairPlaySetup(garbage.data(), garbage.size(), response));
}

TEST(AirPlay2, PtpMessageAndOffset)
{
    // Sync (two-step) followed by Follow_Up
    uint8_t sync[44]{};
    sync[0] = 0x00;     // Sync
    sync[1] = 0x02;     // version
    sync[6] = 0x02;     // flags: two-step
    for (int i = 0; i < 8; ++i)
    {
        sync[20 + i] = static_cast<uint8_t>(0x10 + i);
    }
    sync[30] = 0x12;
    sync[31] = 0x34;

    PtpMessage msg;
    ASSERT_TRUE(PtpMessage::Parse(sync, sizeof(sync), msg));
    EXPECT_EQ(msg.type, 0);
    EXPECT_TRUE(msg.twoStep);
    EXPECT_EQ(msg.sequenceId, 0x1234);
    EXPECT_EQ(msg.clockId, 0x1011121314151617ULL);

    uint8_t followUp[44];
    memcpy(followUp, sync, sizeof(followUp));
    followUp[0] = 0x08;     // Follow_Up
    followUp[6] = 0;
    // precise origin timestamp: 100 s + 500 ns
    followUp[39] = 100;
    followUp[43] = 0xf4;
    followUp[42] = 0x01;

    PtpMessage fu;
    ASSERT_TRUE(PtpMessage::Parse(followUp, sizeof(followUp), fu));
    EXPECT_EQ(fu.type, 8);
    EXPECT_EQ(fu.originNs, 100'000'000'500LL);

    PtpClock clock;
    const int64_t local = LocalTimeNs();
    clock.OnMessage(msg, local);
    clock.OnMessage(fu, local);

    int64_t offset = 0;
    ASSERT_TRUE(clock.GetOffset(msg.clockId, offset));
    EXPECT_EQ(offset, 100'000'000'500LL - local);
    ASSERT_TRUE(clock.GetOffset(0, offset));

    int64_t converted = 0;
    ASSERT_TRUE(clock.NetworkToLocal(msg.clockId, 100'000'000'500LL + 1000, converted));
    EXPECT_EQ(converted, local + 1000);

}

TEST(AirPlay2, DecryptAudioPacket)
{
    const Bytes key = AirPlay2::Crypto::RandomBytes(32);
    const Bytes payload = AirPlay2::Crypto::RandomBytes(100);

    // [4 seq][4 ts][4 ssrc][cipher][16 tag][8 nonce]
    Bytes packet(12 + payload.size() + 16 + 8);
    packet[0] = 0x80;
    packet[1] = 0x00;
    packet[2] = 0x00;
    packet[3] = 0x05;
    packet[4] = 0x00; packet[5] = 0x01; packet[6] = 0x02; packet[7] = 0x03;    // ts
    packet[8] = 0x16; packet[9] = 0x00; packet[10] = 0x00; packet[11] = 0x00;  // ssrc (AAC 44.1k)

    uint8_t nonce8[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    uint8_t nonce12[12]{};
    memcpy(nonce12 + 4, nonce8, 8);

    ASSERT_TRUE(AirPlay2::Crypto::ChaChaEncrypt(key.data(), nonce12, packet.data() + 4, 8, payload.data(), payload.size(),
        packet.data() + 12, packet.data() + 12 + payload.size()));
    memcpy(packet.data() + packet.size() - 8, nonce8, 8);

    AudioFrame frame;
    ASSERT_TRUE(DecryptAudioPacket(packet.data(), packet.size(), key, frame));
    EXPECT_EQ(frame.timestamp, 0x00010203u);
    EXPECT_EQ(frame.ssrc, 0x16000000u);
    EXPECT_EQ(frame.seq, 0x5u);
    EXPECT_EQ(frame.payload, payload);

    AudioFormat format;
    ASSERT_TRUE(AudioFormatFromSsrc(frame.ssrc, format));
    EXPECT_EQ(format.codec, AudioCodec::AAC);
    EXPECT_EQ(format.sampleRate, 44100);

    packet[20] ^= 1;
    EXPECT_FALSE(DecryptAudioPacket(packet.data(), packet.size(), key, frame));
}

TEST(AirPlay2, AudioFormats)
{
    AudioFormat format;

    ASSERT_TRUE(AudioFormatFromAirPlayFormat(0x40000, format));
    EXPECT_EQ(format.codec, AudioCodec::ALAC);
    EXPECT_EQ(format.sampleRate, 44100);
    EXPECT_EQ(format.bitDepth, 16);

    ASSERT_TRUE(AudioFormatFromAirPlayFormat(0x200000, format));
    EXPECT_EQ(format.codec, AudioCodec::ALAC);
    EXPECT_EQ(format.sampleRate, 48000);
    EXPECT_EQ(format.bitDepth, 24);

    ASSERT_TRUE(AudioFormatFromAirPlayFormat(0x800000, format));
    EXPECT_EQ(format.codec, AudioCodec::AAC);
    EXPECT_EQ(format.sampleRate, 48000);

    EXPECT_FALSE(AudioFormatFromAirPlayFormat(0x1000000000ULL, format));
}

TEST(AirPlay2, ConnectionInfo)
{
    if (!Ap2Decoder::IsAvailable())
    {
        GTEST_SKIP() << "no AirPlay 2 decoder";
    }
    auto config = MakeShared<ValueCollection>();

    Ap2SessionParams params;
    params.type = StreamType::Buffered;
    params.sharedKey = AirPlay2::Crypto::RandomBytes(32);
    params.clientID = "127.0.0.1";
    ASSERT_TRUE(AudioFormatFromAirPlayFormat(0x40000, params.format));

    Ap2AudioSession session(config, params, nullptr);
    const IAudioSession& audioSession = session;

    string info = audioSession.GetConnectionInfo();
    EXPECT_EQ(info.rfind("AirPlay 2 | buffered (TCP) | ALAC 44100 Hz, 16-bit, 2 ch", 0), 0u) << info;
    EXPECT_NE(info.find("ChaCha20-Poly1305"), string::npos) << info;
    EXPECT_NE(info.find("no anchor yet"), string::npos) << info;

    // anchor without network time: local timing
    session.SetRateAnchor(0., 1000u, nullopt, 0);
    info = audioSession.GetConnectionInfo();
    EXPECT_NE(info.find("local timing"), string::npos) << info;

    session.Stop();
}

TEST(AirPlay2, DecoderAvailability)
{
    AudioFormat format;
    ASSERT_TRUE(AudioFormatFromAirPlayFormat(0x400000, format));

    auto decoder = Ap2Decoder::Create(format);

    if (Ap2Decoder::IsAvailable())
    {
        ASSERT_NE(decoder, nullptr);

        ASSERT_TRUE(AudioFormatFromAirPlayFormat(0x40000, format));
        EXPECT_NE(Ap2Decoder::Create(format), nullptr);
        ASSERT_TRUE(AudioFormatFromAirPlayFormat(0x200000, format));
        EXPECT_NE(Ap2Decoder::Create(format), nullptr);
    }
    else
    {
        EXPECT_EQ(decoder, nullptr);
    }
}

TEST(AirPlay2, DecodeUncompressedAlac)
{
    AudioFormat format;
    ASSERT_TRUE(AudioFormatFromSsrc(0x0000FACE, format));

    auto decoder = Ap2Decoder::Create(format);

    if (!Ap2Decoder::IsAvailable())
    {
        EXPECT_EQ(decoder, nullptr);
        return;
    }
    ASSERT_NE(decoder, nullptr);

    // ALAC frame in "escape" (uncompressed) mode: CPE element, 352 stereo 16 bit samples
    constexpr int frames = 352;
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

    for (int i = 0; i < frames; ++i)
    {
        put(static_cast<uint16_t>(i * 10), 16);
        put(static_cast<uint16_t>(-i * 10), 16);
    }
    put(7, 3);      // end element

    Bytes packet((bits.size() + 7) / 8, 0);

    for (size_t i = 0; i < bits.size(); ++i)
    {
        if (bits[i])
        {
            packet[i / 8] |= static_cast<uint8_t>(0x80 >> (i % 8));
        }
    }
    // float samples at the stream's rate, the 16 bit values are exact
    vector<float> pcm;
    ASSERT_TRUE(decoder->Decode(packet.data(), packet.size(), pcm));
    ASSERT_EQ(pcm.size(), static_cast<size_t>(frames * Ap2Decoder::OutputChannels));
    EXPECT_EQ(decoder->Format().sampleRate, 44100);

    for (int i = 0; i < frames; ++i)
    {
        EXPECT_EQ(pcm[i * 2], static_cast<float>(static_cast<int16_t>(i * 10)) / 32768.f);
        EXPECT_EQ(pcm[i * 2 + 1], static_cast<float>(static_cast<int16_t>(-i * 10)) / 32768.f);
    }
}

TEST(AirPlay2, ServiceInfoAndTxt)
{
    auto config = MakeShared<ValueCollection>();

    auto hwaddr = MakeShared<BlobStream>();
    const uint8_t mac[6] = { 0x00, 0x11, 0x22, 0xaa, 0xbb, 0xcc };
    hwaddr->Write(mac, 6, nullptr);
    VariantValue::Key("HWaddress").Set(config, hwaddr);
    VariantValue::Key("APname").Set(config, string("Test"));
    VariantValue::Key("EnableAirPlay2").Set(config, true);

    Service service(config, nullptr);
    EXPECT_EQ(service.DeviceId(), "00:11:22:AA:BB:CC");
    EXPECT_EQ(service.IsEnabled(), Service::IsSupported());

    // identity is persisted
    ASSERT_TRUE(VariantValue::Key("AirPlay2Key").Has(config));
    const auto pi = VariantValue::Key("AirPlay2Pi").Get<string>(config);
    EXPECT_EQ(pi.size(), 36u);
    {
        Service service2(config, nullptr);
        const auto txt1 = service.AirPlayTxtRecords();
        const auto txt2 = service2.AirPlayTxtRecords();
        EXPECT_EQ(txt1, txt2);
    }
    const auto txt = service.AirPlayTxtRecords();
    bool hasFeatures = false;

    for (const auto& record : txt)
    {
        if (record.first == "features")
        {
            hasFeatures = true;
            EXPECT_EQ(record.second, "0x405FCA00,0x18340");
        }
        if (record.first == "pk")
        {
            EXPECT_EQ(record.second.size(), 64u);
        }
    }
    EXPECT_TRUE(hasFeatures);

    // GET /info
    auto connection = service.CreateConnection();
    Request request;
    request.method = "GET";
    request.path = "/info";
    request.remoteAddr = "192.168.1.2";
    request.localAddr = "192.168.1.3";

    Response response;
    ASSERT_TRUE(service.Handle(*connection, request, response));
    EXPECT_EQ(response.status, 200);
    EXPECT_EQ(response.contentType, "application/x-apple-binary-plist");

    Plist info;
    ASSERT_TRUE(Plist::FromBinary(response.body, info));
    EXPECT_EQ(info.Get("deviceID").AsString(), "00:11:22:AA:BB:CC");
    EXPECT_EQ(info.Get("features").AsUInt(), service.Features());
    EXPECT_EQ(info.Get("name").AsString(), "Test");
    EXPECT_EQ(info.Get("pk").AsData().size(), 32u);
    EXPECT_FALSE(connection->IsAirPlay2());

    // AirPlay 1 requests are not handled
    request.method = "ANNOUNCE";
    request.path = "rtsp://192.168.1.3/123";
    EXPECT_FALSE(service.Handle(*connection, request, response));

    // AirPlay 2 password protection is not supported
    VariantValue::Key("HasPassword").Set(config, true);
    VariantValue::Key("Password").Set(config, string("secret"));
    EXPECT_FALSE(service.IsEnabled());
}

// Manual end-to-end helper: runs a real RaopServer with AirPlay 2 enabled on port 5000+
// for AP2_SERVE_SECONDS seconds, so that external clients (e.g. a test script or an iPhone)
// can connect. Run with: SonoraPlayTest --gtest_also_run_disabled_tests --gtest_filter=*Serve*
TEST(AirPlay2, DISABLED_ServeForManualTesting)
{
    spdlog::set_level(spdlog::level::debug);

    auto config = MakeShared<ValueCollection>();

    VariantValue::Key("APname").Set(config, "ShairportQt-AP2-Test"s);
    VariantValue::Key("HWaddress").Set(config, vector<uint8_t>{ 0x02, 0x11, 0x22, 0x33, 0x44, 0x55 });
    VariantValue::Key("StartFill").Set(config, 500);
    VariantValue::Key("EnableAirPlay2").Set(config, true);

    // AP2_MUTE=1: plays muted (e.g. while somebody works at the PC)
    if (getenv("AP2_MUTE"))
    {
        VariantValue::Key("Volume").Set(config, static_cast<int64_t>(-144000));
    }
    ASSERT_TRUE(Service::IsSupported());

    const char* env = getenv("AP2_SERVE_SECONDS");
    const int seconds = env ? atoi(env) : 30;

    auto server = make_unique<RaopServer>(config, MakeShared<DnsSD>(false));
    this_thread::sleep_for(chrono::seconds(seconds));
    server.reset();
}

TEST(AirPlay2, PlistRejectsExponentialExpansion)
{
    // objects 0..30: arrays referencing the next object twice, object 31: integer
    // -> 2^31 nodes if shared references were expanded without limit
    constexpr int count = 32;
    Bytes data{ 'b', 'p', 'l', 'i', 's', 't', '0', '0' };
    vector<uint8_t> offsets;

    for (int i = 0; i < count; ++i)
    {
        offsets.push_back(static_cast<uint8_t>(data.size()));

        if (i + 1 < count)
        {
            data.insert(data.end(), { 0xA2, static_cast<uint8_t>(i + 1), static_cast<uint8_t>(i + 1) });
        }
        else
        {
            data.insert(data.end(), { 0x10, 0x01 });
        }
    }
    const uint8_t offsetTable = static_cast<uint8_t>(data.size());
    data.insert(data.end(), offsets.begin(), offsets.end());

    Bytes trailer(32, 0);
    trailer[6] = 1;                     // offset size
    trailer[7] = 1;                     // ref size
    trailer[15] = count;                // number of objects
    trailer[23] = 0;                    // top object
    trailer[31] = offsetTable;          // offset table offset
    data.insert(data.end(), trailer.begin(), trailer.end());

    const auto start = chrono::steady_clock::now();
    Plist result;
    EXPECT_FALSE(Plist::FromBinary(data.data(), data.size(), result));
    EXPECT_LT(chrono::steady_clock::now() - start, chrono::seconds(1));
}

TEST(AirPlay2, SetupRejectsInvalidSampleRate)
{
    auto config = MakeShared<ValueCollection>();
    VariantValue::Key("HWaddress").Set(config, vector<uint8_t>{ 0x02, 0x11, 0x22, 0x33, 0x44, 0x55 });
    VariantValue::Key("APname").Set(config, "Test"s);

    Service service(config, nullptr);
    auto connection = service.CreateConnection();

    auto stream = Plist::Dict();
    stream.Set("type", Plist::Integer(96));
    stream.Set("ct", Plist::Integer(2));
    stream.Set("sr", Plist::Integer(0));
    stream.Set("spf", Plist::Integer(352));
    stream.Set("shk", Plist::Data(Bytes(32, 7)));

    auto streams = Plist::Array();
    streams.Append(move(stream));

    auto setup = Plist::Dict();
    setup.Set("streams", move(streams));

    const Bytes body = setup.ToBinary();

    Request request;
    request.method = "SETUP";
    request.path = "rtsp://127.0.0.1/1";
    request.headers["content-type"] = "application/x-apple-binary-plist";
    request.body.assign(body.begin(), body.end());
    request.remoteAddr = "127.0.0.1";
    request.localAddr = "127.0.0.1";

    ASSERT_TRUE(service.IsAirPlay2Request(*connection, request));

    Response response;
    service.Handle(*connection, request, response);
    EXPECT_EQ(response.status, 501);
}

TEST(AirPlay2, PlistDictionaries)
{
    // a dictionary with many keys
    constexpr int count = 3000;
    auto dict = Plist::Dict();

    for (int i = 0; i < count; ++i)
    {
        dict.Set("key" + to_string(i), Plist::Integer(i));
    }
    const auto binary = dict.ToBinary();

    Plist parsed;
    ASSERT_TRUE(Plist::FromBinary(binary.data(), binary.size(), parsed));
    ASSERT_TRUE(parsed.IsDict());
    EXPECT_EQ(parsed.Size(), static_cast<size_t>(count));
    EXPECT_EQ(parsed.Get("key0").AsInt(), 0);
    EXPECT_EQ(parsed.Get("key" + to_string(count - 1)).AsInt(), count - 1);

    // duplicate keys: the first one wins
    // object 0: dict { 1: 2, 1: 3 }, object 1: "a", object 2: 1, object 3: 2
    Bytes data{ 'b', 'p', 'l', 'i', 's', 't', '0', '0' };
    data.insert(data.end(), { 0xD2, 1, 1, 2, 3 });      // offset 8
    data.insert(data.end(), { 0x51, 'a' });             // offset 13
    data.insert(data.end(), { 0x10, 1 });               // offset 15
    data.insert(data.end(), { 0x10, 2 });               // offset 17
    data.insert(data.end(), { 8, 13, 15, 17 });         // offset table at 19

    Bytes trailer(32, 0);
    trailer[6] = 1;                     // offset size
    trailer[7] = 1;                     // ref size
    trailer[15] = 4;                    // number of objects
    trailer[23] = 0;                    // top object
    trailer[31] = 19;                   // offset table offset
    data.insert(data.end(), trailer.begin(), trailer.end());

    ASSERT_TRUE(Plist::FromBinary(data.data(), data.size(), parsed));
    ASSERT_TRUE(parsed.IsDict());
    EXPECT_EQ(parsed.Get("a").AsInt(), 1);

    // a key which isn't a string
    data[9] = 2;
    EXPECT_FALSE(Plist::FromBinary(data.data(), data.size(), parsed));
}

TEST(AirPlay2, SecureChannelFailureIsFinal)
{
    const Bytes secret = AirPlay2::Crypto::RandomBytes(32);
    auto controller = SecureChannel::ForControl(secret, false);
    auto accessory = SecureChannel::ForControl(secret, true);

    const string message = "GET /info RTSP/1.0\r\nCSeq: 1\r\n\r\n";
    string first;
    string second;
    controller.Encrypt(reinterpret_cast<const uint8_t*>(message.data()), message.size(), first);
    controller.Encrypt(reinterpret_cast<const uint8_t*>(message.data()), message.size(), second);

    // the first frame has been tampered with
    first[4] ^= 1;
    string plain;
    EXPECT_FALSE(accessory.Decrypt(reinterpret_cast<const uint8_t*>(first.data()), first.size(), plain));

    // the channel can't be used anymore, not even with a valid frame
    EXPECT_FALSE(accessory.Decrypt(reinterpret_cast<const uint8_t*>(second.data()), second.size(), plain));
    EXPECT_TRUE(plain.empty());

    // a frame which is longer than allowed
    auto accessory2 = SecureChannel::ForControl(secret, true);
    const uint8_t tooLong[2] = { 0xff, 0xff };
    EXPECT_FALSE(accessory2.Decrypt(tooLong, sizeof(tooLong), plain));
    EXPECT_FALSE(accessory2.Decrypt(reinterpret_cast<const uint8_t*>(second.data()), second.size(), plain));
}

TEST(AirPlay2, SrpRejectsInvalidValues)
{
    SrpServer server("Pair-Setup", "3939");
    SrpClient client("Pair-Setup", "3939");

    Bytes M1;
    ASSERT_TRUE(client.ProcessChallenge(server.Salt(), server.PublicKey(), M1));

    Bytes proof;
    // A = 0 (would make the session key predictable)
    EXPECT_FALSE(server.VerifyClient(Bytes(384, 0), M1, proof));
    EXPECT_FALSE(server.VerifyClient(Bytes{}, M1, proof));

    // A larger than the group
    Bytes large(385, 0);
    large[0] = 1;
    EXPECT_FALSE(server.VerifyClient(large, M1, proof));

    // proof with a wrong length
    EXPECT_FALSE(server.VerifyClient(client.PublicKey(), Bytes(M1.begin(), M1.end() - 1), proof));

    // the valid values are still accepted
    EXPECT_TRUE(server.VerifyClient(client.PublicKey(), M1, proof));
    EXPECT_TRUE(client.VerifyServer(proof));
}

TEST(AirPlay2, PairVerifyRejectsLowOrderKey)
{
    Pairing pairing(AirPlay2::Crypto::Ed25519Key::Generate(), "AA:BB:CC:DD:EE:FF");

    // the all-zero X25519 public key results in an all-zero shared secret
    Tlv8 m1;
    m1.Add(TlvType::State, 1);
    m1.Add(TlvType::PublicKey, Bytes(32, 0));
    auto data = m1.Encode();

    Bytes response;
    bool ok = false;
    EXPECT_NO_THROW(ok = pairing.HandlePairVerify(data.data(), data.size(), response));
    ASSERT_TRUE(ok);

    Tlv8 m2;
    ASSERT_TRUE(Tlv8::Decode(response.data(), response.size(), m2));
    uint8_t error = 0;
    EXPECT_TRUE(m2.GetByte(TlvType::Error, error));
    EXPECT_EQ(error, static_cast<uint8_t>(TlvError::Authentication));
    EXPECT_EQ(m2.Get(TlvType::EncryptedData), nullptr);

    // M3 without a successful M1
    Tlv8 m3;
    m3.Add(TlvType::State, 3);
    m3.Add(TlvType::EncryptedData, Bytes(64, 1));
    data = m3.Encode();
    ASSERT_TRUE(pairing.HandlePairVerify(data.data(), data.size(), response));
    Tlv8 m4;
    ASSERT_TRUE(Tlv8::Decode(response.data(), response.size(), m4));
    EXPECT_TRUE(m4.GetByte(TlvType::Error, error));
}

TEST(AirPlay2, PtpClockLimits)
{
    // timestamps which would overflow the nanosecond arithmetic
    uint8_t sync[44]{};
    sync[1] = 0x02;         // version
    sync[34] = 0xff;        // seconds (48 bit) >= 2^32

    PtpMessage msg;
    EXPECT_FALSE(PtpMessage::Parse(sync, sizeof(sync), msg));
    sync[34] = 0;
    sync[40] = 0xff;        // nanoseconds >= 10^9
    EXPECT_FALSE(PtpMessage::Parse(sync, sizeof(sync), msg));
    sync[40] = 0;
    EXPECT_TRUE(PtpMessage::Parse(sync, sizeof(sync), msg));

    // spoofed clock identities don't grow the clock table: the oldest clocks are dropped
    // (received "in the future", so real PTP messages on the network can't interfere)
    PtpClock clock;
    const int64_t local = LocalTimeNs() + 1'000'000'000'000LL;
    constexpr uint64_t clocks = 1000;

    for (uint64_t id = 1; id <= clocks; ++id)
    {
        PtpMessage m;
        m.type = 0;
        m.twoStep = false;
        m.clockId = id;
        m.originNs = static_cast<int64_t>(id) * 1000;
        clock.OnMessage(m, local + static_cast<int64_t>(id));
    }
    const auto expectedOffset = [local](uint64_t id) { return static_cast<int64_t>(id) * 1000 - (local + static_cast<int64_t>(id)); };

    int64_t offset = 0;
    ASSERT_TRUE(clock.GetOffset(clocks - 5, offset));
    EXPECT_EQ(offset, expectedOffset(clocks - 5));

    // clock 1 is gone: the most recently updated clock is used instead
    ASSERT_TRUE(clock.GetOffset(1, offset));
    EXPECT_EQ(offset, expectedOffset(clocks));

    // a Follow_Up doesn't create a clock
    PtpMessage followUp;
    followUp.type = 8;
    followUp.clockId = 0x123456789ULL;
    followUp.originNs = 5;
    clock.OnMessage(followUp, local + 2 * static_cast<int64_t>(clocks));
    ASSERT_TRUE(clock.GetOffset(followUp.clockId, offset));
    EXPECT_EQ(offset, expectedOffset(clocks));
}

TEST(AirPlay2, FlushTrackerLimitsDeferredFlushes)
{
    FlushTracker flush;
    constexpr uint32_t count = 100;

    for (uint32_t i = 0; i < count; ++i)
    {
        flush.Deferred(1000 + i * 10, 1000 + i * 10 + 5);
    }
    const uint32_t firstKept = count - static_cast<uint32_t>(FlushTracker::MaxDeferred);

    EXPECT_FALSE(flush.IsFlushed(1000));
    EXPECT_FALSE(flush.IsFlushed(1000 + (firstKept - 1) * 10));
    EXPECT_TRUE(flush.IsFlushed(1000 + firstKept * 10));
    EXPECT_TRUE(flush.IsFlushed(1000 + (count - 1) * 10));
}

TEST(AirPlay2, PeerAddressCheck)
{
    sockpp::tcp_acceptor acceptor;
    ASSERT_TRUE(acceptor.open(sockpp::inet_address("127.0.0.1", 0)));
    const auto port = sockpp::inet_address(acceptor.address()).port();

    sockpp::tcp_connector client;
    ASSERT_TRUE(client.connect(sockpp::inet_address("127.0.0.1", port)));
    EXPECT_TRUE(WaitReadable(acceptor, 2000));

    auto accepted = acceptor.accept();
    ASSERT_TRUE(accepted.is_open());

    EXPECT_TRUE(IsPeerAddress(accepted, "127.0.0.1"));
    EXPECT_TRUE(IsPeerAddress(accepted, "::ffff:127.0.0.1"));
    EXPECT_FALSE(IsPeerAddress(accepted, "192.168.1.2"));

    // only IPv4 addresses are compared
    EXPECT_TRUE(IsPeerAddress(accepted, "fe80::1"));
    EXPECT_TRUE(IsPeerAddress(accepted, ""));

    EXPECT_FALSE(WaitReadable(accepted, 0));
    const char ping = 'x';
    ASSERT_EQ(client.write_n(&ping, 1), 1);
    EXPECT_TRUE(WaitReadable(accepted, 2000));
}

TEST(AirPlay2, BufferedAudioMemoryIsLimited)
{
    if (!Ap2Decoder::IsAvailable())
    {
        GTEST_SKIP() << "no AirPlay 2 decoder";
    }
    auto config = MakeShared<ValueCollection>();

    Ap2SessionParams params;
    params.type = StreamType::Buffered;
    params.sharedKey = AirPlay2::Crypto::RandomBytes(32);
    params.clientID = "127.0.0.1";
    ASSERT_TRUE(AudioFormatFromAirPlayFormat(0x400000, params.format));

    Ap2AudioSession session(config, params, nullptr);

    // without an anchor nothing is played: a sender which ignores the buffer size is throttled
    constexpr size_t payloadSize = 60000;
    constexpr uint32_t packets = 1000;  // ~60 MB
    atomic<uint32_t> fed{ 0 };

    thread sender([&]()
        {
            for (uint32_t seq = 0; seq < packets; ++seq)
            {
                const auto packet = MakeAudioPacket(params.sharedKey, seq, seq * 1024, 0x16000000, payloadSize);

                if (!session.OnPacket(packet.data(), packet.size()))
                {
                    break;
                }
                ++fed;
            }
        });

    for (int i = 0; i < 1000 && session.GetBufferedBytes() + payloadSize <= Ap2AudioSession::MaxBufferedBytes; ++i)
    {
        this_thread::sleep_for(10ms);
    }
    this_thread::sleep_for(200ms);

    const size_t buffered = session.GetBufferedBytes();
    EXPECT_LE(buffered, static_cast<size_t>(Ap2AudioSession::MaxBufferedBytes));
    EXPECT_GT(buffered + payloadSize, static_cast<size_t>(Ap2AudioSession::MaxBufferedBytes));
    EXPECT_EQ(session.GetQueuedFrames() * payloadSize, buffered);
    EXPECT_LT(fed.load(), packets);

    // stopping the session releases the sender
    session.Stop();
    sender.join();
}

TEST(AirPlay2, PasswordProtectionRefusesAirPlay2Requests)
{
    auto config = MakeShared<ValueCollection>();
    VariantValue::Key("HWaddress").Set(config, vector<uint8_t>{ 0x02, 0x11, 0x22, 0x33, 0x44, 0x55 });
    VariantValue::Key("APname").Set(config, "Test"s);
    VariantValue::Key("EnableAirPlay2").Set(config, true);
    VariantValue::Key("HasPassword").Set(config, true);
    VariantValue::Key("Password").Set(config, string("secret"));

    Service service(config, nullptr);
    EXPECT_FALSE(service.IsEnabled());

    // a sender may send AirPlay 2 requests without looking at the advertisement
    auto connection = service.CreateConnection();

    Tlv8 m1;
    m1.Add(TlvType::Method, 0);
    m1.Add(TlvType::State, 1);
    m1.Add(TlvType::Flags, 0x10);
    const auto pairSetup = m1.Encode();

    Request request;
    request.method = "POST";
    request.path = "/pair-setup";
    request.body.assign(pairSetup.begin(), pairSetup.end());
    request.remoteAddr = "127.0.0.1";
    request.localAddr = "127.0.0.1";

    Response response;
    EXPECT_FALSE(service.Handle(*connection, request, response));
    EXPECT_TRUE(response.body.empty());
    EXPECT_FALSE(connection->IsAirPlay2());

    // SETUP of a stream
    auto stream = Plist::Dict();
    stream.Set("type", Plist::Integer(96));
    stream.Set("audioFormat", Plist::UInteger(0x400000));
    stream.Set("shk", Plist::Data(Bytes(32, 7)));

    auto streams = Plist::Array();
    streams.Append(move(stream));

    auto setup = Plist::Dict();
    setup.Set("streams", move(streams));
    const Bytes body = setup.ToBinary();

    Request setupRequest;
    setupRequest.method = "SETUP";
    setupRequest.path = "rtsp://127.0.0.1/1";
    setupRequest.headers["content-type"] = "application/x-apple-binary-plist";
    setupRequest.body.assign(body.begin(), body.end());
    setupRequest.remoteAddr = "127.0.0.1";
    setupRequest.localAddr = "127.0.0.1";

    Response setupResponse;
    EXPECT_FALSE(service.Handle(*connection, setupRequest, setupResponse));
    EXPECT_EQ(connection->Session(), nullptr);

    // without the password the pairing is handled
    VariantValue::Key("HasPassword").Set(config, false);
    response = {};
    EXPECT_TRUE(service.Handle(*connection, request, response));
    EXPECT_EQ(response.status, 200);
    EXPECT_FALSE(response.body.empty());
}

namespace
{
    void PutBE(uint8_t* p, uint64_t value, int bytes)
    {
        for (int i = 0; i < bytes; ++i)
        {
            p[i] = static_cast<uint8_t>(value >> (8 * (bytes - 1 - i)));
        }
    }

    // realtime timing announcement (control port, 0xD7)
    vector<uint8_t> MakeRealtimeSync(uint32_t rtpTime, uint64_t networkNs, uint32_t currentRtp, uint64_t clockId)
    {
        vector<uint8_t> packet(28, 0);
        packet[0] = 0x90;
        packet[1] = 0xD7;
        packet[3] = 0x04;
        PutBE(packet.data() + 4, rtpTime, 4);
        PutBE(packet.data() + 8, networkNs, 8);
        PutBE(packet.data() + 16, currentRtp, 4);
        PutBE(packet.data() + 20, clockId, 8);
        return packet;
    }

    string TxtValue(const TxtRecords& records, const string& key)
    {
        for (const auto& record : records)
        {
            if (record.first == key)
            {
                return record.second;
            }
        }
        return {};
    }
}

TEST(AirPlay2, OutputFormatFollowsTheStream)
{
    AudioFormat format;

    // no resampling: the output runs at the stream's rate; ALAC as integer PCM (bit-perfect), AAC as float
    ASSERT_TRUE(AudioFormatFromAirPlayFormat(0x40000, format));     // ALAC 44.1 kHz 16 bit
    PcmFormat pcm = OutputFormatFor(format);
    EXPECT_EQ(pcm.sampleRate, 44100);
    EXPECT_EQ(pcm.channels, 2);
    EXPECT_EQ(pcm.bitsPerSample, 16);
    EXPECT_FALSE(pcm.isFloat);
    EXPECT_EQ(pcm.BytesPerFrame(), 4);
    EXPECT_STREQ(DescribeSampleFormat(pcm), "16-bit");

    ASSERT_TRUE(AudioFormatFromAirPlayFormat(0x200000, format));    // ALAC 48 kHz 24 bit
    pcm = OutputFormatFor(format);
    EXPECT_EQ(pcm.sampleRate, 48000);
    EXPECT_EQ(pcm.bitsPerSample, 24);
    EXPECT_FALSE(pcm.isFloat);
    EXPECT_EQ(pcm.BytesPerFrame(), 6);
    EXPECT_STREQ(DescribeSampleFormat(pcm), "24-bit");

    ASSERT_TRUE(AudioFormatFromAirPlayFormat(0x800000, format));    // AAC 48 kHz
    pcm = OutputFormatFor(format);
    EXPECT_EQ(pcm.sampleRate, 48000);
    EXPECT_EQ(pcm.bitsPerSample, 32);
    EXPECT_TRUE(pcm.isFloat);
    EXPECT_EQ(pcm.BytesPerFrame(), 8);
    EXPECT_STREQ(DescribeSampleFormat(pcm), "32-bit float");

    ASSERT_TRUE(AudioFormatFromAirPlayFormat(0x400000, format));    // AAC 44.1 kHz
    EXPECT_EQ(OutputFormatFor(format).sampleRate, 44100);

    // a different codec or rate needs another output
    AudioFormat alac;
    ASSERT_TRUE(AudioFormatFromAirPlayFormat(0x40000, alac));
    EXPECT_NE(OutputFormatFor(alac), OutputFormatFor(format));
    EXPECT_EQ(OutputFormatFor(alac), OutputFormatFor(alac));
}

TEST(AirPlay2, ConvertToOutput)
{
    // 16 bit values survive the float processing unchanged
    const vector<float> s16 = { 0.f, 1.f / 32768.f, -1.f, 32767.f / 32768.f, -12345.f / 32768.f };
    PcmFormat format;
    format.bitsPerSample = 16;
    format.isFloat = false;

    vector<uint8_t> out = { 0xAA };     // appended
    ConvertToOutput(s16.data(), s16.size(), format, out);
    ASSERT_EQ(out.size(), 1u + s16.size() * 2);
    EXPECT_EQ(out[0], 0xAA);

    const auto le16 = [&out](size_t i) { return static_cast<int16_t>(out[1 + i * 2] | (out[2 + i * 2] << 8)); };
    EXPECT_EQ(le16(0), 0);
    EXPECT_EQ(le16(1), 1);
    EXPECT_EQ(le16(2), -32768);
    EXPECT_EQ(le16(3), 32767);
    EXPECT_EQ(le16(4), -12345);

    // clipping (and invalid values)
    const vector<float> loud = { 1.5f, -1.5f, numeric_limits<float>::quiet_NaN() };
    out.clear();
    ConvertToOutput(loud.data(), loud.size(), format, out);
    ASSERT_EQ(out.size(), 6u);
    EXPECT_EQ(static_cast<int16_t>(out[0] | (out[1] << 8)), 32767);
    EXPECT_EQ(static_cast<int16_t>(out[2] | (out[3] << 8)), -32768);
    EXPECT_EQ(static_cast<int16_t>(out[4] | (out[5] << 8)), -32768);

    // packed 24 bit, little endian
    format.bitsPerSample = 24;
    const vector<float> s24 = { static_cast<float>(0x123456) / 8388608.f, -1.f / 8388608.f, -1.f };
    out.clear();
    ConvertToOutput(s24.data(), s24.size(), format, out);
    EXPECT_EQ(out, (vector<uint8_t>{ 0x56, 0x34, 0x12, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x80 }));

    // float is copied
    format.bitsPerSample = 32;
    format.isFloat = true;
    out.clear();
    ConvertToOutput(s16.data(), s16.size(), format, out);
    ASSERT_EQ(out.size(), s16.size() * sizeof(float));
    EXPECT_EQ(memcmp(out.data(), s16.data(), out.size()), 0);

    // the round trip of the decoder's conversion is exact
    const int16_t samples[4] = { 1, -1, 32767, -32768 };
    const uint8_t* planes[1] = { reinterpret_cast<const uint8_t*>(samples) };
    vector<float> pcm;
    ASSERT_TRUE(AppendStereoFloat(planes, SampleType::S16, false, 2, 2, pcm));
    format.bitsPerSample = 16;
    format.isFloat = false;
    out.clear();
    ConvertToOutput(pcm.data(), pcm.size(), format, out);
    ASSERT_EQ(out.size(), sizeof(samples));
    EXPECT_EQ(memcmp(out.data(), samples, sizeof(samples)), 0);
}

TEST(AirPlay2, VolumeToGain)
{
    EXPECT_EQ(VolumeToGain(0), 1.f);
    EXPECT_EQ(VolumeToGain(1000), 1.f);
    EXPECT_EQ(VolumeToGain(-144000), 0.f);      // mute
    EXPECT_EQ(VolumeToGain(-200000), 0.f);
    EXPECT_NEAR(VolumeToGain(-20000), 0.1f, 1e-6f);
    EXPECT_NEAR(VolumeToGain(-6000), 0.501187f, 1e-5f);
    EXPECT_GT(VolumeToGain(-143999), 0.f);
}

TEST(AirPlay2, TimingArithmetic)
{
    EXPECT_EQ(FramesToNs(44100, 44100), NsPerSecond);
    EXPECT_EQ(FramesToNs(441, 44100), 10'000'000);
    EXPECT_EQ(FramesToNs(-48000, 48000), -NsPerSecond);
    EXPECT_EQ(FramesToNs(48000LL * 3600 * 24 * 365, 48000), NsPerSecond * 3600 * 24 * 365);   // no overflow
    EXPECT_EQ(FramesToNs(100, 0), 0);

    EXPECT_EQ(NsToFrames(NsPerSecond, 48000), 48000);
    EXPECT_EQ(NsToFrames(10'000'000, 44100), 441);
    EXPECT_EQ(NsToFrames(11'000, 44100), 0);        // 0.49 frames
    EXPECT_EQ(NsToFrames(12'000, 44100), 1);        // 0.53 frames
    EXPECT_EQ(NsToFrames(-NsPerSecond, 44100), -44100);

    // RTP timestamps wrap around
    EXPECT_EQ(RtpDiff(0x00000100u, 0xFFFFFF00u), 512);
    EXPECT_EQ(RtpDiff(0xFFFFFF00u, 0x00000100u), -512);
    EXPECT_EQ(RtpToLocalNs(1'000'000'000, 0xFFFFFF00u, 0x00000100u, 48000), 1'000'000'000 + FramesToNs(512, 48000));
    EXPECT_EQ(RtpToLocalNs(1'000'000'000, 100u, 0u, 44100), 1'000'000'000 - FramesToNs(100, 44100));
    EXPECT_EQ(RtpToLocalNs(5, 7u, 7u, 44100), 5);
}

TEST(AirPlay2, AppendStereoFloat)
{
    // interleaved 16 bit stereo
    const int16_t s16[4] = { 16384, -32768, 1, -1 };
    const uint8_t* interleaved[1] = { reinterpret_cast<const uint8_t*>(s16) };
    vector<float> out;
    ASSERT_TRUE(AppendStereoFloat(interleaved, SampleType::S16, false, 2, 2, out));
    ASSERT_EQ(out.size(), 4u);
    EXPECT_EQ(out[0], 0.5f);
    EXPECT_EQ(out[1], -1.f);
    EXPECT_EQ(out[2], 1.f / 32768.f);
    EXPECT_EQ(out[3], -1.f / 32768.f);

    // planar 32 bit with 24 bit samples (FFmpeg's ALAC output): exact, appended
    const int32_t left[2] = { 0x00000100, 0x12345600 };
    const int32_t right[2] = { -0x00000100, 0x7FFFFF00 };
    const uint8_t* planar[2] = { reinterpret_cast<const uint8_t*>(left), reinterpret_cast<const uint8_t*>(right) };
    ASSERT_TRUE(AppendStereoFloat(planar, SampleType::S32, true, 2, 2, out));
    ASSERT_EQ(out.size(), 8u);
    EXPECT_EQ(out[4], 1.f / 8388608.f);
    EXPECT_EQ(out[5], -1.f / 8388608.f);
    EXPECT_EQ(out[6], static_cast<float>(0x123456) / 8388608.f);
    EXPECT_EQ(out[7], static_cast<float>(0x7FFFFF) / 8388608.f);

    // mono is played on both channels, invalid floats are silenced
    const float mono[3] = { 0.25f, -0.5f, numeric_limits<float>::quiet_NaN() };
    const uint8_t* monoPlane[1] = { reinterpret_cast<const uint8_t*>(mono) };
    out.clear();
    ASSERT_TRUE(AppendStereoFloat(monoPlane, SampleType::Float, true, 1, 3, out));
    ASSERT_EQ(out.size(), 6u);
    EXPECT_EQ(out[0], 0.25f);
    EXPECT_EQ(out[1], 0.25f);
    EXPECT_EQ(out[2], -0.5f);
    EXPECT_EQ(out[3], -0.5f);
    EXPECT_EQ(out[4], 0.f);
    EXPECT_EQ(out[5], 0.f);

    // planar float stereo
    const float l[2] = { 0.1f, 0.2f };
    const float r[2] = { -0.1f, -0.2f };
    const uint8_t* floatPlanes[2] = { reinterpret_cast<const uint8_t*>(l), reinterpret_cast<const uint8_t*>(r) };
    out.clear();
    ASSERT_TRUE(AppendStereoFloat(floatPlanes, SampleType::Float, true, 2, 2, out));
    EXPECT_EQ(out, (vector<float>{ 0.1f, -0.1f, 0.2f, -0.2f }));

    // more than two channels have to be downmixed (FFmpeg)
    out.clear();
    EXPECT_FALSE(AppendStereoFloat(interleaved, SampleType::S16, false, 6, 1, out));
    EXPECT_TRUE(out.empty());
    EXPECT_FALSE(AppendStereoFloat(nullptr, SampleType::S16, false, 2, 1, out));
}

TEST(AirPlay2, DriftCorrectionSlipsSingleFrames)
{
    // the block gets shorter / longer by the correction, a constant signal stays unchanged
    vector<float> block(352 * 2, 0.25f);
    EXPECT_EQ(ApplyDriftCorrection(block, 2, 1), 1);
    ASSERT_EQ(block.size(), 351u * 2);

    for (const float v : block)
    {
        EXPECT_NEAR(v, 0.25f, 1e-6f);
    }
    block.assign(352 * 2, 0.25f);
    EXPECT_EQ(ApplyDriftCorrection(block, 2, -2), -2);
    ASSERT_EQ(block.size(), 354u * 2);

    for (const float v : block)
    {
        EXPECT_NEAR(v, 0.25f, 1e-6f);
    }
    // a ramp stays monotonic: no jumps
    for (const int correction : { 3, -3, 1, -1 })
    {
        vector<float> ramp(1024);

        for (size_t i = 0; i < ramp.size(); ++i)
        {
            ramp[i] = static_cast<float>(i);
        }
        EXPECT_EQ(ApplyDriftCorrection(ramp, 1, correction), correction);
        ASSERT_EQ(ramp.size(), static_cast<size_t>(1024 - correction));
        EXPECT_EQ(ramp.front(), 0.f);
        EXPECT_EQ(ramp.back(), 1023.f);

        for (size_t i = 1; i < ramp.size(); ++i)
        {
            const float step = ramp[i] - ramp[i - 1];
            EXPECT_GT(step, 0.f) << i;
            EXPECT_LE(step, 2.f) << i;
        }
    }
    // short blocks: at most one slip per 4 frames
    vector<float> tiny(4 * 2, 0.f);
    EXPECT_EQ(ApplyDriftCorrection(tiny, 2, 5), 1);
    EXPECT_EQ(tiny.size(), 3u * 2);
    tiny.assign(3 * 2, 0.f);
    EXPECT_EQ(ApplyDriftCorrection(tiny, 2, 1), 0);
    EXPECT_EQ(tiny.size(), 3u * 2);
    EXPECT_EQ(ApplyDriftCorrection(tiny, 2, 0), 0);
}

TEST(AirPlay2, DriftController)
{
    DriftController drift(48000);
    EXPECT_FALSE(drift.HasEstimate());
    EXPECT_EQ(drift.TakeCorrection(1024), 0);

    int64_t now = 0;

    // the measurements scatter by +- half a period of the output (a -4 .. +4 ms sawtooth):
    // the middle of the range is the real error
    const auto feed = [&drift, &now](int64_t errorNs, int64_t durationNs)
        {
            for (int64_t t = 0; t < durationNs; t += 2'000'000, now += 2'000'000)
            {
                drift.AddMeasurement(now, errorNs + (t / 2'000'000 % 5 - 2) * 2'000'000);
            }
        };

    // 0.1 ms: nothing to correct
    feed(100'000, 1'000'000'000);
    ASSERT_TRUE(drift.HasEstimate());
    EXPECT_NEAR(static_cast<double>(drift.ErrorNs()), 100'000., 1'000.);
    EXPECT_EQ(drift.TakeCorrection(1024), 0);
    EXPECT_EQ(drift.CorrectionPpm(), 0.);

    // 0.3 ms is within the hysteresis: still nothing
    feed(300'000, 2'000'000'000);
    EXPECT_NEAR(static_cast<double>(drift.ErrorNs()), 300'000., 10'000.);
    EXPECT_EQ(drift.TakeCorrection(1024), 0);

    // 2 ms late: frames are dropped, at most 0.1 % (and accounted for at once)
    drift.Reset();
    feed(2'000'000, 200'000'000);
    ASSERT_TRUE(drift.HasEstimate());
    EXPECT_NEAR(static_cast<double>(drift.ErrorNs()), 2'000'000., 1'000.);

    int dropped = 0;

    for (int i = 0; i < 100; ++i)
    {
        const int frames = drift.TakeCorrection(1024);
        EXPECT_GE(frames, 0);
        EXPECT_LE(frames, 2);
        dropped += frames;
    }
    EXPECT_GT(dropped, 30);
    EXPECT_LE(dropped, 103);
    EXPECT_NEAR(static_cast<double>(drift.ErrorNs()), 2'000'000. - dropped * 1e9 / 48000., 1'000.);
    EXPECT_GT(drift.CorrectionPpm(), 0.);

    // 3 ms early: frames are inserted
    drift.Reset();
    feed(-3'000'000, 200'000'000);
    EXPECT_EQ(drift.TakeCorrection(1024), -1);
    EXPECT_LT(drift.CorrectionPpm(), 0.);

    // far off: resynchronize
    drift.Reset();
    feed(50'000'000, 200'000'000);
    EXPECT_FALSE(drift.NeedsResync());
    feed(50'000'000, 300'000'000);
    EXPECT_TRUE(drift.NeedsResync());
    feed(0, 300'000'000);
    EXPECT_FALSE(drift.NeedsResync());
}

TEST(AirPlay2, FadeInAndConcealment)
{
    vector<float> block(256 * 2, 1.f);
    FadeIn(block.data(), 2, 256, 128);
    EXPECT_LT(block[0], 0.001f);
    EXPECT_EQ(block[0], block[1]);

    for (int i = 1; i < 128; ++i)
    {
        EXPECT_GT(block[i * 2], block[(i - 1) * 2]);
    }
    EXPECT_EQ(block[128 * 2], 1.f);
    EXPECT_EQ(block.back(), 1.f);

    // the audio before the gap continues (mirrored) and fades out, then there is silence
    const vector<float> previous = { 0.1f, -0.1f, 0.2f, -0.2f, 0.3f, -0.3f };
    vector<float> out = { 9.f, 9.f };
    ConcealGap(previous, 2, 10, 4, out);
    ASSERT_EQ(out.size(), 2u + 20u);
    EXPECT_EQ(out[0], 9.f);
    EXPECT_NEAR(out[2], 0.3f, 0.05f);
    EXPECT_NEAR(out[3], -0.3f, 0.05f);
    EXPECT_GT(fabs(out[2]), fabs(out[4]));
    EXPECT_GT(fabs(out[4]), fabs(out[6]));

    for (size_t i = 2 + 3 * 2; i < out.size(); ++i)
    {
        EXPECT_EQ(out[i], 0.f);
    }
    // nothing to continue: silence
    vector<float> silence;
    ConcealGap({}, 2, 5, 4, silence);
    EXPECT_EQ(silence, vector<float>(10, 0.f));
}

TEST(AirPlay2, SequenceGapDetector)
{
    SequenceGapDetector detector;
    EXPECT_FALSE(detector.OnPacket(100).has_value());
    EXPECT_FALSE(detector.OnPacket(101).has_value());

    auto gap = detector.OnPacket(105);
    ASSERT_TRUE(gap.has_value());
    EXPECT_EQ(gap->first, 102);
    EXPECT_EQ(gap->count, 3);

    // late and resent packets
    EXPECT_FALSE(detector.OnPacket(103).has_value());
    EXPECT_FALSE(detector.OnPacket(105).has_value());

    // the sequence number wraps around
    detector.Reset();
    EXPECT_FALSE(detector.OnPacket(65534).has_value());
    gap = detector.OnPacket(1);
    ASSERT_TRUE(gap.has_value());
    EXPECT_EQ(gap->first, 65535);
    EXPECT_EQ(gap->count, 2);

    // a jump is a new position, not a loss
    EXPECT_FALSE(detector.OnPacket(1000).has_value());
    gap = detector.OnPacket(1002);
    ASSERT_TRUE(gap.has_value());
    EXPECT_EQ(gap->first, 1001);
    EXPECT_EQ(gap->count, 1);
}

TEST(AirPlay2, RealtimeControlPackets)
{
    const auto request = BuildResendRequest(0x1234, 3);
    const array<uint8_t, 8> expected = { 0x80, 0xD5, 0x00, 0x01, 0x12, 0x34, 0x00, 0x03 };
    EXPECT_EQ(request, expected);

    auto packet = MakeRealtimeSync(100000, 5'000'000'123ULL, 100000 + 77175, 0x0102030405060708ULL);

    RealtimeSync sync;
    ASSERT_TRUE(ParseRealtimeSync(packet.data(), packet.size(), sync));
    EXPECT_EQ(sync.rtpTime, 100000u);
    EXPECT_EQ(sync.networkNs, 5'000'000'123LL);
    EXPECT_EQ(sync.currentRtp, 100000u + 77175u);
    EXPECT_EQ(sync.clockId, 0x0102030405060708ULL);

    EXPECT_FALSE(ParseRealtimeSync(packet.data(), 27, sync));
    EXPECT_FALSE(ParseRealtimeSync(nullptr, 28, sync));

    packet[1] = 0xD6;
    EXPECT_FALSE(ParseRealtimeSync(packet.data(), packet.size(), sync));
    packet[1] = 0xD7;

    // network times which would overflow
    PutBE(packet.data() + 8, 1ULL << 63, 8);
    EXPECT_FALSE(ParseRealtimeSync(packet.data(), packet.size(), sync));
}

TEST(AirPlay2, PtpClockFiltersNetworkDelays)
{
    PtpClock clock;
    static constexpr uint64_t id = 0xABCDEF0123456789ULL;

    // "in the future": real PTP messages on the network can't interfere
    int64_t local = LocalTimeNs() + 1'000'000'000'000LL;
    int64_t trueOffset = 5'000'000'000LL;

    const auto sync = [&clock, &local, &trueOffset](int64_t delayNs)
        {
            PtpMessage msg;
            msg.type = 0;
            msg.twoStep = false;
            msg.clockId = id;
            msg.originNs = local + trueOffset;
            clock.OnMessage(msg, local + delayNs);
            local += 125'000'000;
        };
    const auto offset = [&clock]()
        {
            int64_t value = 0;
            EXPECT_TRUE(clock.GetOffset(id, value));
            return value;
        };

    sync(0);
    EXPECT_EQ(offset(), trueOffset);

    // delay spikes (Wi-Fi) hardly move the estimate
    for (int i = 0; i < 5; ++i)
    {
        sync(20'000'000);
    }
    EXPECT_LT(offset(), trueOffset);
    EXPECT_GE(offset(), trueOffset - 200'000);

    // a sample without delay is taken at once
    sync(0);
    EXPECT_EQ(offset(), trueOffset);

    // the sender's clock is slower by 10 ppm: followed closely
    for (int i = 0; i < 200; ++i)
    {
        trueOffset -= 1'250;    // 10 ppm of 125 ms
        sync(0);
    }
    EXPECT_NEAR(static_cast<double>(offset()), static_cast<double>(trueOffset), 50'000.);

    // the sender's clock is set back by a second: taken over after a few samples
    trueOffset -= 1'000'000'000LL;

    for (int i = 0; i < PtpClock::StepSamples - 1; ++i)
    {
        sync(0);
    }
    EXPECT_GT(offset(), trueOffset + 900'000'000LL);
    sync(0);
    EXPECT_EQ(offset(), trueOffset);
}

TEST(AirPlay2, PtpClockKeepsASilentClock)
{
    PtpClock clock;
    const int64_t now = LocalTimeNs();

    // clock 1 has been silent for a minute, clock 2 is active
    // (clock 2 "in the future": real PTP messages on the network can't be more recent)
    const int64_t future = now + 1'000'000'000'000LL;

    PtpMessage msg;
    msg.type = 0;
    msg.clockId = 0x1111;
    msg.originNs = 1'000'000'000LL;
    clock.OnMessage(msg, now - 60'000'000'000LL);

    msg.clockId = 0x2222;
    msg.originNs = 9'000'000'000LL;
    clock.OnMessage(msg, future);

    // the anchors of clock 1 keep their timeline (no jump to clock 2)
    int64_t offset = 0;
    ASSERT_TRUE(clock.GetOffset(0x1111, offset));
    EXPECT_EQ(offset, 1'000'000'000LL - (now - 60'000'000'000LL));

    // without a clock id: the active clock
    ASSERT_TRUE(clock.GetOffset(0, offset));
    EXPECT_EQ(offset, 9'000'000'000LL - future);
}

TEST(AirPlay2, SessionAnchors)
{
    if (!Ap2Decoder::IsAvailable())
    {
        GTEST_SKIP() << "no AirPlay 2 decoder";
    }
    auto config = MakeShared<ValueCollection>();

    Ap2SessionParams params;
    params.type = StreamType::Buffered;
    params.sharedKey = AirPlay2::Crypto::RandomBytes(32);
    params.clientID = "127.0.0.1";
    ASSERT_TRUE(AudioFormatFromAirPlayFormat(0x40000, params.format));

    Ap2AudioSession session(config, params, nullptr);
    EXPECT_FALSE(session.GetAnchor().has_value());
    EXPECT_EQ(session.GetSamplingFreq(), 44100u);

    int64_t error = 0;
    EXPECT_FALSE(session.GetSyncError(error));

    // SETRATEANCHORTIME (paused, so nothing is played)
    session.SetRateAnchor(0., 12345u, 7'000'000'000LL, 0x42);
    auto anchor = session.GetAnchor();
    ASSERT_TRUE(anchor.has_value());
    EXPECT_EQ(anchor->rtp, 12345u);
    ASSERT_TRUE(anchor->networkNs.has_value());
    EXPECT_EQ(anchor->networkNs.value(), 7'000'000'000LL);
    EXPECT_EQ(anchor->clockId, 0x42u);
    EXPECT_TRUE(anchor->fromSender);
    EXPECT_FALSE(anchor->localNs.has_value());      // no PTP clock

    // a rate change without a new anchor keeps it
    session.SetRateAnchor(0., nullopt, nullopt, 0);
    anchor = session.GetAnchor();
    ASSERT_TRUE(anchor.has_value());
    EXPECT_EQ(anchor->rtp, 12345u);

    // the control port of a buffered stream has no timing packets
    const auto sync = MakeRealtimeSync(1000, 1'000'000'000ULL, 1000 + 77175, 0x42);
    session.OnControlPacket(sync.data(), sync.size());
    EXPECT_EQ(session.GetAnchor()->rtp, 12345u);

    // an immediate flush (skipping) waits for the next anchor
    FlushRequest request;
    request.untilSeq = 10;
    session.FlushBuffered(request);
    EXPECT_FALSE(session.GetAnchor().has_value());

    session.Stop();
}

TEST(AirPlay2, RealtimeSessionTiming)
{
    if (!Ap2Decoder::IsAvailable())
    {
        GTEST_SKIP() << "no AirPlay 2 decoder";
    }
    auto config = MakeShared<ValueCollection>();

    Ap2SessionParams params;
    params.type = StreamType::Realtime;
    params.sharedKey = AirPlay2::Crypto::RandomBytes(32);
    params.clientID = "127.0.0.1";
    ASSERT_TRUE(AudioFormatFromAirPlayFormat(0x40000, params.format));

    Ap2AudioSession session(config, params, nullptr);
    EXPECT_NE(session.GetDataPort(), 0);
    EXPECT_NE(session.GetControlPort(), 0);
    EXPECT_FALSE(session.GetAnchor().has_value());

    // the sync packet: frame_1 (minus shairport-sync's correction) is heard at the network time
    auto sync = MakeRealtimeSync(100000, 5'000'000'000ULL, 100000 + 77175, 0x77);
    session.OnControlPacket(sync.data(), sync.size());

    auto anchor = session.GetAnchor();
    ASSERT_TRUE(anchor.has_value());
    EXPECT_EQ(anchor->rtp, 100000u - Ap2AudioSession::RealtimeLatencyFudge);
    ASSERT_TRUE(anchor->networkNs.has_value());
    EXPECT_EQ(anchor->networkNs.value(), 5'000'000'000LL);
    EXPECT_EQ(anchor->clockId, 0x77u);
    EXPECT_TRUE(anchor->fromSender);

    // the timestamps wrap around
    sync = MakeRealtimeSync(5000, 6'000'000'000ULL, 5000 + 77175, 0x77);
    session.OnControlPacket(sync.data(), sync.size());
    EXPECT_EQ(session.GetAnchor()->rtp, 5000u - Ap2AudioSession::RealtimeLatencyFudge);

    // garbage is ignored
    const uint8_t garbage[3] = { 0x80, 0xD7, 0 };
    session.OnControlPacket(garbage, sizeof(garbage));
    EXPECT_EQ(session.GetAnchor()->networkNs.value(), 6'000'000'000LL);

    const string info = session.GetConnectionInfo();
    EXPECT_EQ(info.rfind("AirPlay 2 | realtime (RTP/UDP) | ALAC 44100 Hz, 16-bit, 2 ch", 0), 0u) << info;
    EXPECT_NE(info.find("local timing"), string::npos) << info;   // no PTP clock

    session.Stop();
}

TEST(AirPlay2, GroupAndSessionAreAnnounced)
{
    auto config = MakeShared<ValueCollection>();
    VariantValue::Key("HWaddress").Set(config, vector<uint8_t>{ 0x02, 0x11, 0x22, 0x33, 0x44, 0x55 });
    VariantValue::Key("APname").Set(config, "Test"s);

    Service service(config, nullptr);
    const auto pi = VariantValue::Key("AirPlay2Pi").Get<string>(config);

    EXPECT_EQ(TxtValue(service.AirPlayTxtRecords(), "gid"), pi);
    EXPECT_EQ(TxtValue(service.AirPlayTxtRecords(), "gcgl"), "0");
    EXPECT_EQ(TxtValue(service.AirPlayTxtRecords(), "flags"), "0x4");
    EXPECT_EQ(service.StatusFlags(), 0x4u);

    const auto makeSetup = [](const Plist& setup)
        {
            const Bytes body = setup.ToBinary();

            Request request;
            request.method = "SETUP";
            request.path = "rtsp://127.0.0.1/1";
            request.headers["content-type"] = "application/x-apple-binary-plist";
            request.body.assign(body.begin(), body.end());
            request.remoteAddr = "127.0.0.1";
            request.localAddr = "127.0.0.1";
            return request;
        };

    // phase 1 SETUP of a sender which plays to a group
    constexpr const char* groupId = "F1E2D3C4-B5A6-4798-8899-AABBCCDDEEFF";
    auto setup = Plist::Dict();
    setup.Set("timingProtocol", Plist::String("PTP"));
    setup.Set("groupUUID", Plist::String(groupId));
    setup.Set("groupContainsGroupLeader", Plist::Bool(true));

    auto connection = service.CreateConnection();
    Response response;
    ASSERT_TRUE(service.Handle(*connection, makeSetup(setup), response));
    EXPECT_EQ(response.status, 200);
    EXPECT_EQ(service.GroupId(), groupId);
    EXPECT_EQ(TxtValue(service.AirPlayTxtRecords(), "gid"), groupId);
    EXPECT_EQ(TxtValue(service.AirPlayTxtRecords(), "gcgl"), "1");

    // an invalid group id is ignored
    auto other = service.CreateConnection();
    setup.Set("groupUUID", Plist::String("not a uuid; really"));
    response = {};
    ASSERT_TRUE(service.Handle(*other, makeSetup(setup), response));
    EXPECT_EQ(service.GroupId(), groupId);
    service.OnConnectionClosed(*other);
    EXPECT_EQ(service.GroupId(), groupId);

    if (Ap2Decoder::IsAvailable())
    {
        // an audio session is active
        auto stream = Plist::Dict();
        stream.Set("type", Plist::Integer(103));
        stream.Set("audioFormat", Plist::UInteger(0x40000));
        stream.Set("shk", Plist::Data(Bytes(32, 7)));
        stream.Set("spf", Plist::Integer(352));

        auto streams = Plist::Array();
        streams.Append(move(stream));

        auto streamSetup = Plist::Dict();
        streamSetup.Set("streams", move(streams));

        response = {};
        ASSERT_TRUE(service.Handle(*connection, makeSetup(streamSetup), response));
        EXPECT_EQ(response.status, 200);
        ASSERT_NE(connection->Session(), nullptr);
        EXPECT_EQ(service.StatusFlags(), 0x4u | (1u << 17));
        EXPECT_EQ(TxtValue(service.AirPlayTxtRecords(), "flags"), "0x20004");
        EXPECT_EQ(TxtValue(service.RaopTxtRecords(), "sf"), "0x20004");
    }

    // the sender leaves
    service.OnConnectionClosed(*connection);
    EXPECT_EQ(service.StatusFlags(), 0x4u);
    EXPECT_TRUE(service.GroupId().empty());
    EXPECT_EQ(TxtValue(service.AirPlayTxtRecords(), "gid"), pi);
    EXPECT_EQ(TxtValue(service.AirPlayTxtRecords(), "gcgl"), "0");
}
