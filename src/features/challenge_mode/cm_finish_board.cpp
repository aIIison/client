#include "cm_finish_board.h"

#include "boards/board_panel.h"

#include "display_format.h"
#include "text.h"
#include "ticks.h"
#include "run/timer.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstring>
#include <iterator>

namespace p2sr::cm {
	namespace {
		// a bar's height in percent of the sparkline's: the fastest time is the shortest.
		constexpr std::int32_t bar_least = 20;
		constexpr std::int32_t bar_most  = 100;

		std::uint64_t steam_id( const char* profile ) noexcept {
			if( !profile )
				return 0;

			std::uint64_t id{ };
			const char*   end    = profile + std::strlen( profile );
			const auto    result = std::from_chars( profile, end, id );

			return result.ec == std::errc{ } && result.ptr == end ? id : 0;
		}
	}

	const setting_info_t& board_start_setting( ) noexcept {
		static constexpr setting_choice_t choices[]{
		    { "pb", "Around my PB" }, { "wr", "World record" }, { "friends", "Friends only" } };
		static constexpr setting_info_t info{
		    "cm_finish_board_start",
		    "client",
		    "Leaderboards",
		    "Leaderboard starting position",
		    "Where the leaderboard opens after a challenge mode run. Without a PB it starts at the top.",
		    setting_type_t::choice,
		    0,
		    0,
		    0,
		    "pb",
		    choices,
		    std::size( choices ) };

		return info;
	}

	void build_finish_list( finish_list_t& list, const std::vector< leaderboard::board_entry_t >& entries,
	                        const char* profile, const std::vector< std::uint64_t >& sorted_ids, std::int32_t pb,
	                        bool friends_only ) {
		list.m_places.clear( );
		list.m_places.reserve( ( friends_only ? sorted_ids.size( ) : entries.size( ) ) + 1 );
		list.m_has_friends = false;
		list.m_global_rank = 0;
		list.m_own         = -1;
		const auto own     = boards::find_entry( entries.data( ), entries.size( ), profile );
		const auto ticks   = []( const leaderboard::board_entry_t& entry ) {
            return ticks_from_centiseconds( entry.m_score, default_interval_per_tick );
		};

		const bool local = pb != no_time && ( own < 0 || pb < ticks( entries[ static_cast< std::size_t >( own ) ] ) );
		const auto add   = [ & ]( finish_place_t place ) {
            if( place.m_you ) {
                list.m_own         = static_cast< std::int32_t >( list.m_places.size( ) );
                list.m_global_rank = place.m_rank;
            }

            if( friends_only ) {
                place.m_rank = !list.m_places.empty( ) && list.m_places.back( ).m_ticks == place.m_ticks
				                     ? list.m_places.back( ).m_rank
				                     : static_cast< std::int32_t >( list.m_places.size( ) + 1 );
            }

            list.m_places.push_back( place );
		};

		for( std::size_t i = 0; i < entries.size( ); ++i ) {
			const auto& entry = entries[ i ];
			const auto  index = static_cast< std::int32_t >( i );

			const auto time = ticks( entry );
			if( local && list.m_own < 0 && pb <= time )
				add( { -1, pb, entry.m_rank, steam_id( profile ), true, false, 0 } );

			if( index == own ) {
				if( !local )
					add( { index, time, entry.m_rank, steam_id( profile ), true, false,
					       std::strcmp( entry.m_runners[ 0 ].m_profile, profile ) == 0 ? 0 : 1 } );

				continue;
			}

			// Either partner qualifies a team. Prefer that partner's demo.
			finish_place_t place{ index, time, entry.m_rank, 0, false, false, 0 };

			for( int side = 0; !sorted_ids.empty( ) && side < entry.m_runner_count && side < 2; ++side ) {
				const auto id = steam_id( entry.m_runners[ side ].m_profile );
				if( id && std::binary_search( sorted_ids.begin( ), sorted_ids.end( ), id ) ) {
					place.m_profile    = id;
					place.m_side       = side;
					place.m_friend     = true;
					list.m_has_friends = true;
					break;
				}
			}

			if( !friends_only || place.m_friend )
				add( place );
		}

		if( local && list.m_own < 0 )
			add( { -1, pb, static_cast< std::int32_t >( entries.size( ) + 1 ), steam_id( profile ), true, false, 0 } );
	}

	finish_board_row_t finish_row( const finish_place_t&                            place,
	                               const std::vector< leaderboard::board_entry_t >& entries,
	                               std::int32_t                                     pb ) noexcept {
		finish_board_row_t row{ };
		row.m_you     = place.m_you;
		row.m_friend  = place.m_friend;
		row.m_ticks   = place.m_ticks;
		row.m_profile = place.m_profile;

		row.m_entry = place.m_entry;
		if( place.m_entry >= 0 ) {
			const auto& entry = entries[ static_cast< std::size_t >( place.m_entry ) ];
			row.m_coop        = entry.m_runner_count > 1;
			row.m_roles       = entry.m_roles;

			for( int side = 0; side < entry.m_runner_count && side < 2; ++side ) {
				const auto& runner = entry.m_runners[ side ];
				row.m_ids[ side ]  = steam_id( runner.m_profile );
				copy_text( row.m_runners[ side ], place.m_you && side == place.m_side ? "You" : runner.m_name );
				row.m_runner_demo[ side ]     = runner.m_demo_id;
				row.m_has_runner_demo[ side ] = runner.m_demo_id > 0;
				char url[ 160 ];
				row.m_has_runner_video[ side ] = boards::video_url( entry, static_cast< std::size_t >( side ), url,
				                                                    sizeof( url ) );
			}

			// a runner who is not a friend has a picture too: the row's is the first runner's.
			if( !row.m_profile && !row.m_coop )
				row.m_profile = row.m_ids[ 0 ];

			row.m_demo     = row.m_has_runner_demo[ place.m_side ] ? row.m_runner_demo[ place.m_side ]
			                                                       : row.m_runner_demo[ 1 - place.m_side ];
			row.m_has_demo = row.m_demo > 0;
			copy_text( row.m_name, row.m_runners[ 0 ] );
		}

		if( row.m_you )
			copy_text( row.m_name, place.m_entry < 0 ? "You (local PB)" : "You" );

		display::format_rank( place.m_rank, row.m_rank, sizeof( row.m_rank ) );
		display::format_time( row.m_ticks, row.m_time, sizeof( row.m_time ) );
		bool behind{ };
		display::format_gap( row.m_ticks, row.m_you ? no_time : pb, row.m_gap, sizeof( row.m_gap ), behind );

		return row;
	}

	std::size_t build_pb_bars( const pb_record_t* records, std::size_t count, finish_bar_t* bars,
	                           std::size_t capacity ) noexcept {
		const std::size_t shown = std::min( { count, capacity, max_pb_bars } );
		if( !records || !bars || shown == 0 )
			return 0;

		std::int32_t fastest = records[ 0 ].m_ticks;
		std::int32_t slowest = records[ 0 ].m_ticks;

		for( std::size_t index = 1; index < shown; ++index ) {
			fastest = std::min( fastest, records[ index ].m_ticks );
			slowest = std::max( slowest, records[ index ].m_ticks );
		}

		// oldest first, so the history reads left to right.
		for( std::size_t bar = 0; bar < shown; ++bar ) {
			const std::int32_t ticks = records[ shown - 1 - bar ].m_ticks;
			const double       share = slowest > fastest ? static_cast< double >( ticks - fastest ) /
                                                         static_cast< double >( slowest - fastest )
			                                             : 1.0;
			bars[ bar ].m_height     = bar_least +
			                       static_cast< std::int32_t >( std::lround( share * ( bar_most - bar_least ) ) );
			bars[ bar ].m_pb = bar + 1 == shown;
			timer::format_time( ticks, bars[ bar ].m_time, sizeof( bars[ bar ].m_time ) );
		}

		return shown;
	}
}
