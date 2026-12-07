#include "StringIDs.h"
#include "exception"
#include "Languages.h"

using namespace std;
using namespace string_literals;

namespace Localization::English
{
	string GetString(int id)
	{
		switch (id)
		{
		case StringID::OK:
			return "OK"s;

		case StringID::CANCEL:
			return "Cancel"s;

		case StringID::CLOSE:
			return "Close"s;

		case StringID::BONJOUR_INSTALL:
			return R"(<p>Please install Bonjour for Windows from here:</p>
                      <p><a href="https://support.apple.com/kb/DL999">https://support.apple.com/kb/DL999</a></p>)"s;
		case StringID::TROUBLE_SHOOT_RAOP_SERVICE:
			return "The AirPlay service could not be started.\nPlease enable your Bonjour service."s;

		case StringID::RECONFIG_RAOP_SERVICE:
			return "The current stream will be interrupted to apply the new settings."s;

		case StringID::FAILED_TO_START_DACP_BROWSER:
			return "The DACP browser could not be started. Media Control is not available."s;

		case StringID::MENU_FILE:
			return "&File"s;

		case StringID::MENU_QUIT:
			return "&Quit"s;

		case StringID::MENU_EDIT:
			return "E&dit"s;

		case StringID::MENU_OPTIONS:
			return "&Settings..."s;

		case StringID::MENU_HELP:
			return "&Help"s;

		case StringID::MENU_ABOUT:
			return "&About..."s;

		case StringID::MENU_MINIMIZE:
			return "&Minimize"s;

		case StringID::LABEL_MINIMIZE:
			return "Minimize"s;

		case StringID::LABEL_AIRPORT_NAME:
			return "AirPlay name"s;

		case StringID::LABEL_AIRPORT_PASSWORD:
			return "Password"s;

		case StringID::LABEL_AIRPORT_CHANGE:
			return "Change..."s;

		case StringID::LABEL_TITLE_INFO:
			return "Track info"s;

		case StringID::TOOLTIP_PREV_TRACK:
			return "Backwards"s;

		case StringID::TOOLTIP_NEXT_TRACK:
			return "Forward"s;

		case StringID::TOOLTIP_VOLUME_UP:
			return "Volume up"s;

		case StringID::TOOLTIP_VOLUME_DOWN:
			return "Volume down"s;

		case StringID::TOOLTIP_PLAY_PAUSE:
			return "Play/Pause"s;

		case StringID::STATUS_READY:
			return "Ready"s;

		case StringID::STATUS_CONNECTED:
			return "Connected to "s;

		case StringID::DIALOG_CHANGE_NAME_PASSWORD:
			return "Name, Password and Startup"s;

		case StringID::DIALOG_ABOUT:
			return "About Sonora Play"s;

		case StringID::ABOUT_INFO:
			return "Sonora Play - formerly ShairportQt by Frank Friemel,\nbased on Shairport by James Laird"s;

		case StringID::OPTION_MINIMIZED:
			return "Start minimized to tray"s;

		case StringID::OPTION_AUTOSTART:
			return "Start with Windows"s;

		case StringID::DIALOG_OPTIONS:
			return "Settings"s;

		case StringID::LABEL_DATA_BUFFER:
			return "Start buffer"s;

		case StringID::LABEL_MIN:
			return "min"s;

		case StringID::LABEL_MAX:
			return "max"s;

		case StringID::LABEL_SOUND_DEVICE:
			return "Output device"s;

		case StringID::LABEL_ENABLE_AIRPLAY2:
			return "Enable AirPlay 2"s;

		case StringID::LABEL_SHOW_CONNECTION_DETAILS:
			return "Show connection details (AirPlay version, codec...)"s;

		case StringID::LABEL_LOG_TO_FILE:
			return "Write a log file"s;

		case StringID::LABEL_DISABLE_MM_CONTROL:
			return "Disable media controls"s;

		case StringID::LABEL_ENABLE_SYS_MM_CONTROL:
			return "Show in the Windows media overlay (SMTC)"s;
		case StringID::LABEL_DEFAULT_DEVICE:
			return "Windows default device"s;

		case StringID::LABEL_DNS_SD:
			return "Service Discovery"s;

		case StringID::LABEL_SYSTEM:
			return "System"s;

		case StringID::LABEL_BONJOUR_IF_AVAILABLE:
			return "Apple Bonjour, if available"s;

		case StringID::LABEL_KEEP_STICKY:
			return "Keep window on top"s;

		case StringID::LABEL_TRAY_ICON:
			return "Show tray icon"s;

		case StringID::MENU_SHOW_APP_WINDOW:
			return "Sh&ow"s;

		case StringID::MENU_SHOW_TRACK_INFO_IN_TRAY:
			return "&Show \"Now Playing\" in Tray"s;

		case StringID::ACCESSIBLE_PREV_TRACK:
			return "Previous track"s;

		case StringID::ACCESSIBLE_NEXT_TRACK:
			return "Next track"s;

		case StringID::ACCESSIBLE_PLAY:
			return "Play"s;

		case StringID::ACCESSIBLE_PAUSE:
			return "Pause"s;

		case StringID::ACCESSIBLE_VOLUME_DOWN:
			return "Volume down"s;

		case StringID::ACCESSIBLE_VOLUME_UP:
			return "Volume up"s;

		case StringID::AUTOSTART_FAILED:
			return "The autostart setting could not be changed."s;

		//
		// Sonora Play
		//
		case StringID::MENU_SOUND:
			return "&Sound..."s;

		case StringID::MENU_CHECK_UPDATES:
			return "Check for &Updates..."s;

		case StringID::GROUP_PLAYBACK:
			return "Playback"s;

		case StringID::GROUP_GENERAL:
			return "General"s;

		case StringID::LABEL_LATENCY:
			return "Latency"s;

		case StringID::LATENCY_MINIMAL:
			return "Minimal latency"s;

		case StringID::LATENCY_BALANCED:
			return "Balanced"s;

		case StringID::LATENCY_STABLE:
			return "Maximum stability"s;

		case StringID::LATENCY_CUSTOM:
			return "Custom"s;

		case StringID::LATENCY_DETAILS:
			// %1: start buffer [ms], %2: device buffer [ms]
			return "Start buffer %1 ms, device buffer %2 ms"s;

		case StringID::TOOLTIP_LATENCY:
			return "Lower latency reacts faster. Higher stability copes better with a weak Wi-Fi.\nApplies to the next playback."s;

		case StringID::LABEL_EXCLUSIVE_MODE:
			return "Exclusive mode (bit-perfect)"s;

		case StringID::TOOLTIP_EXCLUSIVE_MODE:
			return "Sonora Play takes the device for itself: other apps can't play sound on it meanwhile,\nand the Windows volume and sound effects are bypassed."s;

		case StringID::LABEL_AIRPLAY2_PASSWORD_NOTE:
			return "AirPlay 2 doesn't work with a password: while one is set, only AirPlay 1 is offered."s;

		case StringID::LABEL_LANGUAGE:
			return "Language"s;

		case StringID::LANGUAGE_AUTOMATIC:
			return "Automatic (Windows language)"s;

		case StringID::LANGUAGE_RESTART:
			return "The new language will be used after Sonora Play is restarted."s;

		case StringID::LABEL_CHECK_UPDATES:
			return "Check for updates automatically"s;

		case StringID::DIALOG_SOUND:
			return "Sound"s;

		case StringID::LABEL_EQUALIZER:
			return "Equalizer"s;

		case StringID::LABEL_EQ_PRESET:
			return "Preset"s;

		case StringID::EQ_PRESET_FLAT:
			return "Flat"s;

		case StringID::EQ_PRESET_BASS:
			return "Bass boost"s;

		case StringID::EQ_PRESET_TREBLE:
			return "Treble boost"s;

		case StringID::EQ_PRESET_VOCAL:
			return "Vocal"s;

		case StringID::EQ_PRESET_LOUDNESS:
			return "Loudness"s;

		case StringID::EQ_PRESET_CUSTOM:
			return "Custom"s;

		case StringID::LABEL_PREAMP:
			return "Preamp"s;

		case StringID::LABEL_HZ:
			return "Hz"s;

		case StringID::LABEL_KHZ:
			return "kHz"s;

		case StringID::LABEL_DB:
			return "dB"s;

		case StringID::BUTTON_RESET:
			return "Reset"s;

		case StringID::LABEL_CROSSFEED:
			return "Crossfeed (for headphones)"s;

		case StringID::TOOLTIP_CROSSFEED:
			return "Blends a little of each channel into the other,\nso music on headphones sounds less like it's inside your head."s;

		case StringID::CROSSFEED_LIGHT:
			return "Light"s;

		case StringID::CROSSFEED_MEDIUM:
			return "Medium"s;

		case StringID::CROSSFEED_STRONG:
			return "Strong"s;

		case StringID::LABEL_NORMALIZE_VOLUME:
			return "Normalize volume"s;

		case StringID::TOOLTIP_NORMALIZE_VOLUME:
			return "Evens out loud and quiet tracks."s;

		case StringID::SOUND_HINT:
			return "Changes are applied right away."s;

		case StringID::UPDATE_AVAILABLE_TITLE:
			return "Update available"s;

		case StringID::UPDATE_AVAILABLE_TEXT:
			// %1: new version
			return "Sonora Play %1 is available. Click to open the download page."s;

		case StringID::UPDATE_AVAILABLE_QUESTION:
			// %1: new version, %2: installed version
			return "Sonora Play %1 is available (you have %2).\nOpen the download page?"s;

		case StringID::UPDATE_UP_TO_DATE:
			// %1: installed version
			return "You have the latest version of Sonora Play (%1)."s;

		case StringID::UPDATE_FAILED:
			return "Couldn't check for updates. Check your internet connection and try again later."s;

		case StringID::BUTTON_DOWNLOAD:
			return "Download"s;

		case StringID::LEGACY_INSTANCE_RUNNING:
			return "ShairportQt is running with the same AirPlay identity.\nQuit ShairportQt, then start Sonora Play again."s;

		case StringID::ABOUT_TAGLINE:
			return "AirPlay receiver for Windows"s;

		case StringID::ABOUT_VERSION:
			// %1: version
			return "Version %1"s;

		case StringID::ABOUT_FORMERLY:
			return "Formerly ShairportQt"s;

		case StringID::ABOUT_CREDITS:
			return "Credits"s;

		case StringID::ABOUT_CREDIT_SHAIRPORT:
			return "the original Shairport"s;

		case StringID::ABOUT_CREDIT_AIRPLAY2:
			return "AirPlay 2 receiver"s;

		case StringID::ABOUT_CREDIT_SHAIRPORT_SYNC:
			return "shairport-sync (MIT): FairPlay tables and reference"s;

		case StringID::ABOUT_CREDIT_ALAC:
			return "ALAC decoder"s;

		case StringID::ABOUT_CREDIT_JAPANESE:
			return "Japanese translation"s;

		case StringID::ABOUT_LIBRARIES:
			return "Built with"s;

		case StringID::ABOUT_LICENSE:
			return "License: GNU General Public License v3.0"s;

		case StringID::CONNECTION_LATENCY:
			// %1: latency preset
			return "Latency: %1"s;

		case StringID::CONNECTION_EXCLUSIVE:
			return "exclusive mode"s;

		//
		// the redesigned UI
		//
		case StringID::STATUS_STARTING:
			return "Starting…"s;

		case StringID::STATUS_PLAYING_FROM:
			// %1: the sender (e.g. "iPhone 15 Pro")
			return "Playing from %1"s;

		case StringID::NOW_PLAYING_WAITING:
			return "Waiting for connection"s;

		case StringID::NOW_PLAYING_HINT:
			// %1: the AirPlay name of this receiver
			return "On your iPhone, open Control Center, tap AirPlay and choose “%1”."s;


		case StringID::ACCESSIBLE_PROGRESS:
			return "Playback position"s;

		case StringID::ACCESSIBLE_VOLUME_LEVEL:
			return "Volume"s;

		case StringID::HINT_CLOSE_TO_TRAY:
			return "Sonora Play keeps running in the tray. Quit it from the tray menu."s;




		case StringID::SECTION_ABOUT:
			return "About"s;

		case StringID::LABEL_REQUIRE_PASSWORD:
			return "Require password"s;

		case StringID::LABEL_SHOW_TRACK_INFO:
			return "Show track info"s;

		case StringID::SUBTITLE_SHOW_TRACK_INFO:
			return "Title, artist and album art"s;

		case StringID::LABEL_CONNECTION_DETAILS:
			return "Show connection details"s;

		case StringID::SUBTITLE_CONNECTION_DETAILS:
			return "AirPlay version, codec and format"s;

		case StringID::LABEL_MEDIA_CONTROLS:
			return "Control the sender"s;

		case StringID::SUBTITLE_MEDIA_CONTROLS:
			return "Play, pause, skip and volume from Sonora Play and the media keys"s;



		case StringID::LATENCY_SHORT_MINIMAL:
			return "Minimal"s;

		case StringID::LATENCY_SHORT_BALANCED:
			return "Balanced"s;

		case StringID::LATENCY_SHORT_STABLE:
			return "Stable"s;


		case StringID::SWITCH_ON:
			return "On"s;

		case StringID::SWITCH_OFF:
			return "Off"s;

		case StringID::CROSSFEED_OFF:
			return "Off"s;

		case StringID::SUBTITLE_EQUALIZER:
			return "10 bands from 31 Hz to 16 kHz"s;

		case StringID::SUBTITLE_PREAMP:
			return "Lowers the level before the equalizer, so that raised bands don't distort"s;

		case StringID::EQ_HINT:
			return "The equalizer works on everything Sonora Play plays, with AirPlay 1 and AirPlay 2. Changes are heard right away."s;

		case StringID::EQ_DISABLED:
			return "Off"s;

		case StringID::SUBTITLE_EQUALIZER_NAV:
			return "10 bands, presets and preamp"s;

		case StringID::PAGE_RECEIVER:
			return "Receiver"s;

		case StringID::PAGE_CONTROL:
			return "Control"s;

		case StringID::PAGE_WINDOW:
			return "Window and mini player"s;

		case StringID::PAGE_SYSTEM:
			return "System"s;

		case StringID::GROUP_CONNECTION:
			return "Connection"s;

		case StringID::GROUP_NETWORK:
			return "Network"s;

		case StringID::GROUP_OUTPUT:
			return "Output"s;

		case StringID::GROUP_PROCESSING:
			return "Processing"s;

		case StringID::GROUP_TRAY:
			return "System tray"s;

		case StringID::GROUP_MAIN_WINDOW:
			return "Main window"s;

		case StringID::GROUP_STARTUP:
			return "Startup"s;

		case StringID::GROUP_UPDATES_LANGUAGE:
			return "Updates and language"s;

		case StringID::GROUP_DIAGNOSTICS:
			return "Diagnostics"s;

		case StringID::SUBTITLE_AIRPLAY_NAME:
			return "How this PC shows up in the AirPlay list of your iPhone, iPad or Mac"s;

		case StringID::SUBTITLE_REQUIRE_PASSWORD:
			return "Senders have to enter it before they can play"s;

		case StringID::SUBTITLE_PASSWORD:
			return "Asked for when a sender connects"s;

		case StringID::SUBTITLE_PASSWORD_EMPTY:
			return "Enter a password, otherwise none is required"s;

		case StringID::SUBTITLE_AIRPLAY2:
			return "Buffered audio from iOS 11, macOS 10.13 and newer. AirPlay 1 always works"s;

		case StringID::SUBTITLE_AIRPLAY2_UNAVAILABLE:
			return "Not available in this build (FFmpeg is missing)"s;

		case StringID::SUBTITLE_DNS_SD:
			return "How the receiver announces itself on the network"s;

		case StringID::SUBTITLE_SOUND_DEVICE:
			return "Where the sound comes out"s;

		case StringID::SUBTITLE_START_BUFFER:
			return "How much audio is buffered before playback starts"s;

		case StringID::LABEL_LATENCY_MODE:
			return "Mode"s;

		case StringID::LABEL_SMTC:
			return "Windows media overlay"s;

		case StringID::SUBTITLE_SMTC:
			return "The track and the controls in the volume overlay and on the lock screen"s;

		case StringID::SUBTITLE_TRAY_ICON:
			return "Closing the window keeps Sonora Play running in the tray"s;

		case StringID::SUBTITLE_TRAY_TRACK_INFO:
			return "A notification with each new track while the window is hidden"s;

		case StringID::LABEL_THEME:
			return "Theme"s;

		case StringID::THEME_SYSTEM:
			return "System"s;

		case StringID::THEME_LIGHT:
			return "Light"s;

		case StringID::THEME_DARK:
			return "Dark"s;

		case StringID::SUBTITLE_THEME:
			return "Light, dark or like Windows"s;

		case StringID::SUBTITLE_KEEP_STICKY:
			return "The main window stays above other windows"s;

		case StringID::LABEL_SPIN_RECORD:
			return "Spin the record"s;

		case StringID::SUBTITLE_SPIN_RECORD:
			return "The record turns while music is playing"s;

		case StringID::LABEL_MINI_PLAYER:
			return "Mini player"s;

		case StringID::SUBTITLE_MINI_PLAYER:
			return "A small player in a corner of the screen, above all windows"s;

		case StringID::LABEL_MINI_CORNER:
			return "Corner"s;

		case StringID::SUBTITLE_MINI_CORNER:
			return "You can also drag the mini player into another corner"s;

		case StringID::CORNER_TOP_LEFT:
			return "Top left"s;

		case StringID::CORNER_TOP_RIGHT:
			return "Top right"s;

		case StringID::CORNER_BOTTOM_LEFT:
			return "Bottom left"s;

		case StringID::CORNER_BOTTOM_RIGHT:
			return "Bottom right"s;

		case StringID::LABEL_MINI_WHEN:
			return "Show by itself"s;

		case StringID::SUBTITLE_MINI_WHEN:
			return "While a device is connected"s;

		case StringID::MINI_WHEN_MINIMIZED:
			return "When the main window is minimized"s;

		case StringID::MINI_WHEN_ALWAYS:
			return "Always"s;

		case StringID::MINI_WHEN_MANUALLY:
			return "Never, only with the button"s;

		case StringID::SUBTITLE_AUTOSTART:
			return "Starts in the tray after you sign in"s;

		case StringID::SUBTITLE_START_MINIMIZED:
			return "Starts without opening the window"s;

		case StringID::SUBTITLE_CHECK_UPDATES:
			return "A notification when a new version is out"s;

		case StringID::SUBTITLE_LANGUAGE:
			return "Takes effect after a restart"s;

		case StringID::SUBTITLE_LOG_TO_FILE:
			return "Helps to find problems"s;

		case StringID::LABEL_LOG_FOLDER:
			return "Log file"s;

		case StringID::SUBTITLE_LOG_FOLDER:
			return "SonoraPlay.log in your user folder"s;

		case StringID::BUTTON_OPEN_FOLDER:
			return "Open folder"s;

		case StringID::SEARCH_PLACEHOLDER:
			return "Find a setting"s;

		case StringID::SEARCH_TITLE:
			return "Search"s;

		case StringID::SEARCH_FOUND:
			return "Found: %1"s;

		case StringID::SEARCH_NOTHING_FOUND:
			return "Nothing found. Try another word."s;

		case StringID::ABOUT_PROJECT_PAGE:
			return "Project page"s;

		case StringID::ABOUT_PROTOCOLS:
			return "Protocols"s;

		case StringID::ABOUT_PROTOCOLS_VALUE:
			return "AirPlay 1 and AirPlay 2"s;

		case StringID::ABOUT_BASED_ON:
			return "Based on"s;

		case StringID::SHOW_PASSWORD:
			return "Show password"s;

		case StringID::UNIT_MS:
			return "ms"s;

		case StringID::BUTTON_SETTINGS:
			return "Settings"s;

		case StringID::BUTTON_SOUND_EQ:
			return "Sound and equalizer"s;

		case StringID::BUTTON_MINI_PLAYER:
			return "Mini player"s;

		case StringID::MINI_OPEN:
			return "Open Sonora Play"s;

		case StringID::MINI_HIDE:
			return "Hide the mini player"s;

		case StringID::ACCESSIBLE_RECORD:
			return "Record"s;

		}
		throw runtime_error("undefined string-id");
	}
}
