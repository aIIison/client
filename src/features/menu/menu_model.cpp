#include "menu_model.h"

#include "cm_maps.h"
#include "text.h"
#include "timer/timer.h"

#include <array>
#include <cstdio>
#include <cstring>

namespace p2sr::menu {
	namespace {
		const char* chamber_name( const char* map ) noexcept {
			const cm_map_t* chamber = find_cm_map( map );
			return chamber ? chamber->m_name : map;
		}
	}

	void format_ago( std::int64_t seconds, char* buffer, std::size_t size ) noexcept {
		if( !buffer || size == 0 )
			return;

		if( seconds < 60 )
			std::snprintf( buffer, size, "just now" );
		else if( seconds < 3600 )
			std::snprintf( buffer, size, "%lld min ago", static_cast< long long >( seconds / 60 ) );
		else if( seconds < 86400 )
			std::snprintf( buffer, size, "%lld h ago", static_cast< long long >( seconds / 3600 ) );
		else if( seconds < 2 * 86400 )
			std::snprintf( buffer, size, "yesterday" );
		else
			std::snprintf( buffer, size, "%lld days ago", static_cast< long long >( seconds / 86400 ) );
	}

	void format_play_time( std::int64_t seconds, char* buffer, std::size_t size ) noexcept {
		if( !buffer || size == 0 )
			return;
		if( seconds < 0 )
			seconds = 0;

		if( seconds < 60 )
			std::snprintf( buffer, size, "%llds", static_cast< long long >( seconds ) );
		else if( seconds < 3600 )
			std::snprintf( buffer, size, "%lldm", static_cast< long long >( seconds / 60 ) );
		else
			std::snprintf( buffer, size, "%lldh %lldm", static_cast< long long >( seconds / 3600 ), static_cast< long long >( seconds / 60 % 60 ) );
	}

	void build_view( const Store& store, const char* last_map, std::int64_t now, std::int32_t world_record_ticks, menu_view_t& view ) {
		view = { };
		copy_text( view.m_pb, "-" );
		copy_text( view.m_world_record, "-" );
		copy_text( view.m_gap, "-" );
		copy_text( view.m_play_time, "0s" );

		// Continue: the last chamber, with its stats when the store has them.
		if( last_map && last_map[ 0 ] ) {
			view.m_has_continue = true;
			copy_text( view.m_continue_map, last_map );
			copy_text( view.m_continue_name, chamber_name( last_map ) );

			const cm_map_t* chamber = find_cm_map( last_map );
			char            where[ 48 ]{ };
			if( chamber )
				std::snprintf( where, sizeof( where ), "%s · Chapter %u", chamber->m_mode == cm_mode_t::coop ? "Coop" : "Challenge Mode", static_cast< unsigned >( chamber->m_chapter ) );
			else
				copy_text( where, "Map" );

			chamber_stats_t stats{ };
			if( store.chamber( last_map, "cm", stats ) ) {
				view.m_attempts = static_cast< std::int32_t >( stats.m_attempts );
				timer::format_time( stats.m_pb_ticks, view.m_pb, sizeof( view.m_pb ) );
				if( stats.m_last_attempt_at > 0 ) {
					char ago[ 32 ]{ };
					format_ago( now - stats.m_last_attempt_at, ago, sizeof( ago ) );
					std::snprintf( view.m_continue_detail, sizeof( view.m_continue_detail ), "%s · last attempt %s", where, ago );
				}
				if( stats.m_pb_ticks != no_time && world_record_ticks != no_time ) {
					std::int64_t gap{ };
					timer::delta_centiseconds( stats.m_pb_ticks, world_record_ticks, gap );
					timer::format_delta_centiseconds( gap, view.m_gap, sizeof( view.m_gap ) );
					view.m_gap_behind = gap > 0;
				}
			}
			if( !view.m_continue_detail[ 0 ] )
				copy_text( view.m_continue_detail, where );
			timer::format_time( world_record_ticks, view.m_world_record, sizeof( view.m_world_record ) );
		}

		// This session.
		session_stats_t session{ };
		if( store.session( session ) ) {
			view.m_session_attempts = static_cast< std::int32_t >( session.m_attempts );
			view.m_session_pbs      = static_cast< std::int32_t >( session.m_pbs );
			format_play_time( session.m_play_seconds, view.m_play_time, sizeof( view.m_play_time ) );
		}

		// Recent PBs, newest first, with how much each one improved. a local
		// PB the player's board run beats isn't their PB (#360); one that
		// beats a board run measures its gain against the better of the two.
		std::array< pb_t, max_store_history > pbs{ };
		const std::size_t                     count = store.recent_pbs( pbs.data( ), pbs.size( ) );
		for( std::size_t index = 0; index < count && view.m_recent_count < menu_view_t::max_recent; ++index ) {
			const pb_t&        pb = pbs[ index ];
			chamber_stats_t    stats{ };
			const std::int32_t board = store.chamber( pb.m_map, pb.m_category, stats ) ? stats.m_board_pb_ticks : no_time;
			if( timer::board_pb_wins( pb.m_ticks, board ) )
				continue;

			const std::int32_t previous = board != no_time && board != pb.m_ticks && ( pb.m_previous_ticks == no_time || board < pb.m_previous_ticks ) ? board : pb.m_previous_ticks;
			recent_pb_t&       row      = view.m_recent[ view.m_recent_count++ ];
			copy_text( row.m_name, chamber_name( pb.m_map ) );
			timer::format_time( pb.m_ticks, row.m_time, sizeof( row.m_time ) );
			std::int64_t delta{ };
			if( timer::delta_centiseconds( pb.m_ticks, previous, delta ) )
				timer::format_delta_centiseconds( delta, row.m_delta, sizeof( row.m_delta ) );
		}
	}
}
