#define _USE_MATH_DEFINES
#include <cmath>
#include <gtest/gtest.h>
#include "AlacDecoder.h"
#include <algorithm>
#include <random>
#include <string>
#include <vector>

#ifdef SHAIRPORT_HAS_FFMPEG
extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavutil/channel_layout.h>
#include <libavutil/frame.h>
#include <libavutil/log.h>
}
#endif

using namespace std;

namespace
{
    // the fmtp line of a standard AirPlay 1 stream
    const vector<int> AIRPLAY_FMTP = { 96, 352, 0, 16, 40, 10, 14, 2, 255, 0, 0, 44100 };
    constexpr size_t AIRPLAY_FRAME_BYTES = 352 * 4;

    // a frame starts with the 3-bit element type: 0 = mono (SCE), 1 = stereo (CPE)
    void MakeElementHeader(vector<uint8_t>& frame, uint8_t element, bool hasSize) noexcept
    {
        if (frame.size() >= 3)
        {
            frame[0] = static_cast<uint8_t>((element << 5) | (frame[0] & 0x1f));
            // has_size is the 20th bit (after element type, 4-bit tag and 12 unused bits)
            frame[2] = static_cast<uint8_t>(hasSize ? (frame[2] | 0x10) : (frame[2] & ~0x10));
        }
    }
}

TEST(AlacDecoder, CreatesForTheAirPlayFormat)
{
    EXPECT_TRUE(AlacDecoder::Create(AIRPLAY_FMTP));
    EXPECT_TRUE(AlacDecoder::Create(AIRPLAY_FMTP, AlacDecoder::Backend::Legacy));
}

TEST(AlacDecoder, RejectsUnsupportedFormats)
{
    auto fmtp = AIRPLAY_FMTP;
    fmtp[3] = 24;
    EXPECT_FALSE(AlacDecoder::Create(fmtp));

    fmtp = AIRPLAY_FMTP;
    fmtp[7] = 1;
    EXPECT_FALSE(AlacDecoder::Create(fmtp));

    fmtp = AIRPLAY_FMTP;
    fmtp[1] = 0;
    EXPECT_FALSE(AlacDecoder::Create(fmtp));

    fmtp = AIRPLAY_FMTP;
    fmtp[1] = 100000;
    EXPECT_FALSE(AlacDecoder::Create(fmtp));

    EXPECT_FALSE(AlacDecoder::Create({ 96, 352 }));
}

class AlacDecoderBackend : public ::testing::TestWithParam<AlacDecoder::Backend>
{
public:
    static void SetUpTestSuite()
    {
#ifdef SHAIRPORT_HAS_FFMPEG
        // the broken frames below would print thousands of FFmpeg errors
        av_log_set_level(AV_LOG_QUIET);
#endif
    }
};

TEST_P(AlacDecoderBackend, RejectsTooSmallOutput)
{
    auto decoder = AlacDecoder::Create(AIRPLAY_FMTP, GetParam());

    if (!decoder)
    {
        GTEST_SKIP() << "backend not available";
    }
    vector<uint8_t> in(64, 0);
    vector<uint8_t> out(16, 0xcc);

    EXPECT_EQ(0u, decoder->Decode(nullptr, 0, out.data(), out.size()));
    EXPECT_LE(decoder->Decode(in.data(), in.size(), out.data(), out.size()), out.size());
}

// frames come from the network: whatever a sender puts in, the decoder must stay inside its buffers
TEST_P(AlacDecoderBackend, SurvivesGarbage)
{
    auto decoder = AlacDecoder::Create(AIRPLAY_FMTP, GetParam());

    if (!decoder)
    {
        GTEST_SKIP() << "backend not available";
    }
    mt19937 rng(12345);

    // a guard area behind the output catches writes past the end
    constexpr size_t guard = 4096;
    vector<uint8_t> out(AIRPLAY_FRAME_BYTES + guard);

    for (int i = 0; i < 20000; ++i)
    {
        vector<uint8_t> in(1 + rng() % 1500);

        for (auto& b : in)
        {
            b = static_cast<uint8_t>(rng());
        }
        // most garbage would stop at the element type: make it look like audio
        MakeElementHeader(in, (i % 3 == 0) ? 0 : 1, (i % 2) == 0);

        fill(out.begin() + AIRPLAY_FRAME_BYTES, out.end(), uint8_t{ 0xa5 });

        const size_t written = decoder->Decode(in.data(), in.size(), out.data(), AIRPLAY_FRAME_BYTES);

        ASSERT_LE(written, AIRPLAY_FRAME_BYTES);
        ASSERT_TRUE(all_of(out.begin() + AIRPLAY_FRAME_BYTES, out.end(), [](uint8_t b) { return b == 0xa5; }))
            << "output written behind its end in frame " << i;
    }
}

#ifdef SHAIRPORT_HAS_FFMPEG
namespace
{
    struct EncodedStream
    {
        vector<int>             fmtp;
        vector<vector<uint8_t>> frames;
        vector<int16_t>         pcm;        // interleaved stereo
        int                     frameSize{ 0 };
    };

    // ALAC frames like an AirPlay sender's, made by FFmpeg's encoder
    bool EncodeAlac(EncodedStream& stream, int frames)
    {
        const AVCodec* codec = avcodec_find_encoder(AV_CODEC_ID_ALAC);

        if (!codec)
        {
            return false;
        }
        AVCodecContext* ctx = avcodec_alloc_context3(codec);
        AVFrame* frame = av_frame_alloc();
        AVPacket* packet = av_packet_alloc();
        bool ok = false;

        auto receivePackets = [&]()
        {
            while (avcodec_receive_packet(ctx, packet) == 0)
            {
                stream.frames.emplace_back(packet->data, packet->data + packet->size);
                av_packet_unref(packet);
            }
        };

        if (ctx && frame && packet)
        {
            ctx->sample_rate = 44100;
            ctx->sample_fmt = AV_SAMPLE_FMT_S16P;
            ctx->frame_size = 352;
#if LIBAVUTIL_VERSION_INT >= AV_VERSION_INT(57, 28, 100)
            av_channel_layout_default(&ctx->ch_layout, 2);
#else
            ctx->channels = 2;
            ctx->channel_layout = AV_CH_LAYOUT_STEREO;
#endif
            if (avcodec_open2(ctx, codec, nullptr) >= 0 && ctx->extradata_size >= 36)
            {
                stream.frameSize = ctx->frame_size;

                // the encoder's "magic cookie" holds what a sender puts into the fmtp line
                const uint8_t* c = ctx->extradata;
                auto be32 = [c](int o) { return static_cast<int>((uint32_t(c[o]) << 24) | (uint32_t(c[o + 1]) << 16) | (uint32_t(c[o + 2]) << 8) | c[o + 3]); };

                stream.fmtp = { 96, be32(12), c[16], c[17], c[18], c[19], c[20], c[21], (c[22] << 8) | c[23], be32(24), be32(28), be32(32) };

                frame->nb_samples = ctx->frame_size;
                frame->format = ctx->sample_fmt;
#if LIBAVUTIL_VERSION_INT >= AV_VERSION_INT(57, 28, 100)
                av_channel_layout_copy(&frame->ch_layout, &ctx->ch_layout);
#else
                frame->channels = 2;
                frame->channel_layout = AV_CH_LAYOUT_STEREO;
#endif
                if (av_frame_get_buffer(frame, 0) >= 0)
                {
                    mt19937 rng(7);
                    int64_t n = 0;

                    for (int f = 0; f < frames; ++f)
                    {
                        av_frame_make_writable(frame);

                        int16_t* left = reinterpret_cast<int16_t*>(frame->data[0]);
                        int16_t* right = reinterpret_cast<int16_t*>(frame->data[1]);

                        // two tones with noise, and silent frames for the zero-run path
                        const bool silent = (f % 8) == 3;

                        for (int i = 0; i < ctx->frame_size; ++i, ++n)
                        {
                            const double t = double(n) / 44100.;

                            left[i] = silent ? 0 : static_cast<int16_t>(12000. * sin(2. * M_PI * 440. * t) + int(rng() % 512) - 256);
                            right[i] = silent ? 0 : static_cast<int16_t>(9000. * sin(2. * M_PI * 660. * t) + int(rng() % 512) - 256);

                            stream.pcm.push_back(left[i]);
                            stream.pcm.push_back(right[i]);
                        }
                        frame->pts = n - ctx->frame_size;

                        if (avcodec_send_frame(ctx, frame) < 0)
                        {
                            break;
                        }
                        receivePackets();
                    }
                    avcodec_send_frame(ctx, nullptr);
                    receivePackets();

                    ok = static_cast<int>(stream.frames.size()) == frames;
                }
            }
        }
        av_packet_free(&packet);
        av_frame_free(&frame);
        avcodec_free_context(&ctx);

        return ok;
    }
}

TEST_P(AlacDecoderBackend, DecodesLosslessly)
{
    EncodedStream stream;

    if (!EncodeAlac(stream, 64))
    {
        GTEST_SKIP() << "FFmpeg has no ALAC encoder";
    }
    auto decoder = AlacDecoder::Create(stream.fmtp, GetParam());
    ASSERT_TRUE(decoder);

    vector<int16_t> decoded;
    vector<uint8_t> out(static_cast<size_t>(stream.frameSize) * 4);

    for (const auto& f : stream.frames)
    {
        const size_t written = decoder->Decode(f.data(), f.size(), out.data(), out.size());
        ASSERT_EQ(out.size(), written);

        const int16_t* samples = reinterpret_cast<const int16_t*>(out.data());
        decoded.insert(decoded.end(), samples, samples + written / sizeof(int16_t));
    }
    EXPECT_EQ(stream.pcm, decoded);
}

TEST_P(AlacDecoderBackend, SurvivesCorruptedFrames)
{
    EncodedStream stream;

    if (!EncodeAlac(stream, 16))
    {
        GTEST_SKIP() << "FFmpeg has no ALAC encoder";
    }
    auto decoder = AlacDecoder::Create(stream.fmtp, GetParam());
    ASSERT_TRUE(decoder);

    const size_t frameBytes = static_cast<size_t>(stream.frameSize) * 4;
    constexpr size_t guard = 4096;
    vector<uint8_t> out(frameBytes + guard);
    mt19937 rng(99);

    for (int i = 0; i < 20000; ++i)
    {
        auto frame = stream.frames[i % stream.frames.size()];

        // flip a few bits, or cut the frame short like a lost fragment
        for (int flips = 1 + rng() % 8; flips > 0; --flips)
        {
            frame[rng() % frame.size()] ^= static_cast<uint8_t>(1u << (rng() % 8));
        }
        if (i % 4 == 0)
        {
            frame.resize(1 + rng() % frame.size());
        }
        fill(out.begin() + frameBytes, out.end(), uint8_t{ 0xa5 });

        const size_t written = decoder->Decode(frame.data(), frame.size(), out.data(), frameBytes);

        ASSERT_LE(written, frameBytes);
        ASSERT_TRUE(all_of(out.begin() + frameBytes, out.end(), [](uint8_t b) { return b == 0xa5; }))
            << "output written behind its end in frame " << i;
    }
}
#endif

INSTANTIATE_TEST_SUITE_P(Backends, AlacDecoderBackend,
    ::testing::Values(AlacDecoder::Backend::FFmpeg, AlacDecoder::Backend::Legacy),
    [](const ::testing::TestParamInfo<AlacDecoder::Backend>& info)
    {
        return info.param == AlacDecoder::Backend::FFmpeg ? std::string("FFmpeg") : std::string("Legacy");
    });
