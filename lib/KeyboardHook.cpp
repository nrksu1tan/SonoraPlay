#include "KeyboardHook.h"
#include "LayerCake.h"
#include <spdlog/spdlog.h>
#include <mutex>
#include <shared_mutex>
#include <stdexcept>
#include <map>
#include <thread>
#include <future>
#include <atomic>
#include <bitset>

namespace KeyboardHook
{
#ifdef _WIN32

	//
	// The low-level keyboard hook runs on a dedicated thread with its own message loop:
	// a WH_KEYBOARD_LL hook procedure is called in the context of the thread which installed it,
	// so installing it on the GUI thread would stall the keyboard input of the whole system
	// whenever the GUI thread is busy. Windows also removes a hook silently, once it exceeds
	// the LowLevelHooksTimeout (HKEY_CURRENT_USER\Control Panel\Desktop).
	//
	class TheKeyboardHook
	{
	private:
		static LRESULT CALLBACK OnDTKeyboardEvent(int nCode, WPARAM wParam, LPARAM lParam);

		static Key MapKey(DWORD vkCode) noexcept
		{
			switch (vkCode)
			{
			case VK_MEDIA_PLAY_PAUSE:
				return Key::PlayPause;

			case VK_PAUSE:
				return Key::PauseBreak;

			case VK_VOLUME_MUTE:
				return Key::VolumeMute;

			case VK_VOLUME_DOWN:
				return Key::VolumeDown;

			case VK_VOLUME_UP:
				return Key::VolumeUp;

			case VK_MEDIA_NEXT_TRACK:
				return Key::MediaNextTrack;

			case VK_MEDIA_PREV_TRACK:
				return Key::MediaPreviousTrack;

			case VK_MEDIA_STOP:
				return Key::MediaStop;
			}
			return Key::Invalid;
		}

		// the hook thread: installs the hook and pumps messages until WM_QUIT
		void RunHookThread(std::promise<DWORD>& started) noexcept
		{
			MSG msg{};

			// make sure, this thread owns a message queue before anybody posts WM_QUIT to it
			::PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);

			m_consumed.reset();

			const HHOOK hook = ::SetWindowsHookExW(WH_KEYBOARD_LL, OnDTKeyboardEvent, ::GetModuleHandleW(nullptr), 0);

			if (!hook)
			{
				const DWORD error = ::GetLastError();

				if (m_logging)
				{
					spdlog::error("Sorry, no Keyboard-Hook for us: {}", error);
				}
				try
				{
					started.set_value(0);
				}
				catch (...)
				{
				}
				return;
			}

			try
			{
				started.set_value(::GetCurrentThreadId());
			}
			catch (...)
			{
				::UnhookWindowsHookEx(hook);
				return;
			}

			for (;;)
			{
				const BOOL ret = ::GetMessageW(&msg, nullptr, 0, 0);

				if (ret == 0 || ret == -1)
				{
					// WM_QUIT or error
					break;
				}
				::TranslateMessage(&msg);
				::DispatchMessageW(&msg);
			}

			if (::UnhookWindowsHookEx(hook))
			{
				if (m_logging)
				{
					spdlog::debug("succeeded to remove Keyboard-Hook");
				}
			}
			else
			{
				const DWORD error = ::GetLastError();

				if (m_logging)
				{
					spdlog::error("failed to remove Keyboard-Hook: {}", error);
				}
			}
		}

		// m_mtxThread must be held
		void StartThread() noexcept
		{
			if (m_thread.joinable())
			{
				return;
			}

			try
			{
				std::promise<DWORD> started;
				auto threadId = started.get_future();

				std::thread t([this, started = std::move(started)]() mutable noexcept
					{
						RunHookThread(started);
					});

				const DWORD id = threadId.get();

				if (id == 0)
				{
					// no keyboard hook available, but that's not fatal
					t.join();
					return;
				}
				m_threadId = id;
				m_thread = std::move(t);

				if (m_logging)
				{
					spdlog::debug("succeeded to setup Keyboard-Hook");
				}
			}
			catch (const std::exception& e)
			{
				if (m_logging)
				{
					spdlog::error("failed to start the Keyboard-Hook thread: {}", e.what());
				}
			}
		}

		// m_mtxThread must be held
		void StopThread() noexcept
		{
			if (!m_thread.joinable())
			{
				return;
			}

			if (::PostThreadMessageW(m_threadId, WM_QUIT, 0, 0))
			{
				try
				{
					m_thread.join();
				}
				catch (...)
				{
					m_thread.detach();
				}
			}
			else
			{
				// should never happen ... don't hang, but let the (callback-less) thread go
				if (m_logging)
				{
					spdlog::error("failed to stop the Keyboard-Hook thread: {}", ::GetLastError());
				}
				m_thread.detach();
			}
			m_threadId = 0;
		}

		void Remove(int id) noexcept
		{
			const std::lock_guard<std::mutex> guardThread(m_mtxThread);
			bool empty = false;

			{
				// wait for running callbacks, so that the callback object
				// is never called again after this function returns
				const std::lock_guard<std::shared_mutex> guard(m_mutex);
				m_mapCallback.erase(id);
				empty = m_mapCallback.empty();
			}

			if (empty)
			{
				StopThread();
			}
		}

	public:
		~TheKeyboardHook()
		{
			// the logger might be gone already
			m_logging = false;

			const std::lock_guard<std::mutex> guardThread(m_mtxThread);
			StopThread();
		}

		Handle Setup(ICallback* callback)
		{
			if (!callback)
			{
				throw std::invalid_argument("callback");
			}

			int id = 0;
			{
				const std::lock_guard<std::shared_mutex> guard(m_mutex);

				id = ++m_counter;
				m_mapCallback[id] = callback;
			}
			auto result = std::make_unique<ScopeContext>([this, id]() -> void
				{
					Remove(id);
				});

			{
				const std::lock_guard<std::mutex> guardThread(m_mtxThread);
				StartThread();
			}
			return result;
		}

	private:
		std::shared_mutex			m_mutex;			// guards m_mapCallback
		std::mutex					m_mtxThread;		// serializes start/stop of the hook thread
		std::thread					m_thread;
		DWORD						m_threadId{ 0 };
		int							m_counter{ 0 };
		std::map<int, ICallback*>	m_mapCallback;
		std::atomic_bool			m_logging{ true };
		std::bitset<256>			m_consumed;			// accessed by the hook thread only
	};

	static TheKeyboardHook g_theKeyboardHook;

	LRESULT CALLBACK TheKeyboardHook::OnDTKeyboardEvent(int nCode, WPARAM wParam, LPARAM lParam)
	{
		// Attention:
		// The hook procedure should process a message in less time than the data entry specified in the LowLevelHooksTimeout value in the following registry key:
		// HKEY_CURRENT_USER\Control Panel\Desktop
		// The value is in milliseconds. If the hook procedure times out, the system passes the message to the next hook.
		// However, on Windows 7 and later, the hook is *silently removed* without being called. There is no way for the application to know whether the hook is removed.
		//
		// So, the callbacks must return immediately (they just queue the work).
		//
		if (nCode == HC_ACTION && lParam)
		{
			const auto* p = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lParam);
			const DWORD vkCode = p->vkCode;

			if (wParam == WM_KEYDOWN)
			{
				const Key key = MapKey(vkCode);

				if (Key::Invalid != key)
				{
					bool consume = false;

					{
						const std::shared_lock<std::shared_mutex> guard(g_theKeyboardHook.m_mutex);

						for (const auto& cb : g_theKeyboardHook.m_mapCallback)
						{
							if (cb.second->OnKeyPressed(key))
							{
								consume = true;
							}
						}
					}

					if (vkCode < g_theKeyboardHook.m_consumed.size())
					{
						g_theKeyboardHook.m_consumed[vkCode] = consume;
					}

					if (consume)
					{
						// don't pass the key on to Windows (e.g. the system volume) and other applications
						return 1;
					}
				}
			}
			else if (wParam == WM_KEYUP)
			{
				// swallow the key-up of a consumed key-down as well
				if (vkCode < g_theKeyboardHook.m_consumed.size() && g_theKeyboardHook.m_consumed[vkCode])
				{
					g_theKeyboardHook.m_consumed[vkCode] = false;
					return 1;
				}
			}
		}
		return ::CallNextHookEx(nullptr, nCode, wParam, lParam);
	}

	Handle Setup(ICallback* callback)
	{
		return g_theKeyboardHook.Setup(callback);
	}

#else // _WIN32

	Handle Setup(ICallback*)
	{
		return std::make_unique<ScopeContext>([]() -> void
			{
			});
	}

#endif // _WIN32
}
