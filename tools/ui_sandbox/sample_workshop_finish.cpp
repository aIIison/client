#include "sample_workshop_finish.h"

#include "run/run_mode.h"
#include "text.h"

#include <cstdio>

namespace p2sr::sandbox {
	namespace {
		// about a second at 60 fps.
		constexpr int reopen_frames = 60;

		constexpr const char* short_map{ "workshop/1789036384593120/gel_and_lasers" };
		constexpr const char* long_map{
		    "workshop/11265193750823940116/the_long_way_around_the_old_enrichment_center_part_two_final_v3" };

		// the attempt as the client would hand it over: 24.40 against a PB of 24.85, or what the state changes.
		workshop::result_t make_result( const std::string& state ) {
			const bool    cheated = state == "cheated";
			std::uint32_t cheats  = 1u << static_cast< std::uint32_t >( run_mode::reason_t::cheats );

			workshop::result_t result{ };
			copy_text( result.m_map, state == "long" ? long_map : short_map );
			result.m_ticks       = state == "slower" ? 1530 : 1464;
			result.m_previous_pb = state == "first" ? no_time : 1491;
			result.m_not_legal   = cheated ? cheats : 0;
			result.m_from_save   = state == "save";
			result.m_saved       = !cheated && !result.m_from_save;
			result.m_can_go_on   = state != "black";

			return result;
		}

		void next_is_away( void*, workshop::next_map_t& next ) {
			copy_text( next.m_note, "The next map isn't on this PC yet: Funnel Vision" );
		}
	}

	SampleWorkshopFinish::SampleWorkshopFinish( Ui& ui ) : m_ui( ui ) {
	}

	SampleWorkshopFinish::~SampleWorkshopFinish( ) {
		m_screen.remove( );
	}

	bool SampleWorkshopFinish::say( void* context, const char* text ) {
		// printed too, for a --timeline check of which keys acted.
		std::printf( "workshop finish: %s\n", text );
		static_cast< SampleWorkshopFinish* >( context )->m_ui.toast( text, toast_t::success );

		return true;
	}

	bool SampleWorkshopFinish::start( const std::string& state ) {
		workshop::finish_actions_t actions{ };
		actions.m_context = this;
		actions.m_restart = []( void* context ) { return say( context, "The map would restart now" ); };
		actions.m_leave   = []( void* context ) { return say( context, "The game would leave the map now" ); };

		if( state == "next" ) {
			actions.m_read_next = []( void*, workshop::next_map_t& next ) { next.m_here = true; };
			actions.m_next      = []( void* context ) { return say( context, "The next map would start now" ); };
		}

		if( state == "away" )
			actions.m_read_next = &next_is_away;

		m_result = make_result( state );
		copy_text( m_state.m_map, m_result.m_map );

		return m_screen.install( &m_ui, &m_events, actions ) && m_screen.open( m_result );
	}

	void SampleWorkshopFinish::frame( ) {
		m_events.dispatch( frame_event_t{ 0, 0.0f, &m_state } );

		if( m_screen.showing( ) ) {
			m_closed_frames = 0;
			return;
		}

		if( ++m_closed_frames >= reopen_frames )
			m_screen.open( m_result );
	}
}
