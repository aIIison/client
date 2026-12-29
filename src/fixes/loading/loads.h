#pragma once

#include "events.h"
#include "feature.h"
#include "loading/load_trace.h"
#include "tier1/convar.h"

namespace p2sr {

	// every load's phases, for p2sr_loads and the load benchmark: tells the trace what the game does.
	class Loads : public SelfAdding< Loads, Component > {
	public:
		Loads( );

		void install( ) override;

		void on_frame( const frame_event_t& event );
		void on_map_loaded( const map_loaded_event_t& event );
		void on_level_end( const level_end_event_t& event );
		void on_level_start( const level_start_event_t& event );
		void on_cm_timer_start( const cm_timer_start_event_t& event );

	private:
		// p2sr_loads [last|mark|clear].
		static void command( const sdk::CCommand& command );

		LoadTrace m_trace;
	};

}
