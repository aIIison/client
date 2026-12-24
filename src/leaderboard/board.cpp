#include "board.h"

#include "clock.h"
#include "demos/demos.h"
#include "json.h"
#include "text.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <utility>

namespace p2sr::leaderboard {
	namespace {
		// ids go into URL paths, so only plain digits are accepted.
		bool digits_only( const char* text ) noexcept {
			if( !text || !text[ 0 ] )
				return false;

			for( const char* character = text; *character; ++character ) {
				if( !decimal_digit( *character ) )
					return false;
			}

			return true;
		}

		std::string joined( const char* base, const std::string& path ) {
			if( !base || !base[ 0 ] )
				return { };

			std::string url{ base };
			while( !url.empty( ) && url.back( ) == '/' )
				url.pop_back( );

			return url + path;
		}

		// an answer that is a list.
		bool parse_list( const char* body, std::size_t size, json::value_t& root ) {
			return json::parse( body, size, root ) && root.m_type == json::type_t::array;
		}

		std::int32_t whole( const json::value_t& value, const char* name, std::int32_t fallback = 0 ) {
			return static_cast< std::int32_t >( json::integer( value, name, fallback ) );
		}

		// one runner of a run. coop rows number the names of their members ("user_name1"), single player rows
		// don't.
		void read_runner( const json::value_t& data, const std::string& suffix, runner_t& runner ) {
			copy_text( runner.m_profile, json::text( data, ( "profile_number" + suffix ).c_str( ) ) );
			copy_text( runner.m_name, json::text( data, ( "user_name" + suffix ).c_str( ) ) );
			copy_text( runner.m_youtube_id, json::text( data, ( "youtube_id" + suffix ).c_str( ) ) );
			copy_text( runner.m_autorender_id, json::text( data, ( "autorender_id" + suffix ).c_str( ) ) );

			runner.m_demo_id      = json::integer( data, ( "demo_id" + suffix ).c_str( ) );
			runner.m_changelog_id = json::integer( data, ( "cl_id" + suffix ).c_str( ) );
		}

		void read_single_run( const json::value_t& data, board_entry_t& entry ) {
			entry.m_runner_count = 1;
			entry.m_portals      = whole( data, "portals", -1 );
			read_runner( data, "", entry.m_runners[ 0 ] );
		}

		void read_coop_run( const json::value_t& data, board_entry_t& entry ) {
			entry.m_runner_count = 2;
			entry.m_portals      = whole( data, "portals1", -1 );
			read_runner( data, "1", entry.m_runners[ 0 ] );
			read_runner( data, "2", entry.m_runners[ 1 ] );

			// the host comes first; older runs don't say who it was.
			const json::value_t* host = json::member( data, "p1_is_host" );
			entry.m_roles             = host && host->m_type == json::type_t::boolean;

			if( entry.m_roles && !host->m_boolean )
				std::swap( entry.m_runners[ 0 ], entry.m_runners[ 1 ] );
		}

		// one row of the new boards' sp or coop answer: {map_data, rank, points}.
		bool read_board_row( const json::value_t& row, bool coop, board_entry_t& entry ) {
			const json::value_t* data = json::member( row, "map_data" );
			if( !data || data->m_type != json::type_t::object )
				return false;

			// a place without a time or a rank isn't one.
			entry         = { };
			entry.m_score = whole( *data, "score", -1 );
			entry.m_rank  = whole( row, "rank" );
			if( entry.m_score < 0 || entry.m_rank <= 0 )
				return false;

			entry.m_points = static_cast< float >( json::number( row, "points" ) );
			copy_text( entry.m_timestamp, json::text( *data, "timestamp" ) );

			// who ran it.
			if( coop )
				read_coop_run( *data, entry );
			else
				read_single_run( *data, entry );

			return entry.m_runners[ 0 ].m_profile[ 0 ] != '\0';
		}

		bool parse_board( const char* body, std::size_t size, bool coop, std::vector< board_entry_t >& out ) {
			out.clear( );

			json::value_t root;
			if( !parse_list( body, size, root ) )
				return false;

			// the rows that can't be read are left out.
			out.reserve( root.m_items.size( ) );

			for( const json::value_t& row : root.m_items ) {
				// one place.
				board_entry_t entry;
				if( read_board_row( row, coop, entry ) )
					out.push_back( entry );
			}

			return true;
		}

		// reads one segment to the end of the list; false when it has no name or no ticks.
		bool add_segment( const json::value_t& item, std::vector< segment_t >& out ) {
			segment_t segment{ };
			segment.m_ticks = whole( item, "ticks", -1 );
			copy_text( segment.m_name, json::text( item, "name" ) );

			if( segment.m_ticks < 0 || segment.m_name[ 0 ] == '\0' )
				return false;

			out.push_back( segment );

			return true;
		}

		// a segment that groups several splits lists them; their ticks add up to its own.
		bool add_segments( const json::value_t& item, std::vector< segment_t >& out ) {
			const json::value_t* splits  = json::member( item, "splits" );
			const bool           grouped = splits && splits->m_type == json::type_t::array && splits->m_items.size( ) > 1;
			if( !grouped )
				return add_segment( item, out );

			for( const json::value_t& split : splits->m_items ) {
				if( !add_segment( split, out ) )
					return false;
			}

			return true;
		}

		// one player's place on an old board: { "scoreData": {...}, "userData": {...} }.
		bool read_old_entry( const std::string& profile, const json::value_t& item, board_entry_t& entry ) {
			const json::value_t* score = json::member( item, "scoreData" );
			const json::value_t* user  = json::member( item, "userData" );
			if( !score || !digits_only( profile.c_str( ) ) )
				return false;

			// a place without a time or a rank isn't one.
			entry.m_score = whole( *score, "score", -1 );
			entry.m_rank  = whole( *score, "playerRank" );
			if( entry.m_score < 0 || entry.m_rank <= 0 )
				return false;

			entry.m_portals      = -1;
			entry.m_runner_count = 1;

			// who ran it.
			runner_t& runner = entry.m_runners[ 0 ];
			copy_text( runner.m_profile, profile );

			if( user )
				copy_text( runner.m_name, json::text( *user, "boardname" ) );

			copy_text( runner.m_youtube_id, json::text( *score, "youtubeID" ) );
			copy_text( runner.m_autorender_id, json::text( *score, "autorender_id" ) );

			// the old boards serve a run's demo by its changelog id.
			runner.m_changelog_id = json::integer( *score, "changelogId" );
			runner.m_demo_id      = runner.m_changelog_id;

			// they date runs as "2026-06-12T17:42:44Z"; drop the zone so both boards read the same.
			std::string date = json::text( *score, "date" );
			if( !date.empty( ) && date.back( ) == 'Z' )
				date.pop_back( );

			copy_text( entry.m_timestamp, date );

			return true;
		}

		// one board of a player's profile: {id, points: {points, user_name}, place}. chapters have boards too, which
		// aren't the client's.
		void read_points( const json::value_t& board, standing_t& standing ) {
			board_points_t* to{ };

			switch( json::integer( board, "id" ) ) {
			case -1:
				to = &standing.m_single_player;
				break;
			case -2:
				to = &standing.m_coop;
				break;
			case -3:
				to = &standing.m_overall;
				break;
			default:
				return;
			}

			const json::value_t* points = json::member( board, "points" );
			if( !points )
				return;

			to->m_points = static_cast< float >( json::number( *points, "points" ) );
			to->m_place  = whole( board, "place" );
			copy_text( standing.m_name, json::text( *points, "user_name" ) );
		}

		// {"sp": {points, date}, ...}; 0 for a board the player has no points on.
		float peak_of( const json::value_t& boards, const char* name ) {
			const json::value_t* board = json::member( boards, name );
			return board ? static_cast< float >( json::number( *board, "points" ) ) : 0.0f;
		}

		// "YYYY-MM-DDTHH:MM:SS", or with a space for the T: digits everywhere but the separators.
		bool timestamp_shape( const char* text ) noexcept {
			constexpr const char* shape = "0000-00-00T00:00:00";
			if( std::strlen( text ) < std::strlen( shape ) )
				return false;

			// one character after another; longer text is fine.
			for( std::size_t index = 0; shape[ index ]; ++index ) {
				// is it what the shape has here?
				const bool digit     = shape[ index ] == '0';
				const bool separator = text[ index ] == shape[ index ] ||
				                       ( shape[ index ] == 'T' && text[ index ] == ' ' );
				if( digit ? !decimal_digit( text[ index ] ) : !separator )
					return false;
			}

			return true;
		}

		// the number of so many digits.
		unsigned number_at( const char* text, std::size_t digits ) noexcept {
			unsigned value{ };

			for( std::size_t index = 0; index < digits; ++index )
				value = value * 10 + static_cast< unsigned >( text[ index ] - '0' );

			return value;
		}
	}

	// -- URLs --

	std::string sp_board_url( const char* base, const char* map ) {
		if( !digits_only( map ) )
			return { };

		return joined( base, std::string{ "/api/v1/map/sp/" } + map );
	}

	std::string coop_board_url( const char* base, const char* map ) {
		if( !digits_only( map ) )
			return { };

		return joined( base, std::string{ "/api/v1/map/coop/" } + map );
	}

	std::string demo_url( const char* base, std::int64_t demo_id ) {
		if( demo_id <= 0 )
			return { };

		return joined( base, "/api/v1/demos/" + std::to_string( demo_id ) + "/file" );
	}

	std::string standing_url( const char* base, const char* profile ) {
		if( !digits_only( profile ) )
			return { };

		return joined( base, std::string{ "/api/v1/profile/" } + profile );
	}

	std::string peak_points_url( const char* base, const char* profile ) {
		if( !digits_only( profile ) )
			return { };

		return joined( base, std::string{ "/api/v1/profile/points_peak/" } + profile );
	}

	std::string scores_url( const char* base, const char* profile ) {
		if( !digits_only( profile ) )
			return { };

		return joined( base, std::string{ "/api/v1/profile/scores/" } + profile );
	}

	std::string profile_page_url( const char* base, const char* profile ) {
		if( !digits_only( profile ) )
			return { };

		return joined( base, std::string{ "/profile/" } + profile );
	}

	std::string changelog_url( const char* base, const char* profile, const char* map ) {
		if( !digits_only( profile ) || !digits_only( map ) )
			return { };

		return joined( base, std::string{ "/api/v1/changelog?profile_number=" } + profile + "&chamber=" + map +
		                         "&limit=" + std::to_string( max_changes ) );
	}

	std::string segments_url( const char* base, std::int64_t changelog_id ) {
		if( changelog_id <= 0 )
			return { };

		return joined( base, "/api/v1/changelog/" + std::to_string( changelog_id ) + "/segments" );
	}

	std::string old_chamber_url( const char* base, const char* map ) {
		if( !digits_only( map ) )
			return { };

		return joined( base, std::string{ "/chamber/" } + map + "/json" );
	}

	std::string old_demo_url( const char* base, std::int64_t changelog_id ) {
		if( changelog_id <= 0 )
			return { };

		return joined( base, "/getDemo?id=" + std::to_string( changelog_id ) );
	}

	// -- parsing --

	bool parse_chapters( const char* body, std::size_t size, std::vector< chapter_t >& out ) {
		out.clear( );

		json::value_t root;
		if( !parse_list( body, size, root ) )
			return false;

		for( const json::value_t& item : root.m_items ) {
			// a chapter without an id isn't one.
			chapter_t chapter{ };
			chapter.m_id = whole( item, "id" );
			if( chapter.m_id <= 0 )
				continue;

			// Portal 2 unless it says otherwise.
			chapter.m_game_id     = whole( item, "game_id", 1 );
			chapter.m_multiplayer = json::boolean( item, "is_multiplayer" );
			copy_text( chapter.m_name, json::text( item, "chapter_name" ) );
			out.push_back( chapter );
		}

		return true;
	}

	bool parse_maps( const char* body, std::size_t size, std::vector< map_t >& out ) {
		out.clear( );

		json::value_t root;
		if( !parse_list( body, size, root ) )
			return false;

		for( const json::value_t& item : root.m_items ) {
			// the board's endpoints all take this id.
			const std::string steam_id = json::text( item, "steam_id" );
			if( !digits_only( steam_id.c_str( ) ) )
				continue;

			// the ids, and what they stand for.
			map_t map{ };
			map.m_id               = whole( item, "id" );
			map.m_chapter_id       = whole( item, "chapter_id" );
			map.m_default_category = whole( item, "default_cat_id" );
			map.m_public           = json::boolean( item, "is_public" );

			// the texts.
			copy_text( map.m_steam_id, steam_id );
			copy_text( map.m_lp_id, json::text( item, "lp_id" ) );
			copy_text( map.m_name, json::text( item, "name" ) );
			out.push_back( map );
		}

		return true;
	}

	bool parse_sp_board( const char* body, std::size_t size, std::vector< board_entry_t >& out ) {
		return parse_board( body, size, false, out );
	}

	bool parse_coop_board( const char* body, std::size_t size, std::vector< board_entry_t >& out ) {
		return parse_board( body, size, true, out );
	}

	bool parse_scores( const char* body, std::size_t size, std::vector< score_t >& out ) {
		out.clear( );

		json::value_t root;
		if( !parse_list( body, size, root ) )
			return false;

		out.reserve( root.m_items.size( ) );

		// one PB for each map.
		for( const json::value_t& item : root.m_items ) {
			// a score without a map or a time isn't one.
			const std::string map = json::text( item, "map_id" );
			score_t           score{ };
			score.m_score = whole( item, "score", -1 );
			if( !digits_only( map.c_str( ) ) || score.m_score < 0 )
				continue;

			// where and when.
			copy_text( score.m_map, map );
			score.m_rank = whole( item, "rank" );
			score.m_coop = json::boolean( item, "is_multiplayer" );
			copy_text( score.m_timestamp, json::text( item, "timestamp" ) );
			out.push_back( score );
		}

		return true;
	}

	bool parse_standing( const char* body, std::size_t size, standing_t& out ) {
		out = { };
		json::value_t root;

		if( !json::parse( body, size, root ) )
			return false;

		// the points on each board, and the places on the maps.
		const json::value_t* boards = json::member( root, "points" );
		const json::value_t* places = json::member( root, "ranks" );
		if( !boards || boards->m_type != json::type_t::array || !places || places->m_type != json::type_t::object )
			return false;

		for( const json::value_t& board : boards->m_items )
			read_points( board, out );

		for( const json::value_t& place : places->m_items ) {
			const auto rank = static_cast< std::int32_t >( place.m_integer );
			if( place.m_type != json::type_t::number || rank <= 0 )
				continue;

			++out.m_maps;
			out.m_world_records += rank == 1 ? 1 : 0;
			out.m_top_ten += rank <= 10 ? 1 : 0;
		}

		return true;
	}

	bool parse_peak_points( const char* body, std::size_t size, peak_points_t& out ) {
		out = { };
		json::value_t root;

		if( !json::parse( body, size, root ) || root.m_type != json::type_t::object )
			return false;

		out.m_overall       = peak_of( root, "overall" );
		out.m_single_player = peak_of( root, "sp" );
		out.m_coop          = peak_of( root, "coop" );

		return true;
	}

	bool parse_changelog( const char* body, std::size_t size, std::vector< change_t >& out ) {
		out.clear( );

		json::value_t root;
		if( !parse_list( body, size, root ) )
			return false;

		for( const json::value_t& item : root.m_items ) {
			// an improvement on a map.
			const std::string map = json::text( item, "map_id" );
			change_t          change{ };
			change.m_score = whole( item, "score", -1 );
			if( !digits_only( map.c_str( ) ) || change.m_score < 0 )
				continue;

			// only what the board counts.
			if( json::boolean( item, "banned" ) || !json::boolean( item, "verified", true ) )
				continue;

			change.m_id = json::integer( item, "id" );

			// where and when.
			copy_text( change.m_map, map );
			copy_text( change.m_timestamp, json::text( item, "timestamp" ) );
			out.push_back( change );
		}

		return true;
	}

	bool parse_segments( const char* body, std::size_t size, std::vector< segment_t >& out ) {
		out.clear( );

		json::value_t root;
		if( !json::parse( body, size, root ) )
			return false;

		// no segments is an answer too.
		if( root.m_type == json::type_t::null )
			return true;

		if( root.m_type != json::type_t::array )
			return false;

		// a segment that can't be read spoils the cumulative times after it, so none are kept.
		for( const json::value_t& item : root.m_items ) {
			if( !add_segments( item, out ) ) {
				out.clear( );
				return false;
			}
		}

		return true;
	}

	std::int64_t timestamp_seconds( const char* timestamp ) noexcept {
		if( !timestamp || !timestamp_shape( timestamp ) )
			return 0;

		// the numbers of the date and the time.
		const unsigned year   = number_at( timestamp, 4 );
		const unsigned month  = number_at( timestamp + 5, 2 );
		const unsigned day    = number_at( timestamp + 8, 2 );
		const unsigned hour   = number_at( timestamp + 11, 2 );
		const unsigned minute = number_at( timestamp + 14, 2 );
		const unsigned second = number_at( timestamp + 17, 2 );

		// a real date (0 wraps round to a large number) and time; a leap second counts.
		const bool date = month - 1 < 12 && day - 1 < 31;
		const bool time = hour <= 23 && minute <= 59 && second <= 60;
		if( !date || !time )
			return 0;

		return civil_days( static_cast< int >( year ), month, day ) * 86400 + hour * 3600 + minute * 60 + second;
	}

	bool parse_old_chamber( const char* body, std::size_t size, std::vector< board_entry_t >& out ) {
		out.clear( );

		json::value_t root;
		if( !json::parse( body, size, root ) || root.m_type != json::type_t::object )
			return false;

		// the answer is an object keyed by SteamID64.
		for( std::size_t index = 0; index < root.m_keys.size( ); ++index ) {
			board_entry_t entry{ };
			if( read_old_entry( root.m_keys[ index ], root.m_items[ index ], entry ) )
				out.push_back( entry );
		}

		// by rank, ties by time.
		std::stable_sort( out.begin( ), out.end( ), []( const board_entry_t& left, const board_entry_t& right ) {
			return left.m_rank != right.m_rank ? left.m_rank < right.m_rank : left.m_score < right.m_score;
		} );

		return true;
	}

	// -- demos and cache --

	bool demo_header_valid( const void* data, std::size_t size ) noexcept {
		return data && size >= sizeof( demos::demo_magic ) &&
		       std::memcmp( data, demos::demo_magic, sizeof( demos::demo_magic ) ) == 0;
	}

	bool cache_fresh( std::int64_t fetched_at, std::int64_t now, std::int64_t ttl ) noexcept {
		return fetched_at > 0 && fetched_at <= now && now - fetched_at < ttl;
	}

	std::vector< std::string > files_to_evict( std::vector< cached_file_t > files, std::uint64_t limit,
	                                           const std::string& keep ) {
		// how much there is.
		std::uint64_t total{ };

		for( const cached_file_t& file : files )
			total += file.m_size;

		// the least recently used first, until the rest fits.
		std::sort( files.begin( ), files.end( ),
		           []( const cached_file_t& left, const cached_file_t& right ) { return left.m_used < right.m_used; } );

		std::vector< std::string > evict;

		for( const cached_file_t& file : files ) {
			if( total <= limit )
				break;

			if( file.m_path == keep )
				continue;

			total -= file.m_size;
			evict.push_back( file.m_path );
		}

		return evict;
	}
}
