#pragma once

#include "interface.h"
#include "virtual.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	class INetChannelInfo;

	inline constexpr std::size_t MAX_PLAYER_NAME_LENGTH{ 32 };

	// what the server tells of each player (cdll_int.h; docs/re/engine_events.md). Portal 2 has the Steam ID in front.
	struct player_info_t {
		alignas( 8 ) std::uint64_t xuid;
		char          name[ MAX_PLAYER_NAME_LENGTH ];
		std::int32_t  userID;
		char          guid[ 33 ];
		std::uint32_t friendsID;  // the Steam account; 0 for a bot
		char          friendsName[ MAX_PLAYER_NAME_LENGTH ];
		bool          fakeplayer;
		bool          ishltv;
		std::uint32_t customFiles[ 4 ];
		std::uint8_t  filesDownloaded;
	};

	static_assert( offsetof( player_info_t, name ) == 8, "player_info_t ABI changed" );
	static_assert( offsetof( player_info_t, userID ) == 40, "player_info_t ABI changed" );
	static_assert( offsetof( player_info_t, friendsID ) == 80, "player_info_t ABI changed" );
	static_assert( sizeof( player_info_t ) == 0x90, "player_info_t ABI changed" );

	// VEngineClient015: the screen's size, the players, key bindings, the level, demos and console commands. Portal 2
	// has one slot more than the Alien Swarm SDK between IsDrawingLoadingImage and GetLevelName, and one fewer again
	// before ExecuteClientCmd (docs/re/engine_events.md).
	class IVEngineClient final : public Interface {
	public:
		static constexpr const char* version{ "VEngineClient015" };

		union {
			Virtual< void( int& width, int& height ), 5 > GetScreenSize;

			// queues a command line of the client's own code. what the client doesn't know goes on to the server.
			Virtual< void( const char* command ), 7 > ClientCmd;

			// false for a player that isn't there.
			Virtual< bool( int player, player_info_t* info ), 8 > GetPlayerInfo;

			Virtual< bool( ), 11 > Con_IsVisible;
			Virtual< int( ), 12 >  GetLocalPlayer;

			// the active splitscreen slot's view angles (pitch, yaw, roll), as three floats. the ones set are each
			// brought into -180..180, and NaNs are refused (docs/re/engine_events.md).
			Virtual< void( float* angles ), 18 >       GetViewAngles;
			Virtual< void( const float* angles ), 19 > SetViewAngles;

			Virtual< int( ), 20 > GetMaxClients;

			// the command bound to a key code (inputsystem/button_code.h), the engine's own string. null when nothing is
			// bound, and for a code from BUTTON_CODE_COUNT on (docs/re/engine_events.md).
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

			Virtual< bool( ), 86 > IsPaused;

			// the language Steam runs the game in, such as "english" (docs/re/subtitles.md).
			Virtual< void( char* dest, int destlen ), 93 > GetUILanguage;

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
			Virtual< void( int* x, int* y, bool ignore_next ), linux_only, 161 > GetMouseDelta;
		};
	};
	static_assert( sizeof( IVEngineClient ) == 1, "nothing may stand before a Virtual" );

}
