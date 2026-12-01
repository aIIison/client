#include "menu_model.h"

#include "cm_maps.h"
#include "display_format.h"
#include "text.h"
#include "timer/timer.h"

#include <cstdio>
#include <cstring>

namespace p2sr::menu {
	namespace {
		const char* chamber_name( const char* map ) noexcept {
			const cm_map_t* chamber = find_cm_map( map );
			return chamber ? chamber->m_name : map;
		}
	}

	void build_view( const Store& store, const char* last_map, std::int64_t now, std::int32_t world_record_ticks, menu_view_t& view ) {
		view = { };
		copy_text( view.m_pb, display::missing_text );
		copy_text( view.m_world_record, display::missing_text );
		copy_text( view.m_gap, display::missing_text );
		display::format_duration( 0, view.m_play_time, sizeof( view.m_play_time ) );

		// Continue: the last chamber, with its stats when the store has them.
		if( last_map && last_map[ 0 ] ) {
			view.m_has_continue = true;
			copy_text( view.m_continue_map, last_map );
			copy_text( view.m_continue_name, chamber_name( last_map ) );

			const cm_map_t* chamber = find_cm_map( last_map );
			char            where[ 48 ]{ };
			if( chamber )
				std::snprintf( where, sizeof( where ), "%s · Chapter %u", chamber->m_mode == cm_mode_t::coop ? "Coop" : "Challenge mode", static_cast< unsigned >( chamber->m_chapter ) );
			else
				copy_text( where, "Map" );

			chamber_stats_t stats{ };
			if( store.chamber( last_map, "cm", stats ) ) {
				view.m_attempts = static_cast< std::int32_t >( stats.m_attempts );
				display::format_time( stats.m_pb_ticks, view.m_pb, sizeof( view.m_pb ) );
				if( stats.m_last_attempt_at > 0 ) {
					char ago[ 32 ]{ };
					display::format_ago( now - stats.m_last_attempt_at, ago, sizeof( ago ) );
					std::snprintf( view.m_continue_detail, sizeof( view.m_continue_detail ), "%s · last attempt %s", where, ago );
				}
				display::format_gap( stats.m_pb_ticks, world_record_ticks, view.m_gap, sizeof( view.m_gap ), view.m_gap_behind );
			}
			if( !view.m_continue_detail[ 0 ] )
				copy_text( view.m_continue_detail, where );
			display::format_time( world_record_ticks, view.m_world_record, sizeof( view.m_world_record ) );
		}

		// This session.
		session_stats_t session{ };
		if( store.session( session ) ) {
			view.m_session_attempts = static_cast< std::int32_t >( session.m_attempts );
			view.m_session_pbs      = static_cast< std::int32_t >( session.m_pbs );
			display::format_duration( session.m_play_seconds, view.m_play_time, sizeof( view.m_play_time ) );
		}

		// Recent PBs, newest first, with how much each one improved.
		pb_t              pbs[ menu_view_t::max_recent ]{ };
		const std::size_t count = store.recent_pbs( pbs, menu_view_t::max_recent );
		for( std::size_t index = 0; index < count; ++index ) {
			recent_pb_t& row = view.m_recent[ index ];
			copy_text( row.m_name, chamber_name( pbs[ index ].m_map ) );
			timer::format_time( pbs[ index ].m_ticks, row.m_time, sizeof( row.m_time ) );
			std::int64_t delta{ };
			if( timer::delta_centiseconds( pbs[ index ].m_ticks, pbs[ index ].m_previous_ticks, delta ) )
				timer::format_delta_centiseconds( delta, row.m_delta, sizeof( row.m_delta ) );
		}
		view.m_recent_count = count;
	}
}
