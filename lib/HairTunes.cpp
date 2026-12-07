#include "HairTunes.h"
#include "AlacDecoder.h"
#include "Trim.h"
#include "definitions.h"
#include <spdlog/spdlog.h>
#define _USE_MATH_DEFINES
#include <math.h>
#include "audio/PlaySound.h"
#include "audio/WaveHeader.h"
#include "SuspendInhibitor.h"

using namespace std;
using namespace literals;

namespace
{
    // A gap larger than this (~1 s of audio at 352 samples per packet) isn't worth a resend request:
    // the sender doesn't keep that much, and the packets would arrive too late to be played anyway.
    constexpr short MAX_RESEND_PACKETS = 128;

    // This many consecutive stale stream packets (~0.5 s) mean the sender restarted its sequence
    // numbers without a FLUSH, so playback follows the new sequence instead of dropping it forever.
    constexpr size_t MAX_STALE_LIVE_PACKETS = 64;

    // m_flush value that discards every queued packet
    constexpr unsigned int FLUSH_ALL = 0xffffffff;
}

HairTunes::HairTunes(const SharedPtr<IValueCollection> config, SharedPtr<IValueCollection>&& client)
    : m_config{ move(config) }
    , m_client{ move(client) }
    , m_lowLevelQueue{ VariantValue::Key("LowLevelRTP").Get<size_t>(config) } 
    , m_highLevelQueue{ VariantValue::Key("LowLevelRTP").Get<size_t>(config) +
                        VariantValue::Key("LevelOffsetRTP").Get<size_t>(config) } 
    , m_remoteControlPort{ VariantValue::Key("control_port").Get<uint16_t>(m_client) }
    , m_clientID{ VariantValue::Key("ID").Get<string>(m_client) }
    , m_stopThread{ false }
    , m_flush{ 0 }
    , m_aes{ VariantValue::Key("rsaaeskey").Get<vector<uint8_t>>(m_client) }
    , m_iv{ VariantValue::Key("aesiv").Get<vector<uint8_t>>(m_client) }
    , m_progressData{ 0 }
    , m_pendingData{ 0 }
{
    if (m_aes.IsValid() && m_iv.size() != 16)
    {
        throw runtime_error("intialization vector has wrong format");
    }
    assert(m_lowLevelQueue);
    assert(m_lowLevelQueue < m_highLevelQueue);

    if (!m_remoteControlPort)
    {
        throw runtime_error("the sender didn't announce a control port");
    }

    const auto fmtp = VariantValue::Key("fmtp").Get<string>(m_client);
    assert(!fmtp.empty());

    vector<int> fmtpList;
    fmtpList.reserve(12);

    ParseRegEx(fmtp, "[^[:space:]]+"s, [&fmtpList](const string& s)
    {
        fmtpList.push_back(stoi(s));
        return true;
    });

    // fmtp comes from the sender's SDP (ANNOUNCE), so every value is untrusted:
    // 96 <frameLength> <version> <bitDepth> <pb> <mb> <kb> <channels> <maxRun> <maxFrameBytes> <avgBitRate> <sampleRate>
    if (fmtpList.size() != 12)
    {
        throw runtime_error("invalid fmtp: expected 12 values");
    }
    if (fmtpList[3] != SAMPLE_SIZE)
	{
		throw runtime_error("only 16-bit samples supported");
	}
    if (fmtpList[7] != NUM_CHANNELS)
    {
        throw runtime_error("only stereo supported");
    }
    // one decoded frame (frameLength * 4 bytes) has to fit into an RtpPacket (4096 bytes)
    if (fmtpList[1] < 1 || fmtpList[1] > 1024)
    {
        throw runtime_error("invalid fmtp frame length");
    }
    // the decoder shifts by kb, and keeps pb, mb and maxRun in 8 bits
    if (fmtpList[6] < 1 || fmtpList[6] > 24 ||
        fmtpList[4] < 0 || fmtpList[4] > 255 ||
        fmtpList[5] < 0 || fmtpList[5] > 255 ||
        fmtpList[8] < 0 || fmtpList[8] > 255)
    {
        throw runtime_error("invalid fmtp rice parameters");
    }
    // a zero rate would divide by zero in GetProgressTime()
    if (fmtpList[11] < 8000 || fmtpList[11] > 192000)
    {
        throw runtime_error("invalid fmtp sample rate");
    }

    m_frameBytes	= fmtpList[1] << 2;
    m_samplingRate  = fmtpList[11];
    m_mute          = false;

    m_decoder = AlacDecoder::Create(fmtpList);

    if (!m_decoder)
    {
        throw runtime_error("failed to create the ALAC decoder");
    }
    spdlog::info("decoding ALAC with the {} decoder", m_decoder->GetName());

    // pre-fill the ring buffer for resend-requests
    for (int i = 0; i < 10; ++i)
    {
        m_ringResend.emplace_back(make_unique<ResendRequest>());
    }

    // the client ID equals the "peer" address
    assert(!m_clientID.empty());

    try
    {
        // Packets that arrive before the queue thread runs just wait in m_packetQueue.
        m_controlEndpoint   = make_unique<RtpEndpoint>(this, m_clientID, m_remoteControlPort);
        m_dataEndpoint      = make_unique<RtpEndpoint>(this, m_clientID);
        m_timingEndpoint    = make_unique<RtpEndpoint>(this, m_clientID);

        // start 2 threads which will handle the resend-requests
        for (auto& resendThread : m_threadsResend)
        {
            resendThread = make_unique<thread>([this]()
                {
                    HandleResendRequest();
                });
        }

        // start the main thread
        m_queueThread = make_unique<thread>([this]()
        {
            const SuspendInhibitor suspendInhibitor{ "ShairportQt", "Playing" };
            RunQueue();
        });
    }
    catch (...)
    {
        // The destructor won't run, and a joinable std::thread would terminate the app:
        // stop what has been started already (a port that can't be opened, for example).
        Shutdown();
        throw;
    }
}

HairTunes::~HairTunes()
{
    Shutdown();
}

void HairTunes::Shutdown() noexcept
{
    // 1. the resend threads send through m_controlEndpoint, so they stop before it goes away
    {
        const unique_lock<mutex> sync(m_mtxResend);
        m_stopResend = true;
        m_queueResend.clear();
        m_condResend.NotifyAll();
    }

    for (auto& resendThread : m_threadsResend)
    {
        if (resendThread && resendThread->joinable())
        {
            try
            {
                resendThread->join();
            }
            catch (...)
            {
                assert(false);
            }
        }
        resendThread.reset();
    }

    // 2. no more packets from the network after this
    m_dataEndpoint.reset();
    m_controlEndpoint.reset();
    m_timingEndpoint.reset();

    // 3. stop playback
    m_flush = FLUSH_ALL;
    m_stopThread = true;

    {
        const unique_lock<mutex> sync(m_mtxQueue);

        if (!m_isPlaying)
        {
            m_packetQueue.clear();
        }
        m_condQueue.NotifyAll();
    }

    if (m_queueThread)
    {
        if (m_queueThread->joinable())
        {
            try
            {
                m_queueThread->join();
            }
            catch (...)
            {
                assert(false);
            }
        }
        m_queueThread.reset();
    }
    {
        // packets left behind if playback never started
        const unique_lock<mutex> sync(m_mtxQueue);
        m_packetQueue.clear();
    }
}

void HairTunes::AlacDecode(unique_ptr<RtpPacket>& packet)
{
    const unsigned char* pBuf = packet->getData();
    const int len = packet->getDataLen();

	unsigned char dest[RAOP_PACKET_MAX_SIZE];

    if (len <= 0 || len > RAOP_PACKET_MAX_SIZE)
    {
        // broken packet: nothing will be played
        packet->resize(0);
        return;
    }

    if (m_aes.IsValid())
    {
        const int aeslen = len & ~0xf;

        uint8_t iv[16];

        memcpy(iv, m_iv.data(), 16);
        m_aes.Decrypt(pBuf, dest, aeslen, iv, 16);
        memcpy(dest + aeslen, pBuf + aeslen, len - aeslen);
    }
    else
    {
        memcpy(dest, pBuf, len);
    }
    packet->resize(m_frameBytes);

    // returns 0 for a frame that can't be decoded, which isn't played then
    const size_t outsize = m_decoder->Decode(dest, static_cast<size_t>(len), packet->data(), static_cast<size_t>(m_frameBytes));

    packet->resize(outsize);
}

bool HairTunes::IsFlushed(uint16_t seq) const noexcept
{
    const unsigned int flush = m_flush;

    if (flush == 0)
    {
        return false;
    }
    if (flush == FLUSH_ALL)
    {
        return true;
    }
    // sequence numbers wrap at 65535: compare their distance, not their values
    return static_cast<int16_t>(static_cast<uint16_t>(flush) - seq) > 0;
}

void HairTunes::ResetProgess() noexcept
{
    m_progressData = 0;
}

bool HairTunes::IsPlaying() const noexcept
{
    return m_isPlaying;
}

int HairTunes::GetProgressTime() const noexcept
{
    const int64_t d = m_progressData.load() - m_pendingData.load();

    if (d <= 0)
    {
        return 0;
    }
    return (int)(d / (m_samplingRate * SAMPLE_FACTOR));
}

uint64_t HairTunes::GetSamplingFreq() const noexcept
{
    return m_samplingRate;
}

string HairTunes::GetConnectionInfo() const
{
    // AirPlay 1 (RAOP): ALAC over RTP/UDP, AES-128-CBC with an RSA-wrapped key
    return "AirPlay 1 (RAOP) | ALAC "s + to_string(m_samplingRate) + " Hz, "s +
        to_string(SAMPLE_SIZE) + "-bit, "s + to_string(NUM_CHANNELS) + " ch | RTP/UDP | "s +
        (m_aes.IsValid() ? "RSA + AES-128 encrypted"s : "unencrypted"s);
}

bool HairTunes::AsyncRequestResend(const USHORT nSeq, const short nCount) noexcept
{
    if (nCount <= 0 || nCount > MAX_RESEND_PACKETS)
    {
        // nothing to request, or too much to be recovered: play on without waiting
        spdlog::debug("not requesting resend of {} packets from seq {}", nCount, nSeq);
        return false;
    }
    try
    {
        unique_lock<mutex> sync(m_mtxResend);

        if (m_stopResend)
        {
            return false;
        }

        for (const auto& item : m_queueResend)
        {
            if (item->seq == nSeq && item->count == nCount)
            {
                return false;
            }
        }
        ResendRequestPtr item;

        if (!m_ringResend.empty())
        {
            item = move(m_ringResend.front());
            m_ringResend.pop_front();

            item->count = nCount;
            item->seq = nSeq;
        }
        else
        {
            item = make_unique<ResendRequest>(nSeq, nCount);
        }
        assert(item);
        m_queueResend.emplace_back(move(item));
        m_condResend.NotifyAndUnlock(sync);

        return true;
    }
    catch(...)
    {
    }
    return false;
}

void HairTunes::HandleResendRequest() noexcept
{
    unique_lock<mutex> sync(m_mtxResend);

    while (!m_stopResend)
    {
        if (m_queueResend.empty())
        {
            m_condResend.WaitAndLock(sync);

            if (m_queueResend.empty())
            {
                continue;
            }

            if (m_stopResend)
            {
                return;
            }
        }
        auto resendRequest = move(m_queueResend.front());
        m_queueResend.pop_front();

        sync.unlock();

        assert(resendRequest);
        RequestResend(resendRequest->seq, resendRequest->count);

        sync.lock();

        try
        {
            m_ringResend.emplace_back(move(resendRequest));
        }
        catch (...)
        {
        }
    }
}

void HairTunes::RunQueue() noexcept
{
    // start fill in [ms]
    const size_t msStartFill = VariantValue::Key("StartFill").Get<size_t>(m_config);
    const auto audioDevice = VariantValue::Key("AudioDevice").TryGet<string>(m_config).value_or("default"s);
    const size_t minBufferFill = (msStartFill * m_samplingRate * SAMPLE_FACTOR) / 1000;

    spdlog::debug("starting Hairtunes with a buffer of {} ms and output to \"{}\"", msStartFill, audioDevice);

    const VariantValue::Key keyVolume("Volume");

    // volume db (factored 1000)
    int64_t volumeDb = keyVolume.Get<int64_t>(m_config);
   
    double lfVolume = pow(10.0, volumeDb * 0.00005);
    assert(lfVolume > 0. && lfVolume <= 1.);
    double eChannelOne = 0.;
    double eChannelTwo = 0.;

    future<int> playAudio;
    SharedPtr<BlobStream> streamPCM;

    try
    {
        streamPCM = MakeShared<BlobStream>();

        streamPCM->SetMode(BlobStream::Mode::pipeOpen);

        AlsaAudio::WaveHeader hdrWav;

        // prepare the audio paramaters
        hdrWav.init(m_samplingRate, SAMPLE_SIZE, NUM_CHANNELS);
        streamPCM->Write(&hdrWav, hdrWav.mySize(), nullptr);
    }
    catch(...)
    {
        spdlog::error("failed to set up Audio");
        return;
    }

    unique_lock<mutex> sync(m_mtxQueue);

    while (!m_stopThread)
    {
        m_condQueue.WaitAndLock(sync);

        if (m_packetQueue.empty())
        {
            continue;
        }
        
        do
        {
            if (!m_flush && m_packetQueue.size() > 1)
            {
                // navigate to 2nd item in queue
                auto secondItem = m_packetQueue.begin();
                ++secondItem;

                const short diffSeq = (secondItem->get()->getSeqNo() - m_packetQueue.front()->getSeqNo());

                // try to request packets again, if lost
                if (diffSeq > 1)
                {
                    if (AsyncRequestResend(m_packetQueue.front()->getSeqNo() + 1, diffSeq - 1))
                    {
                        spdlog::debug("wait until packet {} will arrive", m_packetQueue.front()->getSeqNo() + 1);
                        break;
                    }
                }
            }
            // dequeue packet
            auto packet = move(m_packetQueue.front());
            m_packetQueue.pop_front();

            const uint16_t seq = packet->getSeqNo();

            m_lastPlayedSeq = seq;
            m_hasLastPlayedSeq = true;

            if (IsFlushed(seq))
            {
                // FLUSH (pause, seek, next track, teardown): the sender doesn't want this audio played anymore
                PutPacketToPool(move(packet));
                continue;
            }

            // unlock the queue
            sync.unlock();

            try
            {
                AlacDecode(packet);

                if (packet->size() >= 4 && packet->size() <= m_frameBytes)
                {
                    bool mute = m_mute;

                    if (!playAudio.valid() && !mute)
                    {
                        // optimistic mute as long as we're not playing
                        mute = true;

                        // empty packets will be muted in this case
                        static_assert(4 / sizeof(uint32_t) == 4 >> NUM_CHANNELS);
                        const size_t sampleCount = packet->size() >> NUM_CHANNELS;

                        const uint32_t* inptr = (const uint32_t*) packet->data();

                        for (size_t i = 0; i < sampleCount; i++) 
                        {
                            if (*inptr++)
                            {
                                // we got some sound -> unmute
                                mute = false;
                                break;
                            }
                        }
                    }
                    bool hasSoundData = false;

                    const size_t sampleCount = packet->size() >> NUM_CHANNELS;
                    const int16_t* inptr = (const int16_t*) packet->data();

                    // 0 db doesn't need to be applied
                    if (volumeDb != 0)
                    {
                        int16_t* outptr = (int16_t*)packet->data();

                        for (size_t i = 0; i < sampleCount; i++)
                        {
                            if (!hasSoundData)
                            {
                                if (*inptr || *(inptr+1))
                                {
                                    hasSoundData = true;
                                }
                            }
                            *outptr++ = ApplyVolumeToChannel(*inptr++, lfVolume, eChannelOne);
                            *outptr++ = ApplyVolumeToChannel(*inptr++, lfVolume, eChannelTwo);
                        }
                    }
                    else
                    {
                        for (size_t i = 0; i < sampleCount; i++)
                        {
                            if (*inptr++ || *inptr++)
                            {
                                hasSoundData = true;
                                break;
                            }
                        }
                    }

                    ULONG written = static_cast<ULONG>(packet->size());

                    if (!mute)
                    {
                        // write PCM data to sound-buffer, finally
                        streamPCM->Write(packet->data(), written, &written);
                    }
                    if (hasSoundData)
                    {
                        // update the progress information
                        // (we need to do this even during mute)
                        m_progressData += written;

                        if (!m_isPlaying)
                        {
                            m_isPlaying = true;

                            const size_t sizeStreamPCM = streamPCM->GetSize();

                            if (!m_stopThread && !m_flush && (sizeStreamPCM < minBufferFill))
                            {
                                m_pendingData = sizeStreamPCM;

                                // wait until min data has arrived
                                PutPacketToPool(move(packet));
                                sync.lock();
                                break;
                            }
                        }
                    }
                    else if (m_isPlaying)
                    {
                        m_isPlaying = false;
                    }
                }
                else
                {
                    // the frame couldn't be decoded: skip it rather than play noise
                    spdlog::debug("dropping undecodable packet {}", seq);
                }
                PutPacketToPool(move(packet));

                const size_t sizeStreamPCM = streamPCM->GetSize();
                m_pendingData = sizeStreamPCM;

                // wait for PCM buffer to fill [ms] before we start playing
                if (!playAudio.valid() && 
                    ((sizeStreamPCM > minBufferFill) || m_stopThread))
                {
                    // start playing after the sound buffer had been filled
                    playAudio = AlsaAudio::Play(streamPCM, audioDevice);
                }
            }
            catch(...)
            {
            }

            // calculate volume as long as we're unlocked
            const int64_t volumeDbNew = keyVolume.Get<int64_t>(m_config);

            if (volumeDb != volumeDbNew)
            {
                volumeDb = volumeDbNew;
                lfVolume = pow(10.0, volumeDb * 0.00005);
                assert(lfVolume > 0. && lfVolume <= 1.);
            }

            // lock before we loop
            sync.lock();
        } while (m_flush ? !m_packetQueue.empty() && IsFlushed(m_packetQueue.front()->getSeqNo())
            : m_packetQueue.size() > m_lowLevelQueue);
    }
    assert(m_packetQueue.empty());

    streamPCM->SetMode(BlobStream::Mode::pipeClosed);

    if (playAudio.valid())
    {
        while (streamPCM->GetSize())
        {
            if (playAudio.wait_for(5ms) == future_status::ready)
            {
                break;
            }
        }
    }
}

void HairTunes::RequestResend(const USHORT nSeq, const short nCount) noexcept
{
	// *not* a standard RTCP NACK
	unsigned char req[8] = { 0 };						

	// Apple 'resend'
	req[0]				= 0x80;
	req[1]				= PAYLOAD_TYPE_RESEND_REQUEST | 0x80;	

	// our seqnum
	*(uint16_t*)(req+2)	= SWAP16(1);		
	// missed seqnum
	*(uint16_t*)(req+4)	= SWAP16(nSeq); 
	// count
	*(uint16_t*)(req+6)	= SWAP16(nCount);  

    spdlog::debug("try to send resend request for seq: {} -> {}", nSeq, nSeq+nCount-1);
	
    if (!m_controlEndpoint || !m_controlEndpoint->SendTo(req, sizeof(req), m_remoteControlPort))
    {
        spdlog::debug("failed to send resend request for seq: {} -> {}", nSeq, nSeq+nCount-1);
    }
}

void HairTunes::Flush(unsigned int seq /*= 0*/) noexcept
{
    unique_lock<mutex> sync(m_mtxQueue);

    if (m_packetQueue.empty())
    {
        return;
    }
    // seq == 0: everything that is queued, otherwise everything before seq.
    // Sequence numbers are 16 bit and wrap: compare their distance, not their values.
    const uint16_t keepFrom = (seq == 0) ? static_cast<uint16_t>(m_packetQueue.back()->getSeqNo() + 1)
                                         : static_cast<uint16_t>(seq);

    if (static_cast<int16_t>(keepFrom - m_packetQueue.front()->getSeqNo()) > 0)
    {
        m_flush = 0x10000u | keepFrom;

        spdlog::info("flushing to seq {} while {} packets are queued: {} - {}", keepFrom, m_packetQueue.size()
            , m_packetQueue.front()->getSeqNo()
            , m_packetQueue.back()->getSeqNo());

        do
        {
            m_condQueue.NotifyAndUnlock(sync);
            this_thread::sleep_for(5ms);
            sync.lock();
        } while (!m_stopThread && !m_packetQueue.empty() && IsFlushed(m_packetQueue.front()->getSeqNo()));

        m_flush = 0;

        if (m_isPlaying && m_packetQueue.empty())
        {
            m_isPlaying = false;
        }
    }
    else
    {
        spdlog::info("there's nothing to flush");
    }
    spdlog::info("flushing done - {} packets are queued", m_packetQueue.size());
}

const std::string& HairTunes::GetClientID() const noexcept
{
    return m_clientID;
}

void HairTunes::QueuePacket(unique_ptr<RtpPacket>&& p, bool isResendPacket)
{
    // the endpoints are being destroyed already
    // so there must no new packets arrive
    // after stop-request
    assert(!m_stopThread);

	if (p->getDataLen() >= 16)
	{
		const USHORT nCurSeq = p->getSeqNo();

		unique_lock<mutex> sync(m_mtxQueue);

        if (m_hasLastPlayedSeq && static_cast<short>(nCurSeq - m_lastPlayedSeq) <= 0)
        {
            // This packet was already played (or skipped). It must not be queued again: with a weak
            // Wi-Fi link the queue runs empty, a late resend response would then restart playback in
            // the past, the gap to the next packet would trigger another resend, and the last second
            // in the sender's retransmit buffer would loop forever.
            if (isResendPacket || ++m_staleLivePackets < MAX_STALE_LIVE_PACKETS)
            {
                spdlog::debug("dropping stale packet {} (last played {})", (long)nCurSeq, (long)m_lastPlayedSeq);
                return;
            }
            spdlog::info("sender restarted sequence at {} (last played {})", (long)nCurSeq, (long)m_lastPlayedSeq);
            m_hasLastPlayedSeq = false;
        }
        if (!isResendPacket)
        {
            m_staleLivePackets = 0;
        }

		if (!m_packetQueue.empty())
		{
			// check for lacking packets
            const USHORT backSeqNo = m_packetQueue.back()->getSeqNo();
			short nSeqDiff = nCurSeq - backSeqNo;

			switch(nSeqDiff)
			{
				case 0:
				{
					spdlog::debug("packet {} already queued\n", (long)nCurSeq);
				}
				break;

				case 1:
				{
                    if (!isResendPacket)
                    {
                        // expected sequence
                        m_packetQueue.emplace_back(move(p));

                        if (m_packetQueue.size() > m_highLevelQueue)
                        {
                            m_condQueue.NotifyAndUnlock(sync);
                        }
                    }
                    else
                    {
                        spdlog::debug("resend packet {} arrived too late and is being discarded\n", (long)nCurSeq);
                    }
                    return;
				}
				break;

				default:
				{
					if (nSeqDiff > 1)
					{
                        if (!isResendPacket)
                        {
                            AsyncRequestResend(backSeqNo+1, nSeqDiff-1);

                            m_packetQueue.emplace_back(move(p));
                            spdlog::debug("requested resend {} -> {}", backSeqNo+1, nCurSeq-1);
                            
                            if (m_packetQueue.size() > m_highLevelQueue)
                            {
                                m_condQueue.NotifyAndUnlock(sync);
                            }                        
                        }
                        else
                        {
                            spdlog::debug("resend packet {} arrived too late and is being discarded\n", (long)nCurSeq);
                        }
                        return;
					}
					else
					{
						assert(nSeqDiff < 0);

						for (auto i = m_packetQueue.begin(); i != m_packetQueue.end(); ++i)
						{
                            nSeqDiff = nCurSeq - i->get()->getSeqNo();

							if (nSeqDiff > 0)
                            {
                                continue;
                            }
							if (nSeqDiff == 0)
							{
								return;
							}
                            spdlog::debug("insert seq {} before seq {}", nCurSeq, i->get()->getSeqNo());
                            m_packetQueue.emplace(i, move(p));
                            
                            if (m_packetQueue.size() > m_highLevelQueue)
                            {
                                m_condQueue.NotifyAndUnlock(sync);
                            }
                            return;
						}

                        // not reached: the back item has a later sequence (the packet goes back to the pool otherwise)
					}
				}
				break;
			}
		}
		else
		{
			// expected sequence (initial packet)
            // we don't notify the worker thread yet
            // because the queue has to be filled 
            // with more than one packet
			m_packetQueue.emplace_back(move(p));
		}
	}
}

void HairTunes::OnRequest(RtpEndpoint*, unique_ptr<RtpPacket>&& packet)
{
	const uint8_t type = packet->getPayloadType();

    // https://openairplay.github.io/airplay-spec/audio/rtp_streams.html
	switch (type)
	{
		case PAYLOAD_TYPE_RESEND_RESPONSE:
		{
            if (packet->size() > RTP_BASE_HEADER_SIZE)
            {
                const size_t szNew = packet->size() - RTP_BASE_HEADER_SIZE;

                // shift data 4 bytes left
                memmove(packet->data(), packet->data() + RTP_BASE_HEADER_SIZE, szNew);
                
                // resize to new size
                packet->resize(szNew);

                spdlog::debug("got resend response {}", packet->getSeqNo());
                QueuePacket(move(packet), true);
            }
		}
		break;

		case PAYLOAD_TYPE_STREAM_DATA:
		{
			QueuePacket(move(packet), false);
		}
		break;

		case PAYLOAD_TYPE_TIMING_RESPONSE:
		case PAYLOAD_TYPE_TIMING_REQUEST:
		break;

		case PAYLOAD_TYPE_STREAM_SYNC:
		{
		}
		break;

		default:
		{
		}
		break;
	}
    if (packet)
    {
	    PutPacketToPool(move(packet));
    }
}

unsigned int HairTunes::GetServerPort() const noexcept
{
    return m_dataEndpoint->GetPort();
}
    
unsigned int HairTunes::GetControlPort() const noexcept
{
    return m_controlEndpoint->GetPort();
}

unsigned int HairTunes::GetTimingPort() const noexcept
{
     return m_timingEndpoint->GetPort();
}

int16_t HairTunes::ApplyVolumeToChannel(const int16_t in, const double lfVolume, double& e)
{
    if (0 == in)
    {
        e = 0;
        return 0;
    }
    const double qOut = ((double(in)) * lfVolume) + e;
    const int16_t out = int16_t(floor(qOut + 0.5));
    e = qOut - (double(out));
    return out;
}

