#include "board_panel.h"

#include "display_format.h"
#include "text.h"
#include "ticks.h"
#include "timer/timer.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace p2sr::boards {
	namespace {
		bool id_character( char character ) noexcept {
			return ( character >= 'a' && character <= 'z' ) || ( character >= 'A' && character <= 'Z' ) || ( character >= '0' && character <= '9' ) || character == '_' || character == '-';
		}

		// a video id: id characters up to the end or to stop. returns its length, 0 when it isn't one.
		std::size_t id_length( const char* text, char stop ) noexcept {
			std::size_t length{ };
			while( text[ length ] && text[ length ] != stop ) {
				if( !id_character( text[ length ] ) )
					return 0;
				++length;
			}

			return length;
		}

		bool all_digits( const char* text ) noexcept {
			if( !text[ 0 ] )
				return false;
			for( ; *text; ++text ) {
				if( *text < '0' || *text > '9' )
					return false;
			}

			return true;
		}

		bool has_profile( const leaderboard::board_entry_t& entry, const char* profile ) noexcept {
			for( std::int32_t runner = 0; runner < entry.m_runner_count && runner < 2; ++runner ) {
				if( std::strcmp( entry.m_runners[ runner ].m_profile, profile ) == 0 )
					return true;
			}

			return false;
		}

		void fill_row( const leaderboard::board_entry_t& entry, std::int32_t index, bool you, bool gap_before, board_row_t& row ) noexcept {
			row         = { };
			row.m_entry = index;
			display::format_rank( entry.m_rank, row.m_rank, sizeof( row.m_rank ) );
			row.m_coop  = entry.m_runner_count > 1;
			row.m_roles = entry.m_roles;
			if( row.m_coop )
				std::snprintf( row.m_name, sizeof( row.m_name ), "%s & %s", entry.m_runners[ 0 ].m_name, entry.m_runners[ 1 ].m_name );
			else
				copy_text( row.m_name, entry.m_runners[ 0 ].m_name );
			row.m_ticks = ticks_from_centiseconds( entry.m_score, default_interval_per_tick );
			row.m_place = entry.m_rank;
			timer::format_time( row.m_ticks, row.m_time, sizeof( row.m_time ) );
			// the timestamp's day, as the boards write it ("2026-06-12T17:42:44").
			std::snprintf( row.m_date, sizeof( row.m_date ), "%.10s", entry.m_timestamp );

			char url[ 160 ];
			row.m_you        = you;
			row.m_gap_before = gap_before;
			row.m_has_video  = video_url( entry, url, sizeof( url ) );
			for( std::size_t runner = 0; runner < 2; ++runner ) {
				copy_text( row.m_runners[ runner ], entry.m_runners[ runner ].m_name );
				row.m_has_demo[ runner ] = entry.m_runners[ runner ].m_demo_id > 0;
				if( static_cast< std::int32_t >( runner ) < entry.m_runner_count && all_digits( entry.m_runners[ runner ].m_profile ) )
					row.m_ids[ runner ] = std::strtoull( entry.m_runners[ runner ].m_profile, nullptr, 10 );
			}
		}
	}

	robot_t runner_robot( const leaderboard::board_entry_t& entry, std::size_t runner ) noexcept {
		if( !entry.m_roles )
			return robot_t::none;

		return runner == 0 ? robot_t::blue : robot_t::orange;
	}

	board_row_t entry_row( const leaderboard::board_entry_t& entry, std::int32_t index ) noexcept {
		board_row_t row;
		fill_row( entry, index, false, false, row );
		return row;
	}

	std::int32_t find_entry( const leaderboard::board_entry_t* entries, std::size_t count, const char* profile ) noexcept {
		if( !entries || !profile || !profile[ 0 ] )
			return -1;

		for( std::size_t index = 0; index < count; ++index ) {
			if( has_profile( entries[ index ], profile ) )
				return static_cast< std::int32_t >( index );
		}

		return -1;
	}

	std::size_t build_rows( const leaderboard::board_entry_t* entries, std::size_t count, const char* profile, board_row_t* rows, std::size_t capacity ) noexcept {
		if( !entries || !rows )
			return 0;

		const std::int32_t you = find_entry( entries, count, profile );
		std::size_t        built{ };
		const auto         add = [ & ]( std::size_t index, bool gap_before ) {
            if( built >= capacity )
                return;

            fill_row( entries[ index ], static_cast< std::int32_t >( index ), static_cast< std::int32_t >( index ) == you, gap_before, rows[ built ] );
            rows[ built ].m_row = static_cast< std::int32_t >( built );
            ++built;
		};

		const std::size_t top = count < top_rows ? count : top_rows;
		for( std::size_t index = 0; index < top; ++index )
			add( index, false );

		// further down: the places around the player's, after a gap unless
		// they follow on from the top.
		if( you >= static_cast< std::int32_t >( top ) ) {
			const std::size_t first = static_cast< std::size_t >( you ) >= top + around_rows ? static_cast< std::size_t >( you ) - around_rows : top;
			const std::size_t last  = static_cast< std::size_t >( you ) + around_rows < count ? static_cast< std::size_t >( you ) + around_rows : count - 1;
			for( std::size_t index = first; index <= last; ++index )
				add( index, index == first && first > top );
		}

		return built;
	}

	const leaderboard::runner_t* demo_runner( const leaderboard::board_entry_t& entry ) noexcept {
		for( std::int32_t runner = 0; runner < entry.m_runner_count && runner < 2; ++runner ) {
			const leaderboard::runner_t& candidate = entry.m_runners[ runner ];
			if( candidate.m_demo_id > 0 )
				return &candidate;
		}

		return entry.m_runners[ 0 ].m_changelog_id > 0 ? &entry.m_runners[ 0 ] : nullptr;
	}

	bool video_url( const leaderboard::board_entry_t& entry, char* buffer, std::size_t size ) noexcept {
		if( !buffer || size == 0 )
			return false;

		buffer[ 0 ] = '\0';
		for( std::int32_t runner = 0; runner < entry.m_runner_count && runner < 2; ++runner ) {
			// "F_VBWvTGH2M" or "F_VBWvTGH2M?start=23".
			const char*       youtube = entry.m_runners[ runner ].m_youtube_id;
			const std::size_t length  = id_length( youtube, '?' );
			if( length == 0 )
				continue;

			const char* rest = youtube + length;
			if( rest[ 0 ] == '\0' ) {
				std::snprintf( buffer, size, "https://www.youtube.com/watch?v=%.*s", static_cast< int >( length ), youtube );
				return true;
			}
			if( std::strncmp( rest, "?start=", 7 ) == 0 && all_digits( rest + 7 ) ) {
				std::snprintf( buffer, size, "https://www.youtube.com/watch?v=%.*s&t=%ss", static_cast< int >( length ), youtube, rest + 7 );
				return true;
			}
		}

		for( std::int32_t runner = 0; runner < entry.m_runner_count && runner < 2; ++runner ) {
			const char* autorender = entry.m_runners[ runner ].m_autorender_id;
			if( id_length( autorender, '\0' ) > 0 ) {
				std::snprintf( buffer, size, "https://autorender.portal2.sr/videos/%s", autorender );
				return true;
			}
		}

		return false;
	}

	void format_rank( std::int32_t rank, std::size_t count, bool known_profile, char* buffer, std::size_t size ) noexcept {
		if( !known_profile )
			copy_text( buffer, size, "Load a map once to show your place" );
		else if( rank <= 0 )
			std::snprintf( buffer, size, "%u %s, none of them yours", static_cast< unsigned >( count ), count == 1 ? "run" : "runs" );
		else
			std::snprintf( buffer, size, "%u %s on the board", static_cast< unsigned >( count ), count == 1 ? "run" : "runs" );
	}

	void format_note( board_status_t status, leaderboard::source_t source, bool have_entries, std::int64_t age, char* buffer, std::size_t size ) noexcept {
		char ago[ 32 ];
		display::format_ago( age, ago, sizeof( ago ) );
		switch( status ) {
		case board_status_t::ok:
			copy_text( buffer, size, source == leaderboard::source_t::old_boards ? "From board.portal2.sr" : "" );
			break;
		case board_status_t::stale:
			std::snprintf( buffer, size, "Offline \xC2\xB7 last loaded %s", ago );
			break;
		case board_status_t::bad_response:
			copy_text( buffer, size, have_entries ? "The board answered oddly; showing what it had" : "The board can't be read right now" );
			break;
		default:
			copy_text( buffer, size, have_entries ? "Offline" : "The boards are offline" );
			break;
		}
	}
}
