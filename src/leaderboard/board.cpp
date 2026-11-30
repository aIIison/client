#include "board.h"

#include "clock.h"
#include "demos/demos.h"
#include "json.h"
#include "text.h"

#include <algorithm>
#include <cstring>
#include <string>

namespace p2sr::leaderboard {
	namespace {
		// ids go into URL paths, so only plain digits are accepted.
		bool digits_only( const char* text ) noexcept {
			if( !text || !text[ 0 ] )
				return false;

			for( const char* character = text; *character; ++character ) {
				if( *character < '0' || *character > '9' )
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

		bool parse_body( const char* body, std::size_t size, json::value_t& root, json::type_t type ) {
			return json::parse( body, size, root ) && root.m_type == type;
		}

		void read_runner( const json::value_t& data, const char* suffix, runner_t& runner ) {
			const auto key = [ suffix ]( const char* name ) {
				return std::string{ name } + suffix;
			};

			copy_text( runner.m_profile, sizeof( runner.m_profile ), json::text( data, key( "profile_number" ).c_str( ) ) );
			copy_text( runner.m_name, sizeof( runner.m_name ), json::text( data, key( "user_name" ).c_str( ) ) );
			copy_text( runner.m_youtube_id, sizeof( runner.m_youtube_id ), json::text( data, key( "youtube_id" ).c_str( ) ) );
			copy_text( runner.m_autorender_id, sizeof( runner.m_autorender_id ), json::text( data, key( "autorender_id" ).c_str( ) ) );
			runner.m_demo_id = json::integer( data, key( "demo_id" ).c_str( ) );

			// single player rows call it cl_id; coop rows number it cl_id1/2.
			runner.m_changelog_id = json::integer( data, ( std::string{ "cl_id" } + suffix ).c_str( ) );
		}

		// one row of the new boards' sp or coop answer: {map_data, rank, points}.
		bool read_board_row( const json::value_t& row, bool coop, board_entry_t& entry ) {
			const json::value_t* data = json::member( row, "map_data" );
			if( !data || data->m_type != json::type_t::object )
				return false;

			entry         = { };
			entry.m_score = static_cast< std::int32_t >( json::integer( *data, "score", -1 ) );
			entry.m_rank  = static_cast< std::int32_t >( json::integer( row, "rank", 0 ) );
			if( entry.m_score < 0 || entry.m_rank <= 0 )
				return false;

			entry.m_points = static_cast< float >( json::number( row, "points" ) );
			copy_text( entry.m_timestamp, sizeof( entry.m_timestamp ), json::text( *data, "timestamp" ) );
			if( coop ) {
				entry.m_runner_count = 2;
				entry.m_portals      = static_cast< std::int32_t >( json::integer( *data, "portals1", -1 ) );
				read_runner( *data, "1", entry.m_runners[ 0 ] );
				read_runner( *data, "2", entry.m_runners[ 1 ] );
			} else {
				entry.m_runner_count = 1;
				entry.m_portals      = static_cast< std::int32_t >( json::integer( *data, "portals", -1 ) );
				read_runner( *data, "", entry.m_runners[ 0 ] );
			}

			return entry.m_runners[ 0 ].m_profile[ 0 ] != '\0';
		}

		bool parse_board( const char* body, std::size_t size, bool coop, std::vector< board_entry_t >& out ) {
			out.clear( );
			json::value_t root;
			if( !parse_body( body, size, root, json::type_t::array ) )
				return false;

			out.reserve( root.m_items.size( ) );
			for( const json::value_t& row : root.m_items ) {
				board_entry_t entry;
				if( read_board_row( row, coop, entry ) )
					out.push_back( entry );
			}

			return true;
		}

		void read_standing( const json::value_t& item, standing_t& standing ) {
			const json::value_t* points = json::member( item, "points" );
			if( !points )
				return;

			standing.m_points      = static_cast< float >( json::number( *points, "points" ) );
			standing.m_score       = static_cast< std::int32_t >( json::integer( *points, "score" ) );
			standing.m_runs        = static_cast< std::int32_t >( json::integer( *points, "num_scores" ) );
			standing.m_place       = static_cast< std::int32_t >( json::integer( item, "place" ) );
			standing.m_score_place = static_cast< std::int32_t >( json::integer( item, "score_place" ) );
		}
	}

	std::string chapters_url( const char* base ) {
		return joined( base, "/api/v1/chapters" );
	}

	std::string chapter_maps_url( const char* base, std::int32_t chapter ) {
		return chapter > 0 ? joined( base, "/api/v1/chapter/" + std::to_string( chapter ) + "/maps" ) : std::string{ };
	}

	std::string maps_url( const char* base ) {
		return joined( base, "/api/v1/maps" );
	}

	std::string sp_board_url( const char* base, const char* map ) {
		return digits_only( map ) ? joined( base, std::string{ "/api/v1/map/sp/" } + map ) : std::string{ };
	}

	std::string coop_board_url( const char* base, const char* map ) {
		return digits_only( map ) ? joined( base, std::string{ "/api/v1/map/coop/" } + map ) : std::string{ };
	}

	std::string profile_url( const char* base, const char* profile ) {
		return digits_only( profile ) ? joined( base, std::string{ "/api/v1/profile/" } + profile ) : std::string{ };
	}

	std::string demo_url( const char* base, std::int64_t demo_id ) {
		return demo_id > 0 ? joined( base, "/api/v1/demos/" + std::to_string( demo_id ) + "/file" ) : std::string{ };
	}

	std::string scores_url( const char* base, const char* profile ) {
		return digits_only( profile ) ? joined( base, std::string{ "/api/v1/profile/scores/" } + profile ) : std::string{ };
	}

	std::string changelog_url( const char* base, const char* profile, const char* map ) {
		if( !digits_only( profile ) || !digits_only( map ) )
			return { };

		return joined( base, std::string{ "/api/v1/changelog?profile_number=" } + profile + "&chamber=" + map + "&limit=" + std::to_string( max_changes ) );
	}

	std::string old_chamber_url( const char* base, const char* map ) {
		return digits_only( map ) ? joined( base, std::string{ "/chamber/" } + map + "/json" ) : std::string{ };
	}

	std::string old_demo_url( const char* base, std::int64_t changelog_id ) {
		return changelog_id > 0 ? joined( base, "/getDemo?id=" + std::to_string( changelog_id ) ) : std::string{ };
	}

	bool parse_chapters( const char* body, std::size_t size, std::vector< chapter_t >& out ) {
		out.clear( );
		json::value_t root;
		if( !parse_body( body, size, root, json::type_t::array ) )
			return false;

		for( const json::value_t& item : root.m_items ) {
			chapter_t chapter{ };
			chapter.m_id = static_cast< std::int32_t >( json::integer( item, "id", 0 ) );
			if( chapter.m_id <= 0 )
				continue;

			chapter.m_game_id     = static_cast< std::int32_t >( json::integer( item, "game_id", 1 ) );
			chapter.m_multiplayer = json::boolean( item, "is_multiplayer" );
			copy_text( chapter.m_name, sizeof( chapter.m_name ), json::text( item, "chapter_name" ) );
			out.push_back( chapter );
		}

		return true;
	}

	bool parse_chapter_maps( const char* body, std::size_t size, std::vector< std::string >& out ) {
		out.clear( );
		json::value_t root;
		if( !parse_body( body, size, root, json::type_t::array ) )
			return false;

		for( const json::value_t& item : root.m_items ) {
			std::string id = item.m_type == json::type_t::string ? item.m_text : ( item.m_type == json::type_t::number && item.m_integral ? std::to_string( item.m_integer ) : std::string{ } );
			if( digits_only( id.c_str( ) ) )
				out.push_back( std::move( id ) );
		}

		return true;
	}

	bool parse_maps( const char* body, std::size_t size, std::vector< map_t >& out ) {
		out.clear( );
		json::value_t root;
		if( !parse_body( body, size, root, json::type_t::array ) )
			return false;

		for( const json::value_t& item : root.m_items ) {
			const std::string steam_id = json::text( item, "steam_id" );
			if( !digits_only( steam_id.c_str( ) ) )
				continue;

			map_t map{ };
			map.m_id               = static_cast< std::int32_t >( json::integer( item, "id" ) );
			map.m_chapter_id       = static_cast< std::int32_t >( json::integer( item, "chapter_id" ) );
			map.m_default_category = static_cast< std::int32_t >( json::integer( item, "default_cat_id" ) );
			map.m_public           = json::boolean( item, "is_public" );
			copy_text( map.m_steam_id, sizeof( map.m_steam_id ), steam_id );
			copy_text( map.m_lp_id, sizeof( map.m_lp_id ), json::text( item, "lp_id" ) );
			copy_text( map.m_name, sizeof( map.m_name ), json::text( item, "name" ) );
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

	bool parse_profile( const char* body, std::size_t size, profile_t& out ) {
		out = { };
		json::value_t root;
		if( !parse_body( body, size, root, json::type_t::object ) )
			return false;

		// points holds one entry per board: -1 single player, -2 coop,
		// -3 overall (the sum of the other two).
		if( const json::value_t* points = json::member( root, "points" ); points && points->m_type == json::type_t::array ) {
			for( const json::value_t& item : points->m_items ) {
				const std::int64_t id = json::integer( item, "id" );
				if( id == -1 )
					read_standing( item, out.m_single_player );
				else if( id == -2 )
					read_standing( item, out.m_coop );
				else if( id == -3 )
					read_standing( item, out.m_overall );

				const json::value_t* inner = json::member( item, "points" );
				if( inner && !out.m_name[ 0 ] )
					copy_text( out.m_name, sizeof( out.m_name ), json::text( *inner, "user_name" ) );
			}
		}

		if( const json::value_t* ranks = json::member( root, "ranks" ); ranks && ranks->m_type == json::type_t::object ) {
			out.m_ranks.reserve( ranks->m_keys.size( ) );
			for( std::size_t index = 0; index < ranks->m_keys.size( ); ++index ) {
				const json::value_t& rank = ranks->m_items[ index ];
				if( !digits_only( ranks->m_keys[ index ].c_str( ) ) || rank.m_type != json::type_t::number )
					continue;

				map_rank_t entry{ };
				copy_text( entry.m_map, sizeof( entry.m_map ), ranks->m_keys[ index ] );
				entry.m_rank = static_cast< std::int32_t >( rank.m_integer );
				out.m_ranks.push_back( entry );
			}
		}

		return true;
	}

	bool parse_scores( const char* body, std::size_t size, std::vector< score_t >& out ) {
		out.clear( );
		json::value_t root;
		if( !parse_body( body, size, root, json::type_t::array ) )
			return false;

		out.reserve( root.m_items.size( ) );
		for( const json::value_t& item : root.m_items ) {
			const std::string map = json::text( item, "map_id" );
			score_t           score{ };
			score.m_score = static_cast< std::int32_t >( json::integer( item, "score", -1 ) );
			if( !digits_only( map.c_str( ) ) || score.m_score < 0 )
				continue;

			copy_text( score.m_map, sizeof( score.m_map ), map );
			score.m_rank = static_cast< std::int32_t >( json::integer( item, "rank" ) );
			score.m_coop = json::boolean( item, "is_multiplayer" );
			copy_text( score.m_timestamp, sizeof( score.m_timestamp ), json::text( item, "timestamp" ) );
			out.push_back( score );
		}

		return true;
	}

	bool parse_changelog( const char* body, std::size_t size, std::vector< change_t >& out ) {
		out.clear( );
		json::value_t root;
		if( !parse_body( body, size, root, json::type_t::array ) )
			return false;

		for( const json::value_t& item : root.m_items ) {
			const std::string map = json::text( item, "map_id" );
			change_t          change{ };
			change.m_id    = json::integer( item, "id" );
			change.m_score = static_cast< std::int32_t >( json::integer( item, "score", -1 ) );
			if( !digits_only( map.c_str( ) ) || change.m_score < 0 || json::boolean( item, "banned" ) || !json::boolean( item, "verified", true ) )
				continue;

			copy_text( change.m_map, sizeof( change.m_map ), map );
			copy_text( change.m_timestamp, sizeof( change.m_timestamp ), json::text( item, "timestamp" ) );
			out.push_back( change );
		}

		return true;
	}

	std::int64_t timestamp_seconds( const char* timestamp ) noexcept {
		// "YYYY-MM-DDTHH:MM:SS": digits everywhere but the separators.
		constexpr const char* shape = "0000-00-00T00:00:00";
		if( !timestamp || std::strlen( timestamp ) < std::strlen( shape ) )
			return 0;
		for( std::size_t index = 0; shape[ index ]; ++index ) {
			const char character = timestamp[ index ];
			if( shape[ index ] == '0' ? character < '0' || character > '9' : character != shape[ index ] && !( index == 10 && character == ' ' ) )
				return 0;
		}

		const auto number = [ timestamp ]( std::size_t at, std::size_t digits ) {
			unsigned value{ };
			for( std::size_t index = at; index < at + digits; ++index )
				value = value * 10 + static_cast< unsigned >( timestamp[ index ] - '0' );
			return value;
		};
		const unsigned month  = number( 5, 2 );
		const unsigned day    = number( 8, 2 );
		const unsigned hour   = number( 11, 2 );
		const unsigned minute = number( 14, 2 );
		const unsigned second = number( 17, 2 );
		if( month < 1 || month > 12 || day < 1 || day > 31 || hour > 23 || minute > 59 || second > 60 )
			return 0;

		return civil_days( static_cast< int >( number( 0, 4 ) ), month, day ) * 86400 + hour * 3600 + minute * 60 + second;
	}

	bool parse_old_chamber( const char* body, std::size_t size, std::vector< board_entry_t >& out ) {
		out.clear( );
		json::value_t root;
		if( !parse_body( body, size, root, json::type_t::object ) )
			return false;

		// the answer is an object keyed by SteamID64:
		// { "<id>": { "scoreData": {...}, "userData": {...} }, ... }
		for( std::size_t index = 0; index < root.m_keys.size( ); ++index ) {
			const json::value_t* score = json::member( root.m_items[ index ], "scoreData" );
			const json::value_t* user  = json::member( root.m_items[ index ], "userData" );
			if( !score || !digits_only( root.m_keys[ index ].c_str( ) ) )
				continue;

			board_entry_t entry{ };
			entry.m_score = static_cast< std::int32_t >( json::integer( *score, "score", -1 ) );
			entry.m_rank  = static_cast< std::int32_t >( json::integer( *score, "playerRank", 0 ) );
			if( entry.m_score < 0 || entry.m_rank <= 0 )
				continue;

			entry.m_portals      = -1;
			entry.m_runner_count = 1;
			runner_t& runner     = entry.m_runners[ 0 ];
			copy_text( runner.m_profile, sizeof( runner.m_profile ), root.m_keys[ index ] );
			if( user )
				copy_text( runner.m_name, sizeof( runner.m_name ), json::text( *user, "boardname" ) );
			copy_text( runner.m_youtube_id, sizeof( runner.m_youtube_id ), json::text( *score, "youtubeID" ) );
			copy_text( runner.m_autorender_id, sizeof( runner.m_autorender_id ), json::text( *score, "autorender_id" ) );
			runner.m_changelog_id = json::integer( *score, "changelogId" );

			// the old boards date runs as "2026-06-12T17:42:44Z"; drop the zone
			// so both boards read the same.
			std::string date = json::text( *score, "date" );
			if( !date.empty( ) && date.back( ) == 'Z' )
				date.pop_back( );
			copy_text( entry.m_timestamp, sizeof( entry.m_timestamp ), date );
			out.push_back( entry );
		}

		std::stable_sort( out.begin( ), out.end( ), []( const board_entry_t& left, const board_entry_t& right ) {
			return left.m_rank != right.m_rank ? left.m_rank < right.m_rank : left.m_score < right.m_score;
		} );

		return true;
	}

	bool demo_header_valid( const void* data, std::size_t size ) noexcept {
		return data && size >= sizeof( demos::demo_magic ) && std::memcmp( data, demos::demo_magic, sizeof( demos::demo_magic ) ) == 0;
	}

	bool cache_fresh( std::int64_t fetched_at, std::int64_t now, std::int64_t ttl ) noexcept {
		return fetched_at > 0 && fetched_at <= now && now - fetched_at < ttl;
	}

	std::vector< std::string > files_to_evict( std::vector< cached_file_t > files, std::uint64_t limit, const std::string& keep ) {
		std::uint64_t total{ };
		for( const cached_file_t& file : files )
			total += file.m_size;

		std::sort( files.begin( ), files.end( ), []( const cached_file_t& left, const cached_file_t& right ) {
			return left.m_used < right.m_used;
		} );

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
