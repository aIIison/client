#pragma once

#include "game_modules.h"
#include "interface.h"
#include "signature.h"
#include "virtual.h"

namespace p2sr::sdk {

	struct ClientClass;

	// ScoreboardTempUpdate's type: its place in the game's RegisterUserMessages, which server and client share.
	inline constexpr int scoreboard_message{ 60 };

	// the stages of a frame that FrameStageNotify tells of, each as it begins (the public SDK's ClientFrameStage_t).
	inline constexpr int frame_start{ 0 };
	inline constexpr int frame_net_update_start{ 1 };
	inline constexpr int frame_net_update_end{ 4 };
	inline constexpr int frame_render_start{ 5 };
	inline constexpr int frame_render_end{ 6 };

	// VClient016: what the engine tells the client, on a host and on a guest: its entities' stages, its levels
	// and the messages the server sends.
	class IBaseClientDLL final : public Interface {
	public:
		static constexpr const char* version{ "VClient016" };

		// Portal 2 has one slot more than the Alien Swarm SDK after Connect, and another before FrameStageNotify
		// (docs/re/engine_events.md).
		union {
			Virtual< void( ), 4 > Shutdown;
			Virtual< void( ), 6 > LevelInitPostEntity;
			Virtual< void( ), 7 > LevelShutdown;

			// the head of the client's list of networked classes.
			Virtual< ClientClass*( ), 8 > GetAllClasses;

			Virtual< void( bool active ), 11 > HudUpdate;

			// lets go of every held button, and the mouse starts afresh (docs/re/savestates.md).
			Virtual< void( ), 18 > IN_ClearStates;

			Virtual< void( int stage ), 35 > FrameStageNotify;

			// every user message the server sends reaches the client here (docs/re/coop.md). data is a bf_read.
			Virtual< bool( int type, void* data ), 36 > DispatchUserMessage;

			// what the engine's record command asks the client first (docs/re/engine_events.md, "Recording a demo to a
			// path"). false, with the reason in error, when the client won't record now.
			Virtual< bool( char* error, int size ), 50 > CanRecordDemo;
			Virtual< void( const char* name ), 51 >      OnDemoRecordStart;
		};

		// HudUpdate's code, which reads the client's global variables: 1 is the pointer to them.
		static constexpr Signature hud_update_globals{
		    client, "55 8B EC 83 EC 24 A1 [1: ? ? ? ?] F3 0F 10 40 10 53 56",
		    on_linux( "55 89 E5 57 56 53 83 EC 3C A1 [1: ? ? ? ?] 0F B6 7D 0C F3 0F 10 48 10" ) };
	};
	static_assert( sizeof( IBaseClientDLL ) == 1, "nothing may stand before a Virtual" );

}
