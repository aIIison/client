#pragma once

#include "game_modules.h"
#include "global.h"
#include "interface.h"
#include "signature.h"
#include "virtual.h"

// the engine's demo recorder and player (docs/re/engine_events.md, docs/re/demo_playback.md).
namespace p2sr::sdk {

	class CDemoRecorder final : public Interface {
	public:
		union {
			Virtual< int( ), 1 >                                                      GetRecordingTick;
			Virtual< int( const char* name, bool continuously ), 2 >                  StartRecording;
			Virtual< void( int state ), 3 >                                           SetSignonState;
			Virtual< bool( ), 4 >                                                     IsRecording;
			Virtual< void( ), 7 >                                                     StopRecording;
			Virtual< void( int callback, const void* data, unsigned long size ), 14 > RecordCustomData;
		};
	};
	static_assert( sizeof( CDemoRecorder ) == 1, "nothing may stand before a Virtual" );

	// what it reads a demo with.
	class CDemoFile;

	class CDemoPlayer final : public Interface {
	public:
		// each a slot later on Linux, after GCC's second destructor.
		union {
			Virtual< bool( ), 9, on_linux( 10 ) > IsSkipping;

			// what every demo_gototick ends in.
			Virtual< void( int tick, bool relative, bool pause ), 14, on_linux( 15 ) > SkipToTick;
		};

		// in its ReadPacket: where that has CDemoFile::ReadConsoleCommand read a console command.
		static constexpr Signature read_console_command_call{
		    engine, "68 FE 04 00 00 68 ? ? ? ? 8D 4D 90 E8 ? ? ? ? 8D 4F 04 [1: E8 ? ? ? ?] 8B 0D",
		    on_linux( "68 FE 04 00 00 68 ? ? ? ? 56 E8 ? ? ? ? 58 FF B5 ? ? ? ? [1: E8 ? ? ? ?] 89 C7 A1" ) };

		// and where it calls GetBaseLocalClient at the demo's own end (dem_stop), to disconnect each split-screen slot.
		// never for stopdemo or a disconnect.
		static constexpr Signature end_call{
		    engine, "56 68 F6 04 00 00 68 ? ? ? ? 8D 4D A0 E8 ? ? ? ? [1: E8 ? ? ? ?]",
		    on_linux( "68 F6 04 00 00 68 ? ? ? ? 56 E8 ? ? ? ? 83 C4 10 [1: E8 ? ? ? ?] 8B 10" ) };
	};
	static_assert( sizeof( CDemoPlayer ) == 1, "nothing may stand before a Virtual" );

	// CClientState::Disconnect, which stops the player [1: ] and the recorder [2: ].
	inline constexpr Signature stop_demos{
	    engine,
	    "55 8B EC 53 8B 5D 08 56 53 8B F1 E8 ? ? ? ? 80 7E 14 00 0F 85 ? ? ? ? F6 05 ? ? ? ? 01 75 ? 83 0D ? ? ? ? 01 "
	    "68 ? ? ? ? B9 ? ? ? ? E8 ? ? ? ? 8B 0D ? ? ? ? 8B 01 8B 50 04 6A 00 FF D2 8B 0D [1: ? ? ? ?] 8B 01 8B 50 40 "
	    "FF D2 8B 0D [2: ? ? ? ?] 8B 01 8B 50 1C FF D2",
	    on_linux( "55 89 E5 56 8B 75 0C 53 8B 5D 08 83 EC 08 89 F0 0F B6 C0 50 53 E8 ? ? ? ? 83 C4 10 80 7B 14 00 74 "
	              "0D 8D 65 F8 5B 5E 5D C3 8D B6 00 00 00 00 0F B6 05 ? ? ? ? 84 C0 0F 84 ? ? ? ? A1 ? ? ? ? 83 EC 08 "
	              "8B 10 6A 00 50 FF 52 08 A1 [1: ? ? ? ?] 8B 10 89 04 24 FF 52 44 A1 [2: ? ? ? ?] 8B 10 89 04 24 FF "
	              "52 1C" ) };
	inline constexpr Global< CDemoPlayer* >   demoplayer{ stop_demos.mark( 1 ) };
	inline constexpr Global< CDemoRecorder* > demorecorder{ stop_demos.mark( 2 ) };

}
