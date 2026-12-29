#pragma once

#include "function.h"
#include "game_modules.h"
#include "global.h"
#include "interface.h"
#include "signature.h"
#include "virtual.h"

// the engine's demo recorder and player (docs/re/engine_events.md, docs/re/demo_playback.md).
namespace p2sr::sdk {

	// what the recorder writes a demo with, and the player reads one with.
	class CDemoFile {
	public:
		// opening one says nothing of it when that fails: only this does.
		static inline Method< bool( CDemoFile* file ) > IsOpen{
		    engine,
		    "83 B9 34 05 00",
		    "8B 44 24 04 8B 80 34 05 00 00 85 C0 74 12 8B 10 89 44 24 04 FF 62 10",
		};
	};

	class CDemoRecorder final : public Interface {
	public:
		union {
			Virtual< CDemoFile*( ), 0 >                                               GetDemoFile;
			Virtual< int( ), 1 >                                                      GetRecordingTick;
			Virtual< int( const char* name, bool continuously ), 2 >                  StartRecording;
			Virtual< void( int state ), 3 >                                           SetSignonState;
			Virtual< bool( ), 4 >                                                     IsRecording;
			Virtual< void( ), 7 >                                                     StopRecording;

			// the console calls it for each command that ran, also while nothing records; not for FCVAR_DONTRECORD.
			Virtual< void( const char* command ), 8 >                                 RecordCommand;
			Virtual< void( int callback, const void* data, unsigned long size ), 14 > RecordCustomData;
		};
	};
	static_assert( sizeof( CDemoRecorder ) == 1, "nothing may stand before a Virtual" );

	class CDemoPlayer final : public Interface {
	public:
		using VirtualDtor::Virtual;

		union {
			Virtual< bool( ), 9 > IsSkipping;

			// what every demo_gototick ends in.
			Virtual< void( int tick, bool relative, bool pause ), 14 > SkipToTick;
		};

		// in its ReadPacket: where that has CDemoFile::ReadConsoleCommand read a console command.
		static constexpr Signature read_console_command_call{
		    engine,
		    "90 E8 ? ? ? ? 8D 4F 04 [1: E8 ? ? ? ?]",
		    "56 E8 ? ? ? ? 58 FF B5 ? ? ? ? [1: E8 ? ? ? ?] 89 C7",
		};

		// and where it calls GetBaseLocalClient at the demo's own end (dem_stop), to disconnect each split-screen slot.
		// never for stopdemo or a disconnect.
		static constexpr Signature end_call{
		    engine,
		    "00 68 ? ? ? ? 8D 4D A0 E8 ? ? ? ? [1: E8 ? ? ? ?]",
		    "00 00 68 ? ? ? ? 56 E8 ? ? ? ? 83 C4 10 [1: E8 ? ? ? ?]",
		};
	};
	static_assert( sizeof( CDemoPlayer ) == 1, "nothing may stand before a Virtual" );

	// CClientState::Disconnect, which stops the player [1: ] and the recorder [2: ].
	inline constexpr Signature stop_demos{
	    engine,
	    "[1: ? ? ? ?] 8B 01 8B 50 40 FF D2 8B 0D [2: ? ? ? ?]",
	    "A1 [1: ? ? ? ?] 8B 10 89 04 24 FF 52 44 A1 [2: ? ? ? ?]",
	};

	inline constexpr Global< CDemoPlayer* >   demoplayer{ stop_demos.mark( 1 ) };
	inline constexpr Global< CDemoRecorder* > demorecorder{ stop_demos.mark( 2 ) };

}
