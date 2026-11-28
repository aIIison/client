#include "menu_model.h"

#include "cm_maps.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace p2sr::menu {
	namespace {
		constexpr double seconds_per_tick = 1.0 / 60.0;

		template < std::size_t size >
		void copy_text( char ( &target )[ size ], const char* source ) noexcept {
			std::size_t length = source ? std::strlen( source ) : 0;
			if( length >= size )
				length = size - 1;
			if( length > 0 )
				std::memcpy( target, source, length );
			target[ length ] = '\0';
		}

		std::int64_t to_centiseconds( std::int64_t ticks ) noexcept {
			const auto centi = static_cast< std::int64_t >( std::llround( static_cast< double >( ticks < 0 ? -ticks : ticks ) * seconds_per_tick * 100.0 ) );
			return ticks < 0 ? -centi : centi;
		}

		// bounded fields, so the text always fits: no CM time reaches 1000 minutes.
		void format_centiseconds( std::int64_t centi, const char* sign, char* buffer, std::size_t size ) noexcept {
			const auto minutes    = static_cast< unsigned >( centi / 6000 > 999 ? 999 : centi / 6000 );
			const auto seconds    = static_cast< unsigned >( centi / 100 % 60 );
			const auto hundredths = static_cast< unsigned >( centi % 100 );
			if( minutes > 0 )
				std::snprintf( buffer, size, "%s%u:%02u.%02u", sign, minutes, seconds, hundredths );
			else
				std::snprintf( buffer, size, "%s%u.%02u", sign, seconds, hundredths );
		}

		// a difference of two times as shown, each rounded first.
		void format_difference( std::int32_t current, std::int32_t reference, char* buffer, std::size_t size ) noexcept {
			const std::int64_t centi = to_centiseconds( current ) - to_centiseconds( reference );
			if( centi == 0 ) {
				std::snprintf( buffer, size, "0.00" );
				return;
			}
			format_centiseconds( centi < 0 ? -centi : centi, centi < 0 ? "-" : "+", buffer, size );
		}

		const char* chamber_name( const char* map ) noexcept {
			const cm_map_t* chamber = find_cm_map( map );
			return chamber ? chamber->m_name : map;
		}
	}

	void format_ticks( std::int32_t ticks, char* buffer, std::size_t size ) noexcept {
		if( !buffer || size == 0 )
			return;
		if( ticks == no_time ) {
			std::snprintf( buffer, size, "-" );
			return;
		}

		const std::int64_t centi = to_centiseconds( ticks );
		format_centiseconds( centi < 0 ? -centi : centi, centi < 0 ? "-" : "", buffer, size );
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
				format_ticks( stats.m_pb_ticks, view.m_pb, sizeof( view.m_pb ) );
				if( stats.m_last_attempt_at > 0 ) {
					char ago[ 32 ]{ };
					format_ago( now - stats.m_last_attempt_at, ago, sizeof( ago ) );
					std::snprintf( view.m_continue_detail, sizeof( view.m_continue_detail ), "%s · last attempt %s", where, ago );
				}
				if( stats.m_pb_ticks != no_time && world_record_ticks != no_time ) {
					format_difference( stats.m_pb_ticks, world_record_ticks, view.m_gap, sizeof( view.m_gap ) );
					view.m_gap_behind = to_centiseconds( stats.m_pb_ticks ) > to_centiseconds( world_record_ticks );
				}
			}
			if( !view.m_continue_detail[ 0 ] )
				copy_text( view.m_continue_detail, where );
			format_ticks( world_record_ticks, view.m_world_record, sizeof( view.m_world_record ) );
		}

		// This session.
		session_stats_t session{ };
		if( store.session( session ) ) {
			view.m_session_attempts = static_cast< std::int32_t >( session.m_attempts );
			view.m_session_pbs      = static_cast< std::int32_t >( session.m_pbs );
			format_play_time( session.m_play_seconds, view.m_play_time, sizeof( view.m_play_time ) );
		}

		// Recent PBs, newest first, with how much each one improved.
		pb_t              pbs[ menu_view_t::max_recent ]{ };
		const std::size_t count = store.recent_pbs( pbs, menu_view_t::max_recent );
		for( std::size_t index = 0; index < count; ++index ) {
			recent_pb_t& row = view.m_recent[ index ];
			copy_text( row.m_name, chamber_name( pbs[ index ].m_map ) );
			format_ticks( pbs[ index ].m_ticks, row.m_time, sizeof( row.m_time ) );
			if( pbs[ index ].m_previous_ticks != no_time )
				format_difference( pbs[ index ].m_ticks, pbs[ index ].m_previous_ticks, row.m_delta, sizeof( row.m_delta ) );
		}
		view.m_recent_count = count;
	}
}
