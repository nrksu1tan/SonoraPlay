#pragma once

#include <future>
#include <string>
#include <map>
#include <utility>

struct IStream;

namespace AlsaAudio
{
	// Audio output settings, read at the start of each playback (Play())
	struct OutputOptions
	{
		// Windows: WASAPI exclusive mode, bit-perfect while the volume is at 100% and no sound processing is on.
		// Falls back to shared mode when the device can't play the stream's format exclusively or is in use.
		bool exclusive = false;

		// device buffer in ms (3 .. 500): lower = less latency, higher = more robust
		int bufferMs = 20;
	};

	// thread-safe; takes effect at the next Play()
	void SetOutputOptions(const OutputOptions& options);
	OutputOptions GetOutputOptions();

	// The stream starts with a WAV header (integer PCM 8/16/24/32-bit or 32-bit float, 8 .. 384 kHz, 1 .. 8 channels).
	// The future returns 0 when the stream has been played to its end, nonzero if it can't be played.
	// device: "default" (follows the Windows default device), an id from ListDevices(), or a device name
	std::future<int> Play(std::string file_path, std::string device = "default");
	std::future<int> Play(const void* buf, size_t bufsize, std::string device = "default");
	std::future<int> Play(IStream* stream, std::string device = "default");

	// active output devices: device id (the value for "device") -> display name (UTF-8)
	std::map<std::string, std::string> ListDevices();
}
