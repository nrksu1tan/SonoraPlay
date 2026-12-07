/////////////////////////////////////////////////////////////////////////////////
// AudioPlayer: Windows audio output (WASAPI), one per playback stream.
// Used by AlsaAudio::Play() (audio/PlaySound.h).

#pragma once

#include <memory>
#include <string>
#include "audio/PlaySound.h"

struct IStream;

class AudioPlayer
{
public:
	// stream: starts with a WAV header; a BlobStream pipe also provides gain, discards and the latency report
	AudioPlayer(IStream* stream, std::string device, AlsaAudio::OutputOptions options);
	~AudioPlayer();

	AudioPlayer(const AudioPlayer&) = delete;
	AudioPlayer& operator=(const AudioPlayer&) = delete;

	// Plays the stream to its end on the calling thread (which it registers with MMCSS):
	// 0 when done, nonzero if the stream can't be played.
	int Run() noexcept;

private:
	struct Impl;
	std::unique_ptr<Impl> m_impl;
};
