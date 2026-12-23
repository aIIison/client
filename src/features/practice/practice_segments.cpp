#include "practice.h"

#include "console.h"
#include "run/timer.h"
#include "text.h"

#include <cstdio>
#include <string>

// the segment loops: from one spot to another, over and over, each pass timed.
namespace p2sr::practice {
	void Practice::segment( int count, const char* const* arguments, print_fn_t print, void* context ) {
		const char* verb = count > 1 ? arguments[ 1 ] : "";

		// ending a loop works in any mode.
		if( equal_without_case( verb, "stop" ) ) {
			stop_segment( );
			say( print, context, "[p2sr] segment loop stopped" );

			return;
		}

		if( !allowed( feature_t::segment_loops, "segment loops", print, context ) )
			return;

		if( equal_without_case( verb, "again" ) )
			restart_segment( print, context );
		else if( equal_without_case( verb, "bookmarks" ) && count > 3 )
			start_bookmark_segment( arguments[ 2 ], arguments[ 3 ], print, context );
		else if( equal_without_case( verb, "splits" ) && count > 3 )
			start_split_segment( arguments[ 2 ], arguments[ 3 ], print, context );
		else
			say( print, context, "[p2sr] usage: p2sr_segment bookmarks <a> <b> | splits <name> <name> | again | stop" );
	}

	void Practice::restart_segment( print_fn_t print, void* context ) {
		if( !m_loop.running( ) )
			say( print, context, "[p2sr] no segment loop is running" );
		else if( to_segment_start( ) )
			m_loop.restart( m_sources.m_state->m_tick );
	}

	void Practice::start_bookmark_segment( const char* start, const char* end, print_fn_t print, void* context ) {
		// which two bookmarks?
		std::size_t first = 0, second = 0;
		if( !parse_slot( start, first ) || !parse_slot( end, second ) ) {
			say( print, context, "[p2sr] segment: bookmarks are numbers from 1 to 9" );
			return;
		}

		// both have to be saved on this map.
		const char*       map        = m_sources.m_state->m_map;
		const bookmark_t* start_spot = m_bookmarks.find( first, map );
		const bookmark_t* end_spot   = m_bookmarks.find( second, map );
		if( !start_spot || !end_spot ) {
			say( print, context, "[p2sr] segment: save both bookmarks on this map first" );
			return;
		}

		// loop from the one to the other.
		segment_t segment{ };
		segment.m_start  = start_spot->m_position;
		segment.m_angles = start_spot->m_angles;
		segment.m_end    = end_spot->m_position;

		start_segment( segment, "Loop between bookmarks", print, context );
	}

	void Practice::start_split_segment( const char* start, const char* end, print_fn_t print, void* context ) {
		const char*             map = m_sources.m_state->m_map;
		triggers::trigger_set_t set;
		std::string             error;

		// read the map's splits; the choices in Settings follow what was read.
		if( !m_sources.m_user_data || !triggers::load_for_map( m_sources.m_user_data, map, set, error ) ) {
			m_zones.clear( );
			const std::string why = error.empty( ) ? "this map has no split triggers" : error;
			say( print, context, ( "[p2sr] segment: " + why ).c_str( ) );

			return;
		}

		m_zones.set( set );

		// find the two zones.
		const triggers::rule_t *first = nullptr, *second = nullptr;
		if( !pick_split_zones( set, start, end, first, second ) ) {
			say( print, context,
			     m_zones.count( ) < 2 ? "[p2sr] segment: this map's splits have fewer than two zones"
			                          : "[p2sr] segment: pick two different split zones of this map in Loop start "
			                            "split and Loop end split" );

			return;
		}

		// loop from the floor of the first until the player is in the second.
		segment_t segment{ };
		segment.m_start       = zone_floor( first->m_zone );
		segment.m_angles      = m_sources.m_state->m_player.m_angles;
		segment.m_end_is_zone = true;
		segment.m_zone        = second->m_zone;

		start_segment( segment, "Loop between splits", print, context );
	}

	void Practice::start_segment( const segment_t& segment, const char* stop_control, print_fn_t print,
	                              void* context ) {
		if( !m_sources.m_teleport ) {
			say( print, context, "[p2sr] segment: the engine's teleport isn't available in this game session" );
			return;
		}

		// put the player at the start.
		m_loop.start( segment, m_sources.m_state->m_tick );

		if( !to_segment_start( ) ) {
			m_loop.stop( );
			say( print, context, "[p2sr] segment: the teleport to its start failed" );

			return;
		}

		// watch every frame for the end.
		if( !m_listening_frame )
			m_listening_frame =
			    m_sources.m_events->add_listener< frame_event_t >( member_callback< &Practice::on_frame >, this );

		char line[ 160 ];
		std::snprintf( line, sizeof( line ),
		               "[p2sr] segment loops: reach its end to see its time; Restart segment goes back, %s ends it",
		               stop_control );
		say( print, context, line );
	}

	bool Practice::to_segment_start( ) {
		const segment_t& segment = m_loop.segment( );
		const vector_t   still{ };

		return m_sources.m_teleport &&
		       m_sources.m_teleport( m_sources.m_context, &segment.m_start, &segment.m_angles, &still );
	}

	void Practice::stop_segment( ) {
		m_loop.stop( );

		if( m_listening_frame )
			m_sources.m_events->remove_listener< frame_event_t >( member_callback< &Practice::on_frame >, this );

		m_listening_frame = false;
	}

	void Practice::on_frame( const frame_event_t& ) {
		const game_state_t& state = *m_sources.m_state;
		if( state.m_loading || state.m_paused )
			return;

		// did the player reach the end?
		std::int32_t ticks = 0;
		if( !m_loop.frame( state.m_player.m_position, state.m_tick, ticks ) )
			return;

		// show how long the pass took. once per pass, so formatting it here is fine.
		char time[ 32 ], line[ 64 ];
		timer::format_time( ticks, time, sizeof( time ), state.m_interval_per_tick );
		std::snprintf( line, sizeof( line ), "Segment %s", time );

		if( m_sources.m_toast )
			m_sources.m_toast( m_sources.m_context, line );

		console_detail( "[p2sr] segment: %s\n", time );

		// and go again.
		if( to_segment_start( ) )
			m_loop.restart( state.m_tick );
		else
			stop_segment( );
	}

	void Practice::refresh_zones( const char* map ) {
		triggers::trigger_set_t set;
		std::string             error;
		const bool              in_map = m_sources.m_user_data && map && map[ 0 ];

		if( in_map && triggers::load_for_map( m_sources.m_user_data, map, set, error ) )
			m_zones.set( set );
		else
			m_zones.clear( );
	}
}
