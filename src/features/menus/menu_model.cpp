#include "menu_model.h"

#include "challenge_mode/cm_model.h"
#include "cm_maps.h"
#include "display_format.h"
#include "text.h"
#include "run/timer.h"
#include "workshop/workshop_run.h"

#include <array>
#include <cstdio>
#include <cstring>

namespace p2sr::menu {
	namespace {
		const char* chamber_name( const char* map ) noexcept {
			const cm_map_t* chamber = find_cm_map( map );
			return chamber ? chamber->m_name : map;
		}

		// "Challenge mode · Chapter 1".
		void write_where( const char* map, char* text, std::size_t size ) {
			const cm_map_t* chamber = find_cm_map( map );
			if( !chamber ) {
				copy_text( text, size, "Map" );
				return;
			}

			std::snprintf( text, size, "%s · Chapter %u",
			               chamber->m_mode == cm_mode_t::coop ? "Coop" : "Challenge mode",
			               static_cast< unsigned >( chamber->m_chapter ) );
		}

		// Continue: the last chamber, with its stats when the store has them.
		void build_continue( const Store& store, const char* map, std::int64_t now, std::int32_t world_record_ticks,
		                     menu_view_t& view ) {
			view.m_has_continue = true;
			copy_text( view.m_continue_map, map );
			copy_text( view.m_continue_name, chamber_name( map ) );
			write_where( map, view.m_continue_detail, sizeof( view.m_continue_detail ) );
			display::format_time( world_record_ticks, view.m_world_record, sizeof( view.m_world_record ) );

			chamber_stats_t stats{ };
			if( !store.chamber( map, "cm", stats ) )
				return;

			// the player's own numbers there.
			display::format_number( stats.m_attempts, view.m_attempts, sizeof( view.m_attempts ) );
			display::format_time( stats.m_pb_ticks, view.m_pb, sizeof( view.m_pb ) );
			display::format_gap( stats.m_pb_ticks, world_record_ticks, view.m_gap, sizeof( view.m_gap ),
			                     view.m_gap_behind );

			// "Challenge mode · Chapter 1 · last attempt 2 min ago".
			if( stats.m_last_attempt_at > 0 ) {
				char ago[ 32 ]{ };
				display::format_ago( now - stats.m_last_attempt_at, ago, sizeof( ago ) );

				const std::size_t length = std::strlen( view.m_continue_detail );
				std::snprintf( view.m_continue_detail + length, sizeof( view.m_continue_detail ) - length,
				               " · last attempt %s", ago );
			}
		}

		bool listed( const menu_view_t& view, const char* map ) noexcept {
			for( std::size_t row = 0; row < view.m_recent_count; ++row ) {
				if( std::strcmp( view.m_recent[ row ].m_map, map ) == 0 )
					return true;
			}

			return false;
		}

		// the time a PB improved on: the store's one before, or a board run of the player's that was faster.
		std::int32_t previous_best( const pb_t& pb, std::int32_t board ) noexcept {
			if( board == no_time || board == pb.m_ticks )
				return pb.m_previous_ticks;

			const bool board_faster = pb.m_previous_ticks == no_time || board < pb.m_previous_ticks;
			return board_faster ? board : pb.m_previous_ticks;
		}

		void write_recent( const pb_t& pb, std::int32_t previous, std::int64_t now, recent_pb_t& row ) {
			// which chamber, with its number in its chapter?
			copy_text( row.m_map, pb.m_map );
			copy_text( row.m_name, chamber_name( pb.m_map ) );

			const std::int32_t chamber = cm::map_index( pb.m_map );
			if( chamber >= 0 )
				display::format_chamber_number( cm::chamber_number( static_cast< std::size_t >( chamber ) ),
				                                row.m_number, sizeof( row.m_number ) );

			// when, how fast, and how much better than before.
			display::format_ago( now - pb.m_set_at, row.m_ago, sizeof( row.m_ago ) );
			display::format_time( pb.m_ticks, row.m_time, sizeof( row.m_time ) );

			std::int64_t delta{ };
			if( timer::delta_centiseconds( pb.m_ticks, previous, delta ) )
				timer::format_delta_centiseconds( delta, row.m_delta, sizeof( row.m_delta ) );
		}
	}

	void build_view( const Store& store, const char* last_map, std::int64_t now, std::int32_t world_record_ticks,
	                 menu_view_t& view ) {
		// nothing known yet.
		view = { };
		copy_text( view.m_pb, display::missing_text );
		copy_text( view.m_world_record, display::missing_text );
		copy_text( view.m_gap, display::missing_text );
		copy_text( view.m_attempts, "0" );
		copy_text( view.m_session_attempts, "0" );
		display::format_duration( 0, view.m_play_time, sizeof( view.m_play_time ) );

		if( last_map && last_map[ 0 ] )
			build_continue( store, last_map, now, world_record_ticks, view );

		// this session.
		session_stats_t session{ };
		if( store.session( session ) ) {
			view.m_session_pbs = static_cast< std::int32_t >( session.m_pbs );
			display::format_number( session.m_attempts, view.m_session_attempts, sizeof( view.m_session_attempts ) );
			display::format_duration( session.m_play_seconds, view.m_play_time, sizeof( view.m_play_time ) );
		}

		// recent PBs, newest first.
		std::array< pb_t, max_store_history > pbs{ };
		const std::size_t                     count = store.recent_pbs( pbs.data( ), pbs.size( ) );
		for( std::size_t index = 0; index < count && view.m_recent_count < menu_view_t::max_recent; ++index ) {
			// a row opens its chamber, and a workshop map has no place to open yet.
			const pb_t& pb = pbs[ index ];
			if( workshop::workshop_category( pb.m_category ) )
				continue;

			// a chamber's older PBs leave its row to the newest.
			if( listed( view, pb.m_map ) )
				continue;

			// a PB the player's own board run beats isn't their PB.
			chamber_stats_t stats{ };

			const std::int32_t board = store.chamber( pb.m_map, pb.m_category, stats ) ? stats.m_board_pb_ticks
			                                                                           : no_time;
			if( timer::board_pb_wins( pb.m_ticks, board ) )
				continue;

			recent_pb_t& row = view.m_recent[ view.m_recent_count ];
			row.m_index      = static_cast< std::int32_t >( view.m_recent_count++ );
			write_recent( pb, previous_best( pb, board ), now, row );
		}
	}
}
