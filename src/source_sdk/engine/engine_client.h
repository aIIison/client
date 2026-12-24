#pragma once

#include "interface.h"
#include "virtual.h"

namespace p2sr::sdk {

	class INetChannelInfo;

	// VEngineClient015: the screen's size, the players, key bindings, the level, demos and console commands. Portal 2
	// has one slot more than the Alien Swarm SDK between IsDrawingLoadingImage and GetLevelName, and one fewer again
	// before ExecuteClientCmd (docs/re/engine_events.md).
	class IVEngineClient final : public Interface {
	public:
		static constexpr const char* version{ "VEngineClient015" };

		// the engine's ButtonCode_t count: Key_BindingForKey answers null for a code at or past it
		// (docs/re/engine_events.md).
		static constexpr int BUTTON_CODE_COUNT{ 0x2a3 };

		// the whole of GetMouseDelta, up to its jump into the launcher (docs/re/raw_mouse.md).
		static constexpr const char* get_mouse_delta_code{
		    "A1 ? ? ? ? 0F B6 4C 24 10 8B 10 89 44 24 04 89 4C 24 10 FF 62 54" };

		union {
			Virtual< void( int& width, int& height ), 5 > GetScreenSize;

			// fills info, which is player_info_size bytes (docs/re/engine_events.md). false for a player that isn't
			// there.
			Virtual< bool( int player, void* info ), 8 > GetPlayerInfo;

			Virtual< bool( ), 11 > Con_IsVisible;
			Virtual< int( ), 12 >  GetLocalPlayer;

			// the active splitscreen slot's view angles (pitch, yaw, roll), as three floats. the ones set are each
			// brought into -180..180, and NaNs are refused (docs/re/engine_events.md).
			Virtual< void( float* angles ), 18 >       GetViewAngles;
			Virtual< void( const float* angles ), 19 > SetViewAngles;

			Virtual< int( ), 20 > GetMaxClients;

			// the command bound to a key code (ButtonCode_t), the engine's own string; null when nothing is bound.
			Virtual< const char*( int code ), 22 > Key_BindingForKey;

			Virtual< bool( ), 25 > IsInGame;
			Virtual< bool( ), 26 > IsConnected;
			Virtual< bool( ), 27 > IsDrawingLoadingImage;

			// the game folder the engine runs, where a relative demo name is recorded to: com_gamedir, which is
			// <Portal 2>/portal2 or what -game named (docs/re/engine_events.md).
			Virtual< const char*( ), 35 > GetGameDirectory;

			// the main view's world-to-screen matrix (a VMatrix, 16 floats in rows).
			Virtual< const float*( ), 37 > WorldToScreenMatrix;

			// the map's file name without "maps/" and ".bsp"; empty when not connected.
			Virtual< const char*( ), 53 > GetLevelNameShort;

			// the channel to the server; null while not connected. a host's own is the loopback (docs/re/coop.md,
			// "Connection quality").
			Virtual< INetChannelInfo*( ), 74 > GetNetChannelInfo;

			Virtual< bool( ), 78 > IsPlayingDemo;
			Virtual< bool( ), 79 > IsRecordingDemo;

			// the playing demo's tick, counted as its file counts them: the engine's tick since playback started
			// (docs/re/demo_playback.md, "Starting a demo aligned").
			Virtual< int( ), 82 > GetDemoPlaybackTick;

			Virtual< bool( ), 86 >                      IsPaused;
			Virtual< void( const char* command ), 104 > ExecuteClientCmd;

			// queues a command line for the engine's own point in the frame, as if typed into the console
			// (docs/re/test_mode.md).
			Virtual< void( const char* command ), 108 > ClientCmd_Unrestricted;

			// the split-screen player the engine acts for on this thread. setting one, clamped to the players there
			// are, returns the one before (docs/re/engine_events.md).
			Virtual< int( ), 127 >          GetActiveSplitScreenPlayerSlot;
			Virtual< int( int slot ), 128 > SetActiveSplitScreenPlayerSlot;
			Virtual< bool( ), 132 >         IsSplitScreenActive;

			// the mouse's counts since the last read, which the client asks for on Linux only. ignore_next is set when
			// the game throws them away (docs/re/raw_mouse.md).
			Virtual< void( int* x, int* y, bool ignore_next ), linux_only, on_linux( 161 ) > GetMouseDelta;
		};
	};
	static_assert( sizeof( IVEngineClient ) == 1, "nothing may stand before a Virtual" );

}
