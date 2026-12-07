#pragma once

#include <memory>
#include "libutils.h"

namespace KeyboardHook
{
	enum Key
	{
		Invalid = 0,
		PlayPause,			// media key "Play/Pause"
		VolumeMute,
		VolumeDown,
		VolumeUp,
		MediaNextTrack,
		MediaPreviousTrack,
		MediaStop,
		PauseBreak,			// the "Pause/Break" key (no media key, so it's not routed through SMTC)
	};

	class ICallback
	{
	public:
		// Called on the keyboard hook thread for every key-down of the keys above.
		// The implementation has to return *immediately* (no blocking calls, no I/O):
		// Windows silently removes a low-level hook which exceeds the LowLevelHooksTimeout.
		// Return true to consume the key, i.e. to not pass it on to Windows and other applications.
		virtual bool OnKeyPressed(Key key) noexcept = 0;
	};

	using Handle = std::unique_ptr<ScopeContext>;

	Handle Setup(ICallback* callback);
}
