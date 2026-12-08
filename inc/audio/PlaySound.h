#pragma once

#include <functional>
#include <future>
#include <set>
#include <string>
#include <map>
#include <utility>

struct IStream;

namespace Audio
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

	// The devices which have refused the exclusive mode (ids as in ListDevices()).
	//
	// Windows hands a device over to an exclusive stream before its driver has a say: the streams of all other apps
	// on the device are stopped, also when the driver refuses then (e.g. a virtual device, which reports the format
	// as supported). Some apps don't get back from that: with an audio enhancer on the device the whole PC stays
	// silent. So an attempt which was refused is never repeated: the device plays in shared mode.
	// Thread-safe.
	void SetExclusiveRefused(const std::set<std::string>& deviceIds);	// (of the settings; none: every device is tried again)
	std::set<std::string> GetExclusiveRefused();
	bool IsExclusiveRefused(const std::string& deviceId);

	// the player: this device has refused. The handler is called once for each device (on an audio thread).
	void AddExclusiveRefused(const std::string& deviceId, const std::string& deviceName);
	void SetExclusiveRefusedHandler(std::function<void(const std::string& deviceId, const std::string& deviceName)> handler);

	// The stream starts with a WAV header (integer PCM 8/16/24/32-bit or 32-bit float, 8 .. 384 kHz, 1 .. 8 channels).
	// The future returns 0 when the stream has been played to its end, nonzero if it can't be played.
	// device: "default" (follows the Windows default device), an id from ListDevices(), or a device name
	std::future<int> Play(std::string file_path, std::string device = "default");
	std::future<int> Play(const void* buf, size_t bufsize, std::string device = "default");
	std::future<int> Play(IStream* stream, std::string device = "default");

	// active output devices: device id (the value for "device") -> display name (UTF-8)
	std::map<std::string, std::string> ListDevices();
}
