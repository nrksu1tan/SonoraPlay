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

		case StringID::EQ_PRESET_ROCK:
			return "Rock"s;

		case StringID::EQ_PRESET_POP:
			return "Pop"s;

		case StringID::EQ_PRESET_ELECTRONIC:
			return "Electronic"s;

		case StringID::EQ_PRESET_HIPHOP:
			return "Hip-hop"s;

		case StringID::EQ_PRESET_JAZZ:
			return "Jazz"s;

		case StringID::EQ_PRESET_CLASSICAL:
			return "Classical"s;

		case StringID::EQ_PRESET_ACOUSTIC:
			return "Acoustic"s;

		case StringID::EQ_PRESET_SPEECH:
			return "Speech and podcasts"s;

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
			return "Makes everything quieter or louder. It can't distort: what is too much is taken off automatically"s;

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
			return "iPhone, iPad and Mac connect via AirPlay 2, older devices via AirPlay 1"s;

		case StringID::SUBTITLE_AIRPLAY2_UNAVAILABLE:
			return "Not available in this build (FFmpeg is missing)"s;

		case StringID::LABEL_AIRPLAY_MODE:
			return "AirPlay mode"s;

		case StringID::AIRPLAY_MODE_ALL:
			return "AirPlay 1 only"s;

		case StringID::SUBTITLE_AIRPLAY_ALL:
			return "Every device connects via the old AirPlay 1"s;

		case StringID::SCOPE_ALL_SOUND:
			return "all sound"s;

		case StringID::SCOPE_ONE_APP:
			return "one app"s;

		case StringID::TOOLTIP_SCOPE_ALL_SOUND:
			return "The device sends all of its sound"s;

		case StringID::TOOLTIP_SCOPE_ONE_APP:
			return "The device sends the sound of one app only, its other sounds stay on the device. The device chooses this by itself."s;

		case StringID::INSTANCE_NOT_RESPONDING:
			return "Sonora Play is running already, but it doesn't respond.\nEnd it in Task Manager, then start Sonora Play again."s;

		case StringID::NOTICE_EXCLUSIVE_REFUSED:
			return "Exclusive mode doesn't work on \"%1\". Sonora Play plays there through the Windows mixer and doesn't try again: each attempt interrupts the sound of other apps."s;

		case StringID::SUBTITLE_EXCLUSIVE_REFUSED:
			return "Doesn't work on \"%1\": the sound goes through the Windows mixer there"s;

		case StringID::SUBTITLE_PREAMP_AUTO:
			return "Lowered by %1 dB automatically, so that the raised bands don't distort"s;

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
			return "New versions are installed with one click"s;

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

		case StringID::HELP_MORE:
			return "More about %1"s;

		case StringID::HELP_AIRPLAY_NAME:
			return "The name you pick on your iPhone, iPad or Mac in the AirPlay list. Give each receiver at home its own name, e.g. \"Living room\". Changing it restarts the receiver: a running playback stops, then connect again."s;

		case StringID::HELP_REQUIRE_PASSWORD:
			return "Only devices that know the password can play, e.g. in a shared flat or an office. AirPlay 2 does not work with a password: while one is set, devices connect via AirPlay 1."s;

		case StringID::HELP_PASSWORD:
			return "The device asks for it the first time it connects. It is stored encrypted with your Windows account and never leaves this PC."s;

		case StringID::HELP_AIRPLAY2:
			return "AirPlay 2: iPhone, iPad and Mac with iOS 11, macOS 10.13 or newer connect via AirPlay 2, everything older via AirPlay 1. The sound arrives ahead of time, so a weak Wi-Fi causes fewer dropouts, and this PC can play together with other AirPlay 2 speakers. AirPlay 1 only: every device uses the old protocol. Try it if something doesn't play with AirPlay 2. After switching, the receiver restarts and the iPhone finds it again in a few seconds."s;

		case StringID::HELP_DNS_SD:
			return "How the receiver makes itself known on the network, so that it shows up in the AirPlay list. \"System\" uses the service built into Windows, \"Apple Bonjour\" the Bonjour service, if it is installed (e.g. with iTunes). If the receiver doesn't show up on your iPhone, try the other one. Changing it restarts the receiver."s;

		case StringID::HELP_SOUND_DEVICE:
			return "\"Windows default device\" follows the output chosen in Windows, also when it changes (e.g. headphones plugged in). Pick a device to always play there. A running playback is interrupted briefly to switch."s;

		case StringID::HELP_EXCLUSIVE:
			return "Sonora Play takes the device for itself and sends the audio unchanged, past the Windows mixer (bit-perfect). Other apps can't play through this device meanwhile, and the Windows volume and sound effects don't apply. Worth it with a good external DAC; otherwise leave it off."s;

		case StringID::HELP_LATENCY:
			return "How much audio is kept in reserve. \"Minimal\": play, pause and volume react fastest, but a weak Wi-Fi can cause dropouts. \"Stable\": more reserve, fewer dropouts, a slower reaction. \"Balanced\" suits most networks. Applies from the next connection; a running playback is interrupted for that."s;

		case StringID::HELP_START_BUFFER:
			return "With \"Custom\": how many milliseconds of audio are collected before the playback starts. More: a safer start on a busy network, but it starts later."s;

		case StringID::HELP_NORMALIZE:
			return "Evens out the loudness of quiet and loud tracks, so you don't have to reach for the volume between songs. It changes the dynamics a little: for careful listening leave it off."s;

		case StringID::HELP_CROSSFEED:
			return "For headphones: mixes a little of each channel into the other, as it happens with speakers in a room. Strictly separated stereo (e.g. old recordings) then doesn't sound \"inside the head\". With speakers, leave it off."s;

		case StringID::HELP_EQUALIZER:
			return "Raises or lowers 10 frequency bands, from the deep bass (31 Hz) to the air (16 kHz). It works on everything Sonora Play plays, the sound of other apps stays as it is. Changes are heard right away. The curve shows how the equalizer really changes the sound. A double click on a band puts it back to 0 dB."s;

		case StringID::HELP_EQ_PRESET:
			return "Ready-made settings for the bands. Moving a band yourself switches to \"Custom\", which is kept. \"Reset\" puts all bands back to 0 dB."s;

		case StringID::HELP_PREAMP:
			return "The level of everything the equalizer plays. Raised bands could make the sound louder than the maximum, which would distort it, so Sonora Play lowers the level by itself, exactly as far as it takes; how far is written below this setting. If the sound got quieter with the equalizer, turn the volume up on the device or in Windows."s;

		case StringID::HELP_MEDIA_CONTROLS:
			return "The buttons of Sonora Play and the media keys of your keyboard (play/pause, next, previous, volume) control the playback on your iPhone. Switched off, the buttons are inactive and the keys are left to Windows."s;

		case StringID::HELP_SMTC:
			return "Shows the track and the album art in the Windows media overlay (next to the volume) and on the lock screen, with play/pause and skip. The media keys then go through Windows."s;

		case StringID::HELP_TRAY_ICON:
			return "With the icon, closing the window keeps Sonora Play running in the tray: your iPhone still finds the receiver. Without it, closing the window quits Sonora Play."s;

		case StringID::HELP_TRAY_TRACK_INFO:
			return "While the window is hidden, a notification shows each new track with its cover. The track is also shown when you point at the tray icon."s;

		case StringID::HELP_THEME:
			return "\"System\" follows the light or dark mode of Windows and changes along with it. Light and dark keep their look regardless of Windows."s;

		case StringID::HELP_KEEP_STICKY:
			return "The main window stays above other windows, also when you work in another app."s;

		case StringID::HELP_SPIN_RECORD:
			return "The record in the main window turns while music is playing. It stands still when Windows animations are switched off or the window is minimized. Switch it off if the motion distracts you."s;

		case StringID::HELP_TRACK_INFO:
			return "Title, artist, album and cover, as your iPhone sends them. Switched off, only the name of the device is shown and Sonora Play doesn't ask for the track at all. Switching it on again may restart the receiver."s;

		case StringID::HELP_CONNECTION_DETAILS:
			return "A line below the track with the codec and the format, e.g. \"ALAC 44.1 kHz · 16-bit\" (lossless) or \"AAC 44.1 kHz\". Point at it for all details: protocol, encryption, latency, output mode."s;

		case StringID::HELP_MINI_PLAYER:
			return "A small player in a corner of the screen, always above other windows: the track, its cover and the buttons. Drag it into another corner, double-click it to open the main window, right-click it to hide it."s;

		case StringID::HELP_MINI_CORNER:
			return "Where the mini player sits. It keeps a little distance to the edges and the taskbar, also when the screens change."s;

		case StringID::HELP_MINI_WHEN:
			return "\"When the main window is minimized\": it appears as soon as the window is minimized or hidden in the tray while a device is playing. \"Always\": as long as a device is connected. \"Never\": only with the button \"Mini player\" in the main window or the tray menu."s;

		case StringID::HELP_AUTOSTART:
			return "Sonora Play starts in the tray when you sign in to Windows, without opening its window, so your iPhone finds the receiver right away."s;

		case StringID::HELP_START_MINIMIZED:
			return "When you start Sonora Play yourself, it goes straight to the tray (or to the taskbar, without a tray icon)."s;

		case StringID::HELP_CHECK_UPDATES:
			return "Once a day Sonora Play asks github.com for the latest release. A new version is downloaded in the background and checked (its checksum and signature), then one click installs it and Sonora Play starts again. Nothing is installed without your click, and nothing about you or this PC is sent."s;

		case StringID::HELP_LANGUAGE:
			return "\"Automatic\" follows the display language of Windows. Missing translations are shown in English. The new language is used after Sonora Play is restarted."s;

		case StringID::HELP_LOG_TO_FILE:
			return "Writes what happens (connections, formats, errors) to SonoraPlay.log in your user folder. It helps to find the cause of a problem, e.g. for a bug report. The file is limited to a few hundred kilobytes."s;

		case StringID::HELP_LOG_FOLDER:
			return "Opens the folder with SonoraPlay.log in Explorer. Attach the file to a bug report on GitHub."s;

		case StringID::SUBTITLE_EXCLUSIVE:
			return "Bit-perfect, past the Windows mixer"s;

		case StringID::ABOUT_AUTHOR:
			return "Author"s;

		case StringID::BUTTON_UPDATE:
			return "Update"s;


		case StringID::UPDATE_RELEASE_NOTES:
			return "What's new"s;



		case StringID::UPDATE_DOWNLOADING:
			return "Downloading Sonora Play %1…"s;

		case StringID::UPDATE_INSTALLING:
			return "Allow the installation when Windows asks."s;

		case StringID::UPDATE_DOWNLOAD_FAILED:
			return "The update couldn't be downloaded. Check your internet connection, or get it from the release page."s;

		case StringID::UPDATE_CHECKSUM_FAILED:
			return "The downloaded file is damaged: its checksum doesn't match. Nothing was installed. Please try again."s;

		case StringID::UPDATE_NOT_INSTALLED:
			return "The update wasn't installed: Windows didn't allow it, or the installer couldn't start."s;

		case StringID::MENU_UPDATE_TO:
			return "Update to %1"s;

		case StringID::UPDATE_DONE:
			return "Sonora Play has been updated to %1."s;

		case StringID::UPDATE_SIGNATURE_FAILED:
			return "The update isn't signed by the publisher of Sonora Play. Nothing was installed."s;

		case StringID::UPDATE_BANNER_TEXT:
			return "Sonora Play %1 is out (you have %2). It's downloaded in the background and installed when no music plays."s;

		case StringID::UPDATE_WAITING:
			return "Sonora Play %1 is ready. It installs as soon as the music stops, then Sonora Play starts again by itself."s;

		case StringID::BUTTON_REMIND_LATER:
			return "Remind me later"s;

		case StringID::BUTTON_SKIP_VERSION:
			return "Skip this version"s;

		case StringID::BUTTON_INSTALL_NOW:
			return "Install now"s;

		case StringID::GROUP_HELP:
			return "Help and feedback"s;

		case StringID::REPORT_PROBLEM:
			return "Report a problem"s;

		case StringID::REPORT_PROBLEM_SUBTITLE:
			return "Opens an issue on GitHub, with the version and the system details"s;

		case StringID::SUGGEST_IDEA:
			return "Suggest an idea"s;

		case StringID::SUGGEST_IDEA_SUBTITLE:
			return "What should Sonora Play learn next?"s;

		case StringID::WHATS_NEW_SUBTITLE:
			return "The changes in version %1"s;

		case StringID::STAR_PROJECT:
			return "Star Sonora Play on GitHub"s;

		case StringID::STAR_PROJECT_SUBTITLE:
			return "It helps others find it"s;

		case StringID::ABOUT_BY:
			return "By %1"s;

		case StringID::REPORT_INTRO:
			return "Describe what happened. GitHub opens with the issue filled in, and you can check it before sending."s;

		case StringID::REPORT_WHAT:
			return "What happened?"s;

		case StringID::REPORT_WHAT_PLACEHOLDER:
			return "For example: after a pause of a few minutes, the sound doesn't come back"s;

		case StringID::REPORT_DEVICE:
			return "Sending device and app"s;

		case StringID::REPORT_DEVICE_PLACEHOLDER:
			return "For example: iPhone 15, iOS 18.2, Apple Music"s;

		case StringID::REPORT_SYSTEM:
			return "Add the details of Sonora Play and Windows"s;

		case StringID::REPORT_SYSTEM_HINT:
			return "Versions and settings, nothing personal."s;

		case StringID::REPORT_LOG_ON:
			return "The detailed log is on. Attach SonoraPlay.log from this folder to the issue."s;

		case StringID::BUTTON_OPEN_GITHUB:
			return "Open on GitHub"s;

		case StringID::BUTTON_COPY:
			return "Copy"s;

		case StringID::REPORT_COPIED:
			return "Copied"s;

		case StringID::STATUS_PAUSED:
			return "Paused"s;

		case StringID::REPORT_KIND:
			return "What's wrong?"s;

		case StringID::KIND_NOT_FOUND:
			return "Not in the AirPlay list"s;

		case StringID::KIND_NO_SOUND:
			return "No sound"s;

		case StringID::KIND_STUTTER:
			return "Sound stutters or drops"s;

		case StringID::KIND_VIDEO:
			return "Video or screen mirroring"s;

		case StringID::KIND_CONTROL:
			return "Pause and buttons"s;

		case StringID::KIND_CRASH:
			return "Closes or freezes"s;

		case StringID::KIND_OTHER:
			return "Something else"s;

		case StringID::TIP_NOT_FOUND:
			return "The network and Windows Firewall look fine. Check that the iPhone and this PC are on the same Wi-Fi, and turn Wi-Fi on the iPhone off and on again."s;

		case StringID::TIP_NO_SOUND:
			return "Check the output device and its volume in the sound settings of Sonora Play."s;

		case StringID::TIP_STUTTER:
			return "A longer latency usually helps: Settings > Sound > Latency. Wi-Fi far from the router stutters, too."s;

		case StringID::TIP_VIDEO:
			return "Sonora Play receives sound only: video and screen mirroring aren't supported. If the sound of a video app doesn't come here, try the other AirPlay mode in Settings > Receiver."s;

		case StringID::TIP_CONTROL:
			return "The buttons work while the iPhone is connected or paused. The log below shows what happened: keep it in the report."s;

		case StringID::BUTTON_FIX:
			return "Fix"s;

		case StringID::BUTTON_OPEN_SETTINGS:
			return "Open settings"s;

		case StringID::REPORT_LOG_LINES:
			return "And the last %1 lines of the log, without addresses and names."s;

		case StringID::REPORT_SHOW:
			return "Show"s;

		case StringID::REPORT_HIDE:
			return "Hide"s;

		case StringID::REPORT_CRASH_WHAT:
			return "Sonora Play closed with an error."s;

		case StringID::REPORT_CRASH_HINT:
			return "Attach the report file (.dmp) from this folder to the issue."s;

		case StringID::NOTICE_NOT_FOUND_TITLE:
			return "iPhone may not find Sonora Play"s;

		case StringID::NOTICE_PUBLIC_TEXT:
			return "This network is public in Windows, so Windows doesn't let AirPlay in. At home, make it private."s;

		case StringID::NOTICE_BLOCKED_TEXT:
			return "Windows Firewall blocks Sonora Play."s;

		case StringID::NOTICE_NO_RULE_TEXT:
			return "Windows Firewall has no permission for Sonora Play."s;

		case StringID::NOTICE_VPN_TEXT:
			return "A VPN is on (%1). If the iPhone doesn't find Sonora Play, turn it off."s;

		case StringID::NOTICE_NO_NETWORK_TEXT:
			return "This PC isn't connected to a network. Connect it to the same Wi-Fi as the iPhone."s;

		case StringID::BUTTON_MAKE_PRIVATE:
			return "Make it private"s;

		case StringID::NOTICE_FIX_FAILED:
			return "It couldn't be fixed: Windows didn't allow the change."s;

		case StringID::NOTICE_FIXED:
			return "Done. The iPhone can find Sonora Play now."s;

		case StringID::NOTICE_CRASH_TITLE:
			return "Sonora Play closed with an error last time"s;

		case StringID::NOTICE_CRASH_TEXT:
			return "A report has been saved. Send it, so the error gets fixed."s;

		case StringID::BUTTON_REPORT:
			return "Report"s;

		case StringID::NOTICE_CLOSE:
			return "Close"s;


		}
		throw runtime_error("undefined string-id");
	}
}
