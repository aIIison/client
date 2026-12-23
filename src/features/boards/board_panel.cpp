#include "board_panel.h"

#include "display_format.h"
#include "elements/row_window.h"
#include "text.h"
#include "ticks.h"
#include "run/timer.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace p2sr::boards {
	namespace {
		bool id_character( char character ) noexcept {
			const bool letter = ( character >= 'a' && character <= 'z' ) || ( character >= 'A' && character <= 'Z' );
			const bool digit  = character >= '0' && character <= '9';

			return letter || digit || character == '_' || character == '-';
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

		void fill_row( const leaderboard::board_entry_t& entry, std::int32_t index, bool you,
		               board_row_t& row ) noexcept {
			row         = { };
			row.m_entry = index;
			row.m_you   = you;
			row.m_coop  = entry.m_runner_count > 1;
			row.m_roles = entry.m_roles;

			// its place.
			row.m_place = entry.m_rank;
			display::format_rank( entry.m_rank, row.m_rank, sizeof( row.m_rank ) );

			// who ran it.
			if( row.m_coop )
				std::snprintf( row.m_name, sizeof( row.m_name ), "%s & %s", entry.m_runners[ 0 ].m_name,
				               entry.m_runners[ 1 ].m_name );
			else
				copy_text( row.m_name, entry.m_runners[ 0 ].m_name );

			// its time.
			row.m_ticks = ticks_from_centiseconds( entry.m_score, default_interval_per_tick );
			timer::format_time( row.m_ticks, row.m_time, sizeof( row.m_time ) );

			// what each runner has: a demo, a video, a Steam account.
			char url[ 160 ];

			for( std::size_t runner = 0; runner < 2; ++runner ) {
				const leaderboard::runner_t& who = entry.m_runners[ runner ];
				copy_text( row.m_runners[ runner ], who.m_name );
				row.m_demos[ runner ]     = std::max< std::int64_t >( who.m_demo_id, 0 );
				row.m_has_demo[ runner ]  = row.m_demos[ runner ] > 0;
				row.m_has_video[ runner ] = video_url( entry, runner, url, sizeof( url ) );

				if( static_cast< std::int32_t >( runner ) < entry.m_runner_count && all_digits( who.m_profile ) )
					row.m_ids[ runner ] = std::strtoull( who.m_profile, nullptr, 10 );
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
		fill_row( entry, index, false, row );

		return row;
	}

	std::int32_t find_entry( const leaderboard::board_entry_t* entries, std::size_t count,
	                         const char* profile ) noexcept {
		if( !entries || !profile || !profile[ 0 ] )
			return -1;

		for( std::size_t index = 0; index < count; ++index ) {
			if( has_profile( entries[ index ], profile ) )
				return static_cast< std::int32_t >( index );
		}

		return -1;
	}

	std::size_t build_window( const leaderboard::board_entry_t* entries, std::size_t count, const char* profile,
	                          std::int32_t& first, board_row_t* rows, std::size_t capacity ) noexcept {
		// keep the window on the board.
		const auto total = static_cast< std::int32_t >( entries ? count : 0 );
		first            = std::clamp( first, 0, std::max( 0, total - static_cast< std::int32_t >( capacity ) ) );

		if( !entries || !rows )
			return 0;

		// fill the rows in view, each in the slot its place belongs to.
		const std::int32_t you   = find_entry( entries, count, profile );
		const std::size_t  start = static_cast< std::size_t >( first );

		std::size_t built = 0;
		for( ; built < capacity && start + built < count; ++built ) {
			const auto index = static_cast< std::int32_t >( start + built );
			fill_row( entries[ start + built ], index, index == you,
			          rows[ row_window_slot( index, static_cast< std::int32_t >( capacity ) ) ] );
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

	bool video_url( const leaderboard::board_entry_t& entry, std::size_t runner, char* buffer,
	                std::size_t size ) noexcept {
		if( !buffer || size == 0 )
			return false;

		buffer[ 0 ] = '\0';

		if( runner >= 2 || static_cast< std::int32_t >( runner ) >= entry.m_runner_count )
			return false;

		// a YouTube id, alone or with a start time: "F_VBWvTGH2M" or "F_VBWvTGH2M?start=23".
		// "F_VBWvTGH2M" or "F_VBWvTGH2M?start=23".
		const leaderboard::runner_t& who     = entry.m_runners[ runner ];
		const char*                  youtube = who.m_youtube_id;

		const std::size_t length = id_length( youtube, '?' );
		if( length > 0 ) {
			const char* rest = youtube + length;
			if( rest[ 0 ] == '\0' ) {
				std::snprintf( buffer, size, "https://www.youtube.com/watch?v=%.*s", static_cast< int >( length ),
				               youtube );

				return true;
			}

			if( std::strncmp( rest, "?start=", 7 ) == 0 && all_digits( rest + 7 ) ) {
				std::snprintf( buffer, size, "https://www.youtube.com/watch?v=%.*s&t=%ss", static_cast< int >( length ),
				               youtube, rest + 7 );

				return true;
			}
		}

		// no upload of their own: the video autorender made.
		if( id_length( who.m_autorender_id, '\0' ) > 0 ) {
			std::snprintf( buffer, size, "https://autorender.portal2.sr/videos/%s", who.m_autorender_id );
			return true;
		}

		return false;
	}

	void format_rank( std::int32_t rank, std::size_t count, bool known_profile, char* buffer,
	                  std::size_t size ) noexcept {
		const auto  runs     = static_cast< unsigned >( count );
		const char* run_word = count == 1 ? "run" : "runs";

		if( !known_profile )
			copy_text( buffer, size, "Load a map once to show your place" );
		else if( rank <= 0 )
			std::snprintf( buffer, size, "%u %s, none of them yours", runs, run_word );
		else
			std::snprintf( buffer, size, "%u %s on the board", runs, run_word );
	}

	void format_note( board_status_t status, leaderboard::source_t source, bool have_entries, std::int64_t age,
	                  char* buffer, std::size_t size ) noexcept {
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
			copy_text( buffer, size,
			           have_entries ? "The board answered oddly; showing what it had"
			                        : "The board can't be read right now" );
			break;
		default:
			copy_text( buffer, size, have_entries ? "Offline" : "The boards are offline" );
			break;
		}
	}
}
