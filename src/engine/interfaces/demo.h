#pragma once

#include "engine_signatures.h"
#include "interface.h"

namespace p2sr::sdk {

	// the engine's demo recorder and player. each compiler gives them its own slots (docs/re/engine_events.md,
	// docs/re/demo_playback.md).
	class CDemoRecorder final : public Interface {
	public:
		int GetRecordingTick( ) {
			return call_virtual< int >( this,
			                            game::portal2_engine_signatures( ).demo_recorder_get_recording_tick_slot );
		}

		void StartRecording( const char* name, bool continuously ) {
			call_virtual< int, const char*, bool >(
			    this, game::portal2_engine_signatures( ).demo_recorder_start_recording_slot, name, continuously );
		}

		bool IsRecording( ) {
			return call_virtual< bool >( this, game::portal2_engine_signatures( ).demo_recorder_is_recording_slot );
		}

		void StopRecording( ) {
			call_virtual< void >( this, game::portal2_engine_signatures( ).demo_recorder_stop_recording_slot );
		}

		void** StartRecordingSlot( ) noexcept {
			return method_slot( game::portal2_engine_signatures( ).demo_recorder_start_recording_slot );
		}

		void** StopRecordingSlot( ) noexcept {
			return method_slot( game::portal2_engine_signatures( ).demo_recorder_stop_recording_slot );
		}

		void** SetSignonStateSlot( ) noexcept {
			return method_slot( game::portal2_engine_signatures( ).demo_recorder_set_signon_state_slot );
		}
	};

	class CDemoPlayer final : public Interface {
	public:
		bool IsSkipping( ) {
			return call_virtual< bool >( this, game::portal2_engine_signatures( ).demo_player_is_skipping_slot );
		}

		void** SkipToTickSlot( ) noexcept {
			return method_slot( game::portal2_engine_signatures( ).demo_player_skip_to_tick_slot );
		}
	};

}
