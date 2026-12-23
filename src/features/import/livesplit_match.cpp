#include "livesplit_match.h"

#include "game_maps.h"
#include "store_schema.h"
#include "text.h"
#include "run/timer.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>

namespace p2sr::livesplit_import {
	namespace {
		// names runners give maps that the game's own names and file names
		// don't cover.
		struct alias_t {
			const char* m_map;
			const char* m_name;
		};

		constexpr alias_t aliases[]{
		    { "mp_coop_start", "Calibration" },
		    { "mp_coop_lobby_3", "Lobby" },
		    { "sp_a2_bts6", "Tube" },
		    { "sp_a3_00", "Fall" },
		    { "sp_a3_transition01", "Transition" },
		};

		// the hub a coop run comes back to before each course.
		constexpr const char* coop_hub{ "mp_coop_lobby_3" };

		bool digit( char character ) noexcept {
			return character >= '0' && character <= '9';
		}

		bool alphanumeric( char lowercased ) noexcept {
			return digit( lowercased ) || ( lowercased >= 'a' && lowercased <= 'z' );
		}

		// lowercase letters and digits only: "Laser vs. Turret" is "laservsturret".
		std::string folded( const char* text ) {
			std::string out;

			for( const char* at = text; at && *at; ++at ) {
				const char character = lowercase( *at );
				if( alphanumeric( character ) )
					out += character;
			}

			return out;
		}

		std::string segment_key( const char* name ) {
			return folded( std::string{ segment_name( name ? name : "" ) }.c_str( ) );
		}

		// a route name without the " (2)" that tells a second visit apart.
		std::string base_key( const char* name ) {
			std::string text{ name };
			const auto  open = text.rfind( " (" );
			if( open != std::string::npos && !text.empty( ) && text.back( ) == ')' )
				text.erase( open );

			return folded( text.c_str( ) );
		}

		// a map's file name after its mode and act ("sp_a1_intro1" is
		// "intro1", "mp_coop_doors" "doors"), folded.
		std::string file_key( const char* map ) {
			std::string text{ map };

			// drop the mode, or the act.
			if( starts_with( text, "mp_coop_" ) )
				text.erase( 0, 8 );
			else if( starts_with( text, "sp_a" ) && text.size( ) > 6 && text[ 5 ] == '_' )
				text.erase( 0, 6 );

			return folded( text.c_str( ) );
		}

		// "chapter3...", "ch3..." or "course3..." (coop): the chapter's number.
		bool numbered( const std::string& key, std::uint8_t chapter, bool coop ) {
			for( const char* word : { "chapter", "ch", "course" } ) {
				// coop calls them courses too.
				if( !coop && std::strcmp( word, "course" ) == 0 )
					continue;

				// the word and the number, with no further digit after them.
				const std::string number = word + std::to_string( chapter );
				if( starts_with( key, number.c_str( ) ) &&
				    ( key.size( ) == number.size( ) || !digit( key[ number.size( ) ] ) ) )
					return true;
			}

			return false;
		}

		bool coop_map( const char* map ) noexcept {
			return map && std::strncmp( map, "mp_", 3 ) == 0;
		}

		void add_map( const char** maps, std::size_t capacity, std::size_t& count, const char* map ) noexcept {
			if( count < capacity )
				maps[ count++ ] = map;
		}

		// single player: every map from the first to the last rule's.
		std::size_t single_player_maps( const fullgame::category_t& category, const char** maps,
		                                std::size_t capacity ) noexcept {
			const char*     last  = category.m_ends[ category.m_end_count - 1 ].m_map;
			const cm_map_t* all   = game_maps( );
			std::size_t     count = 0;
			bool            going = false;

			for( std::size_t index = 0; index < game_map_count; ++index ) {
				if( all[ index ].m_mode != cm_mode_t::single_player )
					continue;

				// the run's maps begin at its first one.
				going = going || std::strcmp( all[ index ].m_file, category.m_first_map ) == 0;
				if( !going )
					continue;

				add_map( maps, capacity, count, all[ index ].m_file );

				if( std::strcmp( all[ index ].m_file, last ) == 0 )
					break;
			}

			return count;
		}

		// a coop course: its chambers. a full game: the calibration course, then the hub and each course,
		// Art Therapy last when the run ends in it too.
		std::size_t coop_maps( const fullgame::category_t& category, const char** maps,
		                       std::size_t capacity ) noexcept {
			const std::uint8_t course    = fullgame::map_chapter( category.m_first_map );
			const bool         full_game = course == 0;
			std::uint8_t       first     = course;
			std::uint8_t       last      = course;
			std::size_t        count     = 0;

			// a full game runs the courses in order.
			if( full_game ) {
				first = 1;
				last  = category.m_end_count > 1 ? 6 : 5;
				add_map( maps, capacity, count, category.m_first_map );
			}

			for( std::uint8_t chapter = first; chapter <= last; ++chapter ) {
				if( full_game )
					add_map( maps, capacity, count, coop_hub );

				for( const cm_map_t& map : cm_maps ) {
					if( map.m_mode == cm_mode_t::coop && map.m_chapter == chapter )
						add_map( maps, capacity, count, map.m_file );
				}
			}

			return count;
		}

		// the maps a run of the category plays, in order.
		std::size_t route_maps( const fullgame::category_t& category, const char** maps,
		                        std::size_t capacity ) noexcept {
			return category.m_coop ? coop_maps( category, maps, capacity )
			                       : single_player_maps( category, maps, capacity );
		}

		// the first route split after from that the segment's name fits; -1 for none.
		std::int32_t find_by_name( const char* segment, const route_t& route, std::size_t from ) noexcept {
			for( std::size_t index = from; index < route.m_count; ++index ) {
				if( name_matches( segment, route.m_splits[ index ] ) )
					return static_cast< std::int32_t >( index );
			}

			return skipped;
		}

		// the name pass of match_segments; how many segments it placed.
		std::size_t match_by_name( const lss_run_t& run, const route_t& route, std::vector< std::int32_t >& match ) {
			match.assign( run.m_segments.size( ), skipped );
			std::size_t next   = 0;
			std::size_t placed = 0;

			// each segment takes the first split after the last one taken.
			for( std::size_t index = 0; index < run.m_segments.size( ); ++index ) {
				const std::int32_t found = find_by_name( run.m_segments[ index ].m_name.c_str( ), route, next );
				if( found == skipped )
					continue;

				match[ index ] = found;
				next           = static_cast< std::size_t >( found ) + 1;
				++placed;
			}

			return placed;
		}

		// the words of a category name, folded: "Co-op AMC (No SLA)" is co, op, amc, no, sla.
		std::vector< std::string > words( const std::string& text ) {
			std::vector< std::string > out;
			std::string                word;

			for( const char raw : text ) {
				const char character = lowercase( raw );
				if( alphanumeric( character ) ) {
					word += character;
					continue;
				}

				if( !word.empty( ) )
					out.push_back( std::move( word ) );

				word.clear( );
			}

			if( !word.empty( ) )
				out.push_back( std::move( word ) );

			return out;
		}

		// the number after a word ("chapter 3", "chapter3", "ch3"); 0 without one.
		int number_after( const std::vector< std::string >& list, const char* prefix ) {
			const std::size_t length = std::strlen( prefix );

			for( std::size_t index = 0; index < list.size( ); ++index ) {
				const std::string& word = list[ index ];
				if( word.compare( 0, length, prefix ) != 0 )
					continue;

				// the number is the word's end, or the next word.
				std::string rest;

				if( word.size( ) > length )
					rest = word.substr( length );
				else if( index + 1 < list.size( ) )
					rest = list[ index + 1 ];

				if( !rest.empty( ) && rest.size( ) <= 2 && std::all_of( rest.begin( ), rest.end( ), &digit ) )
					return std::atoi( rest.c_str( ) );
			}

			return 0;
		}

		bool contains_word( const std::vector< std::string >& list, const char* word ) {
			return std::find( list.begin( ), list.end( ), word ) != list.end( );
		}

		// a word that only a coop category has.
		bool names_coop( const std::vector< std::string >& list ) {
			for( const char* word : { "coop", "cooperative", "amc", "course", "courses" } ) {
				if( contains_word( list, word ) )
					return true;
			}

			return false;
		}

		// first directly followed by second.
		bool joined_words( const std::vector< std::string >& list, const char* first, const char* second ) {
			for( std::size_t index = 0; index + 1 < list.size( ); ++index ) {
				if( list[ index ] == first && list[ index + 1 ] == second )
					return true;
			}

			return false;
		}

		// the category the name says; null when it names none.
		const fullgame::category_t* category_by_name( const std::string& name ) {
			const std::vector< std::string > list = words( name );

			// coop or single player, the glitch rule, and the chapter or course.
			const bool solo    = contains_word( list, "solo" );
			const bool coop    = solo || names_coop( list ) || joined_words( list, "co", "op" );
			const bool no_sla  = contains_word( list, "nosla" ) || joined_words( list, "no", "sla" );
			const bool sla     = !no_sla && contains_word( list, "sla" );
			int        chapter = number_after( list, "chapter" );
			const int  course  = number_after( list, "course" );
			char       id[ 24 ]{ };

			if( !chapter )
				chapter = number_after( list, "ch" );

			// put the id together from them.
			if( coop ) {
				if( course >= 1 && course <= 6 )
					std::snprintf( id, sizeof( id ), "%s_c%d", solo ? "solo" : "coop", course );
				else if( solo )
					copy_text( id, "solo" );
				else if( joined_words( list, "all", "courses" ) || contains_word( list, "ac" ) )
					copy_text( id, "coop_all" );
				else if( contains_word( list, "any" ) && !contains_word( list, "amc" ) )
					copy_text( id, "coop_any" );
				else
					copy_text( id, "coop_amc" );
			}
			else if( chapter >= 1 && chapter <= 9 )
				std::snprintf( id, sizeof( id ), "%s_ch%d", sla ? "sp_sla" : "sp", chapter );
			else if( sla )
				copy_text( id, "sp_sla" );
			else if( no_sla || contains_word( list, "sp" ) || contains_word( list, "singleplayer" ) ||
			         joined_words( list, "single", "player" ) || contains_word( list, "inbounds" ) ||
			         contains_word( list, "glitchless" ) || contains_word( list, "oob" ) )
				copy_text( id, "sp" );

			return id[ 0 ] ? fullgame::find_category( id, true ) : nullptr;
		}

		// the splits added so far under the names the timer gives them.
		using named_splits_t = std::array< timer::live_split_t, max_route >;

		void add_split( route_t& route, named_splits_t& named, const char* name, const char* map,
		                std::uint8_t chapter ) {
			if( route.m_count >= max_route )
				return;

			route_split_t& split = route.m_splits[ route.m_count ];
			fullgame::unique_split_name( named.data( ), route.m_count, name, split.m_name, sizeof( split.m_name ) );
			split.m_map     = map;
			split.m_chapter = chapter;
			copy_text( named[ route.m_count ].m_split.m_name, split.m_name );
			++route.m_count;
		}

		// do the file's segments fit the category's chapter splits better than its map splits?
		bool better_as_chapters( const lss_run_t& run, const fullgame::category_t& category ) {
			route_t maps;
			route_t chapters;
			category_route( category, false, maps );
			category_route( category, true, chapters );

			const std::size_t by_map     = name_score( run, maps );
			const std::size_t by_chapter = name_score( run, chapters );

			// on a tie, the segment count decides.
			const bool only_chapter_count = run.m_segments.size( ) == chapters.m_count &&
			                                run.m_segments.size( ) != maps.m_count;

			return by_chapter > by_map || ( by_chapter == by_map && only_chapter_count );
		}
	}

	void category_route( const fullgame::category_t& category, bool chapters, route_t& route ) noexcept {
		route = { };
		std::array< const char*, max_route > maps{ };

		const std::size_t map_count = route_maps( category, maps.data( ), maps.size( ) );
		if( map_count == 0 )
			return;

		// named as the timer names them, a second visit's with " (2)".
		named_splits_t named{ };
		char           name[ max_store_split_name ];

		if( !chapters ) {
			for( std::size_t index = 0; index < map_count; ++index ) {
				fullgame::map_split_name( maps[ index ], name, sizeof( name ) );
				add_split( route, named, name, maps[ index ], fullgame::map_chapter( maps[ index ] ) );
			}

			return;
		}

		// a chapter splits where the next one begins; the maps outside one
		// (coop's hub) count in the one before.
		const char*  segment_map     = maps[ 0 ];
		std::uint8_t segment_chapter = fullgame::map_chapter( maps[ 0 ] );

		for( std::size_t index = 1; index < map_count; ++index ) {
			const std::uint8_t chapter = fullgame::map_chapter( maps[ index ] );
			if( chapter == 0 || chapter == segment_chapter )
				continue;

			fullgame::chapter_split_name( segment_chapter, category.m_coop, segment_map, name, sizeof( name ) );
			add_split( route, named, name, segment_map, segment_chapter );
			segment_map     = maps[ index ];
			segment_chapter = chapter;
		}

		fullgame::chapter_split_name( segment_chapter, category.m_coop, segment_map, name, sizeof( name ) );
		add_split( route, named, name, segment_map, segment_chapter );
	}

	std::string_view segment_name( std::string_view name, std::string_view* section ) noexcept {
		if( section )
			*section = { };
		while( !name.empty( ) && name.front( ) == '-' )
			name.remove_prefix( 1 );

		if( !name.empty( ) && name.front( ) == '{' ) {
			const std::size_t end = name.find( '}' );
			if( end != std::string_view::npos && end + 1 < name.size( ) ) {
				if( section )
					*section = name.substr( 1, end - 1 );

				name.remove_prefix( end + 1 );
			}
		}

		return name;
	}

	std::string section_opened( const lss_run_t& run, std::size_t index ) {
		// a section opens after the previous one's last segment (a name
		// without a leading '-'), and ends at the first such name.
		const auto ends = []( const std::string& name ) { return name.empty( ) || name.front( ) != '-'; };
		if( index >= run.m_segments.size( ) || ( index > 0 && !ends( run.m_segments[ index - 1 ].m_name ) ) )
			return { };

		for( std::size_t last = index; last < run.m_segments.size( ); ++last ) {
			if( !ends( run.m_segments[ last ].m_name ) )
				continue;

			std::string_view section;
			segment_name( run.m_segments[ last ].m_name, &section );

			// a lone segment is its own section only when it names one.
			return last == index && section.empty( ) ? std::string{ } : std::string{ section };
		}

		return { };
	}

	// what has to hold is a map and some letters.
	bool name_matches( const char* segment, const route_split_t& split ) noexcept {
		if( !segment || !split.m_map )
			return false;

		const std::string key = segment_key( segment );
		if( key.empty( ) )
			return false;

		// the split's own name, a second visit's included.
		if( key == base_key( split.m_name ) )
			return true;

		// a chapter split: its number, or a name that starts with it
		// ("Chapter 2: The Cold Boot").
		const bool coop = coop_map( split.m_map );

		const char* chapter_name = cm_chapter_name( coop ? cm_mode_t::coop : cm_mode_t::single_player,
		                                            split.m_chapter );
		if( chapter_name && std::strcmp( chapter_name, split.m_name ) == 0 )
			return numbered( key, split.m_chapter, coop ) || ends_with( key, folded( chapter_name ).c_str( ) );

		// the map's file name, or a runner's own name for it.
		if( key == file_key( split.m_map ) || key == folded( split.m_map ) )
			return true;

		for( const alias_t& alias : aliases ) {
			if( std::strcmp( alias.m_map, split.m_map ) == 0 && key == folded( alias.m_name ) )
				return true;
		}

		return false;
	}

	void match_segments( const lss_run_t& run, const route_t& route, std::vector< std::int32_t >& match ) {
		// names first.
		match_by_name( run, route, match );

		if( run.m_segments.size( ) != route.m_count )
			return;

		// the same count: the rest go by position, where that keeps the order.
		std::vector< bool > taken( route.m_count, false );

		for( const std::int32_t split : match ) {
			if( split != skipped )
				taken[ static_cast< std::size_t >( split ) ] = true;
		}

		std::int32_t before = skipped;

		for( std::size_t index = 0; index < match.size( ); ++index ) {
			if( match[ index ] != skipped ) {
				before = match[ index ];
				continue;
			}

			std::int32_t after = static_cast< std::int32_t >( route.m_count );

			// the next split a name took.
			for( std::size_t next = index + 1; next < match.size( ); ++next ) {
				if( match[ next ] != skipped ) {
					after = match[ next ];
					break;
				}
			}

			const auto position = static_cast< std::int32_t >( index );
			if( !taken[ index ] && position > before && position < after ) {
				match[ index ] = position;
				taken[ index ] = true;
				before         = position;
			}
		}
	}

	std::size_t name_score( const lss_run_t& run, const route_t& route ) noexcept {
		std::vector< std::int32_t > match;
		return match_by_name( run, route, match );
	}

	const fullgame::category_t* guess_category( const lss_run_t& run, bool& chapters ) {
		chapters                   = false;
		std::string with_variables = run.m_category;

		// the variables' values may say what the category name leaves out.
		for( const lss_variable_t& variable : run.m_variables )
			with_variables += " " + variable.m_value;

		for( const std::string& name : { run.m_category, with_variables } ) {
			if( const fullgame::category_t* named = category_by_name( name ) ) {
				chapters = better_as_chapters( run, *named );
				return named;
			}
		}

		// no name to go by: the route the segment names fit best, when at
		// least half of them do.
		const fullgame::category_t* best = nullptr;
		std::size_t                 best_score{ };

		route_t route;

		for( const fullgame::category_t& category : fullgame::categories ) {
			for( const bool by_chapter : { false, true } ) {
				category_route( category, by_chapter, route );
				const std::size_t score = name_score( run, route );
				if( score > best_score ) {
					best       = &category;
					best_score = score;
					chapters   = by_chapter;
				}
			}
		}

		if( best_score < 2 || best_score * 2 < run.m_segments.size( ) ) {
			chapters = false;
			return nullptr;
		}

		return best;
	}

	void guess_setup( const lss_run_t& run, bool& betsrighter, bool& fly ) {
		std::vector< std::string > list = words( run.m_category );

		// every word of the category name and the variables.

		for( const lss_variable_t& variable : run.m_variables ) {
			for( std::string& word : words( variable.m_name + " " + variable.m_value ) )
				list.push_back( std::move( word ) );
		}

		for( std::size_t index = 0; index < list.size( ); ++index ) {
			// "no" or "without" in front turns it off.
			const bool on = index == 0 || ( list[ index - 1 ] != "no" && list[ index - 1 ] != "without" );

			if( list[ index ] == "betsrighter" || list[ index ] == "bets" )
				betsrighter = on;
			else if( list[ index ] == "fly" )
				fly = on;
		}
	}
}
