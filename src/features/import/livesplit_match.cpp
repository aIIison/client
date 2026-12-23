#include "livesplit_match.h"

#include "game_maps.h"
#include "store_schema.h"
#include "text.h"
#include "run/timer.h"

#include <algorithm>
#include <climits>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>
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

		// lowercase letters and digits only: "Laser vs. Turret" is "laservsturret".
		std::string folded( const char* text ) {
			std::string out;

			for( const char* at = text; at && *at; ++at ) {
				const char character = lowercase( *at );
				if( ( character >= 'a' && character <= 'z' ) || ( character >= '0' && character <= '9' ) )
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
			if( starts_with( text, "mp_coop_" ) )
				text.erase( 0, 8 );
			else if( starts_with( text, "sp_a" ) && text.size( ) > 6 && text[ 5 ] == '_' )
				text.erase( 0, 6 );

			return folded( text.c_str( ) );
		}

		// "chapter3...", "ch3..." or "course3..." (coop): the chapter's number.
		bool numbered( const std::string& key, std::uint8_t chapter, bool coop ) {
			for( const char* word : { "chapter", "ch", "course" } ) {
				if( !coop && std::strcmp( word, "course" ) == 0 )
					continue;

				const std::string number = word + std::to_string( chapter );
				if( starts_with( key, number.c_str( ) ) &&
				    ( key.size( ) == number.size( ) || key[ number.size( ) ] < '0' || key[ number.size( ) ] > '9' ) )
					return true;
			}

			return false;
		}

		bool coop_map( const char* map ) noexcept {
			return map && std::strncmp( map, "mp_", 3 ) == 0;
		}

		// the maps a run of the category plays, in order.
		std::size_t route_maps( const fullgame::category_t& category, const char** maps,
		                        std::size_t capacity ) noexcept {
			std::size_t count = 0;
			const auto  add   = [ & ]( const char* map ) {
                if( count < capacity )
                    maps[ count++ ] = map;
			};

			if( !category.m_coop ) {
				// single player: every map from the first to the last rule's.
				const char*     last  = category.m_ends[ category.m_end_count - 1 ].m_map;
				const cm_map_t* all   = game_maps( );
				bool            going = false;

				for( std::size_t index = 0; index < game_map_count; ++index ) {
					if( all[ index ].m_mode != cm_mode_t::single_player )
						continue;

					going = going || std::strcmp( all[ index ].m_file, category.m_first_map ) == 0;
					if( !going )
						continue;

					add( all[ index ].m_file );

					if( std::strcmp( all[ index ].m_file, last ) == 0 )
						break;
				}

				return count;
			}

			// a coop course: its chambers. a full game: the calibration
			// course, then the hub and each course, Art Therapy last when
			// the run ends in it too.
			const std::uint8_t course = fullgame::map_chapter( category.m_first_map );
			const std::uint8_t first  = course ? course : 1;
			const std::uint8_t last   = course ? course : category.m_end_count > 1 ? 6 : 5;

			const bool full_game = course == 0;
			if( full_game )
				add( category.m_first_map );

			for( std::uint8_t chapter = first; chapter <= last; ++chapter ) {
				if( full_game )
					add( coop_hub );

				for( const cm_map_t& map : cm_maps ) {
					if( map.m_mode == cm_mode_t::coop && map.m_chapter == chapter )
						add( map.m_file );
				}
			}

			return count;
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

		// the category's id among the categories.
		const fullgame::category_t* category_by_id( const char* id ) noexcept {
			return fullgame::find_category( id, true );
		}

		// the words of a category name, folded: "Co-op AMC (No SLA)" is co, op, amc, no, sla.
		std::vector< std::string > words( const std::string& text ) {
			std::vector< std::string > out;
			std::string                word;

			for( const char raw : text ) {
				const char character = lowercase( raw );
				if( ( character >= 'a' && character <= 'z' ) || ( character >= '0' && character <= '9' ) ) {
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

				const std::string rest = word.size( ) > length      ? word.substr( length )
				                         : index + 1 < list.size( ) ? list[ index + 1 ]
				                                                    : std::string{ };
				if( !rest.empty( ) && rest.size( ) <= 2 && std::all_of( rest.begin( ), rest.end( ), []( char digit ) {
					    return digit >= '0' && digit <= '9';
				    } ) )
					return std::atoi( rest.c_str( ) );
			}

			return 0;
		}

		// the category the name says; null when it names none.
		const fullgame::category_t* category_by_name( const std::string& name ) {
			const std::vector< std::string > list = words( name );
			const auto                       has  = [ & ]( const char* word ) {
                return std::find( list.begin( ), list.end( ), word ) != list.end( );
			};

			const auto joined = [ & ]( const char* first, const char* second ) {
				for( std::size_t index = 0; index + 1 < list.size( ); ++index ) {
					if( list[ index ] == first && list[ index + 1 ] == second )
						return true;
				}

				return false;
			};

			const bool solo = has( "solo" );
			const bool coop = solo || has( "coop" ) || joined( "co", "op" ) || has( "cooperative" ) || has( "amc" ) ||
			                  has( "course" ) || has( "courses" );
			const bool no_sla  = has( "nosla" ) || joined( "no", "sla" );
			const bool sla     = !no_sla && has( "sla" );
			const int  chapter = number_after( list, "chapter" ) ? number_after( list, "chapter" )
			                                                     : number_after( list, "ch" );
			const int  course  = number_after( list, "course" );
			char       id[ 24 ]{ };

			if( coop ) {
				if( course >= 1 && course <= 6 )
					std::snprintf( id, sizeof( id ), "%s_c%d", solo ? "solo" : "coop", course );
				else if( solo )
					copy_text( id, "solo" );
				else if( joined( "all", "courses" ) || has( "ac" ) )
					copy_text( id, "coop_all" );
				else if( has( "any" ) && !has( "amc" ) )
					copy_text( id, "coop_any" );
				else
					copy_text( id, "coop_amc" );
			}
			else if( chapter >= 1 && chapter <= 9 )
				std::snprintf( id, sizeof( id ), "%s_ch%d", sla ? "sp_sla" : "sp", chapter );
			else if( sla )
				copy_text( id, "sp_sla" );
			else if( no_sla || has( "sp" ) || has( "singleplayer" ) || joined( "single", "player" ) ||
			         has( "inbounds" ) || has( "glitchless" ) || has( "oob" ) )
				copy_text( id, "sp" );

			return id[ 0 ] ? category_by_id( id ) : nullptr;
		}
	}

	void category_route( const fullgame::category_t& category, bool chapters, route_t& route ) noexcept {
		route = { };
		std::array< const char*, max_route > maps{ };

		const std::size_t map_count = route_maps( category, maps.data( ), maps.size( ) );
		if( map_count == 0 )
			return;

		// named as the timer names them, a second visit's with " (2)".
		std::array< timer::live_split_t, max_route > named{ };
		const auto add = [ & ]( const char* name, const char* map, std::uint8_t chapter ) {
			if( route.m_count >= max_route )
				return;

			route_split_t& split = route.m_splits[ route.m_count ];
			fullgame::unique_split_name( named.data( ), route.m_count, name, split.m_name, sizeof( split.m_name ) );
			split.m_map     = map;
			split.m_chapter = chapter;
			copy_text( named[ route.m_count ].m_split.m_name, split.m_name );
			++route.m_count;
		};

		char name[ max_store_split_name ];

		if( !chapters ) {
			for( std::size_t index = 0; index < map_count; ++index ) {
				fullgame::map_split_name( maps[ index ], name, sizeof( name ) );
				add( name, maps[ index ], fullgame::map_chapter( maps[ index ] ) );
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
			add( name, segment_map, segment_chapter );
			segment_map     = maps[ index ];
			segment_chapter = chapter;
		}

		fullgame::chapter_split_name( segment_chapter, category.m_coop, segment_map, name, sizeof( name ) );
		add( name, segment_map, segment_chapter );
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

	bool name_matches( const char* segment, const route_split_t& split ) noexcept {
		if( !segment || !split.m_map )
			return false;

		const std::string key = segment_key( segment );
		if( key.empty( ) )
			return false;

		if( key == base_key( split.m_name ) )
			return true;

		// a chapter split: its number, or a name that starts with it
		// ("Chapter 2: The Cold Boot").
		const bool coop = coop_map( split.m_map );

		const char* chapter_name = cm_chapter_name( coop ? cm_mode_t::coop : cm_mode_t::single_player,
		                                            split.m_chapter );
		if( chapter_name && std::strcmp( chapter_name, split.m_name ) == 0 )
			return numbered( key, split.m_chapter, coop ) || ends_with( key, folded( chapter_name ).c_str( ) );

		if( key == file_key( split.m_map ) || key == folded( split.m_map ) )
			return true;

		for( const alias_t& alias : aliases ) {
			if( std::strcmp( alias.m_map, split.m_map ) == 0 && key == folded( alias.m_name ) )
				return true;
		}

		return false;
	}

	void match_segments( const lss_run_t& run, const route_t& route, std::vector< std::int32_t >& match ) {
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
		route_t    maps;
		route_t    chapter_route;
		const auto better_chapters = [ & ]( const fullgame::category_t& category ) {
			category_route( category, false, maps );
			category_route( category, true, chapter_route );
			const std::size_t by_map     = name_score( run, maps );
			const std::size_t by_chapter = name_score( run, chapter_route );

			return by_chapter > by_map || ( by_chapter == by_map && run.m_segments.size( ) == chapter_route.m_count &&
			                                run.m_segments.size( ) != maps.m_count );
		};

		chapters                   = false;
		std::string with_variables = run.m_category;

		for( const lss_variable_t& variable : run.m_variables )
			with_variables += " " + variable.m_value;

		for( const std::string& name : { run.m_category, with_variables } ) {
			if( const fullgame::category_t* named = category_by_name( name ) ) {
				chapters = better_chapters( *named );
				return named;
			}
		}

		// no name to go by: the route the segment names fit best, when at
		// least half of them do.
		const fullgame::category_t* best = nullptr;
		std::size_t                 best_score{ };

		for( const fullgame::category_t& category : fullgame::categories ) {
			for( const bool by_chapter : { false, true } ) {
				category_route( category, by_chapter, maps );
				const std::size_t score = name_score( run, maps );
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

		for( const lss_variable_t& variable : run.m_variables ) {
			for( std::string& word : words( variable.m_name + " " + variable.m_value ) )
				list.push_back( std::move( word ) );
		}

		for( std::size_t index = 0; index < list.size( ); ++index ) {
			const bool on = index == 0 || ( list[ index - 1 ] != "no" && list[ index - 1 ] != "without" );

			if( list[ index ] == "betsrighter" || list[ index ] == "bets" )
				betsrighter = on;
			else if( list[ index ] == "fly" )
				fly = on;
		}
	}

	void build_import( const lss_run_t& run, const fullgame::category_t& category, const char* store_key,
	                   const route_t& route, const std::vector< std::int32_t >& match, import_plan_t& plan ) {
		plan                    = { };
		splits_import_t& import = plan.m_import;
		copy_text( import.m_source, store_source );
		copy_text( import.m_map, category.m_first_map );
		copy_text( import.m_category, store_key );
		import.m_pb_ticks = run.m_segments.empty( ) ? no_time : run.m_segments.back( ).m_pb_ticks;

		const std::size_t count = std::min( run.m_segments.size( ), match.size( ) );
		std::int32_t      last  = no_time;

		for( std::size_t index = 0; index < count; ++index ) {
			const lss_segment_t& segment = run.m_segments[ index ];
			const std::int32_t   split   = match[ index ];
			if( split == skipped || static_cast< std::size_t >( split ) >= route.m_count )
				continue;

			const char* name = route.m_splits[ split ].m_name;

			if( segment.m_pb_ticks != no_time && segment.m_pb_ticks > last ) {
				split_t pb{ };
				copy_text( pb.m_name, name );
				pb.m_ticks = segment.m_pb_ticks;
				plan.m_pb_splits.push_back( pb );
				last = segment.m_pb_ticks;
			}

			// the segment is its split's whole segment only when it starts
			// where the split's does.
			const bool whole = index == 0 ? split == 0
			                              : match[ index - 1 ] != skipped && match[ index - 1 ] == split - 1;
			if( whole && segment.m_gold_ticks != no_time ) {
				split_t gold{ };
				copy_text( gold.m_name, name );
				gold.m_ticks = segment.m_gold_ticks;
				plan.m_golds.push_back( gold );
			}
		}

		// each finished attempt that beat every one before it, oldest first;
		// the PB too when the history no longer holds it.
		std::vector< lss_attempt_t > attempts = run.m_attempts;
		std::stable_sort(
		    attempts.begin( ), attempts.end( ),
		    []( const lss_attempt_t& left, const lss_attempt_t& right ) { return left.m_id < right.m_id; } );
		std::int32_t best = no_time;
		std::int64_t latest{ };

		for( const lss_attempt_t& attempt : attempts ) {
			latest = std::max( latest, attempt.m_ended_at );

			if( attempt.m_ticks == no_time )
				continue;

			++import.m_finished;

			if( best != no_time && attempt.m_ticks >= best )
				continue;

			pb_t pb{ };
			copy_text( pb.m_map, import.m_map );
			copy_text( pb.m_category, import.m_category );
			pb.m_ticks          = attempt.m_ticks;
			pb.m_previous_ticks = best;
			pb.m_set_at         = attempt.m_ended_at;
			plan.m_history.push_back( pb );
			best = attempt.m_ticks;
		}

		if( import.m_pb_ticks != no_time && ( best == no_time || import.m_pb_ticks < best ) ) {
			pb_t pb{ };
			copy_text( pb.m_map, import.m_map );
			copy_text( pb.m_category, import.m_category );
			pb.m_ticks          = import.m_pb_ticks;
			pb.m_previous_ticks = best;
			pb.m_set_at         = latest;
			plan.m_history.push_back( pb );
		}

		std::reverse( plan.m_history.begin( ), plan.m_history.end( ) );

		if( plan.m_history.size( ) > max_store_history )
			plan.m_history.resize( max_store_history );

		// the dated attempts come as attempts of their own (build_attempts).
		std::uint32_t own_attempts{ };
		std::uint32_t own_finished{ };

		for( const lss_attempt_t& attempt : attempts ) {
			if( !dated( attempt ) )
				continue;

			++own_attempts;
			own_finished += attempt.m_ticks != no_time ? 1 : 0;
		}

		import.m_attempts = std::max< std::uint32_t >( run.m_attempt_count,
		                                               static_cast< std::uint32_t >( attempts.size( ) ) ) -
		                    own_attempts;
		import.m_finished = std::min( import.m_finished - own_finished, import.m_attempts );
	}

	bool dated( const lss_attempt_t& attempt ) noexcept {
		return attempt.m_started_at > 0 || attempt.m_ended_at > 0;
	}

	namespace {
		// when an attempt started and ended; a missing one is the other.
		std::int64_t started( const lss_attempt_t& attempt ) noexcept {
			return attempt.m_started_at > 0 ? attempt.m_started_at : attempt.m_ended_at;
		}

		std::int64_t ended( const lss_attempt_t& attempt ) noexcept {
			return std::max( attempt.m_ended_at, started( attempt ) );
		}

		// the sessions of attempts (start, end) in start order.
		std::uint32_t count_sessions( const std::vector< std::pair< std::int64_t, std::int64_t > >& spans ) noexcept {
			std::uint32_t sessions{ };
			std::int64_t  last_end{ };

			for( const auto& [ start, end ] : spans ) {
				if( sessions == 0 || start - last_end > session_gap_seconds )
					++sessions;

				last_end = std::max( last_end, end );
			}

			return sessions;
		}
	}

	history_summary_t summarize_history( const lss_run_t& run ) {
		history_summary_t                                      summary{ };
		std::vector< std::pair< std::int64_t, std::int64_t > > spans;

		for( const lss_attempt_t& attempt : run.m_attempts ) {
			if( !dated( attempt ) )
				continue;

			++summary.m_attempts;
			summary.m_finished += attempt.m_ticks != no_time ? 1 : 0;

			// as group_sessions sees it: a finished run ends with its time.
			const std::int64_t start = started( attempt );
			spans.emplace_back( start, attempt.m_ticks != no_time ? start + attempt.m_ticks / store_ticks_per_second
			                                                      : ended( attempt ) );
		}

		std::sort( spans.begin( ), spans.end( ) );
		summary.m_resets   = summary.m_attempts - summary.m_finished;
		summary.m_sessions = count_sessions( spans );

		if( !spans.empty( ) ) {
			summary.m_first_at = spans.front( ).first;
			summary.m_last_at  = spans.back( ).first;
		}

		return summary;
	}

	void build_attempts( const lss_run_t& run, const fullgame::category_t& category, const char* store_key,
	                     const route_t& route, const std::vector< std::int32_t >& match,
	                     std::vector< imported_attempt_t >& attempts, std::vector< split_t >& splits ) {
		// each dated attempt's row, found by its id.
		std::vector< const lss_attempt_t* > dated_attempts;

		for( const lss_attempt_t& attempt : run.m_attempts ) {
			if( dated( attempt ) )
				dated_attempts.push_back( &attempt );
		}

		std::stable_sort( dated_attempts.begin( ), dated_attempts.end( ),
		                  []( const lss_attempt_t* left, const lss_attempt_t* right ) {
			                  return started( *left ) < started( *right );
		                  } );
		std::unordered_map< std::int32_t, std::size_t > by_id;
		by_id.reserve( dated_attempts.size( ) );

		for( std::size_t index = 0; index < dated_attempts.size( ); ++index )
			by_id.emplace( dated_attempts[ index ]->m_id, index );

		// every attempt's segment times, absent where it has none.
		constexpr std::int32_t      absent = INT32_MIN;
		const std::size_t           width  = run.m_segments.size( );
		std::vector< std::int32_t > times( dated_attempts.size( ) * width, absent );
		std::vector< std::size_t >  reached( dated_attempts.size( ), 0 );

		for( std::size_t segment = 0; segment < width; ++segment ) {
			for( const lss_time_t& time : run.m_segments[ segment ].m_history ) {
				const auto found = by_id.find( time.m_attempt );
				if( found == by_id.end( ) )
					continue;

				times[ found->second * width + segment ] = time.m_ticks;
				reached[ found->second ]                 = std::max( reached[ found->second ], segment + 1 );
			}
		}

		attempts.reserve( attempts.size( ) + dated_attempts.size( ) );
		const std::size_t count = std::min( width, match.size( ) );

		for( std::size_t index = 0; index < dated_attempts.size( ); ++index ) {
			const lss_attempt_t& source   = *dated_attempts[ index ];
			const bool           finished = source.m_ticks != no_time;
			imported_attempt_t   out{ };
			copy_text( out.m_attempt.m_map, category.m_first_map );
			copy_text( out.m_attempt.m_category, store_key );
			out.m_attempt.m_result     = finished ? attempt_result_t::finished : attempt_result_t::reset;
			out.m_attempt.m_started_at = started( source );
			out.m_attempt.m_coop       = category.m_coop;
			out.m_first_split          = static_cast< std::uint32_t >( splits.size( ) );

			// the cumulative time at each matched segment it finished: a
			// skipped split's time counts in the next one's segment.
			const std::size_t last       = finished ? count : std::min( reached[ index ], count );
			std::int32_t      cumulative = 0;
			std::int32_t      latest     = 0;

			for( std::size_t segment = 0; segment < last; ++segment ) {
				const std::int32_t time  = times[ index * width + segment ];
				const bool         known = time != absent && time != no_time;
				if( known ) {
					cumulative += time;
					latest = cumulative;
				}

				const std::int32_t split = match[ segment ];
				if( split == skipped || static_cast< std::size_t >( split ) >= route.m_count ||
				    out.m_split_count >= max_store_splits )
					continue;

				split_t& at = splits.emplace_back( );
				copy_text( at.m_name, route.m_splits[ split ].m_name );
				at.m_ticks = known ? cumulative : no_time;
				++out.m_split_count;
			}

			// a reset's time: how long it ran, wall clock, and at least its last split.
			const std::int64_t ran = ( ended( source ) - started( source ) ) * store_ticks_per_second;
			out.m_attempt.m_ticks =
			    finished ? source.m_ticks
			             : std::max< std::int32_t >(
			                   latest, static_cast< std::int32_t >( std::min< std::int64_t >( ran, INT32_MAX ) ) );
			attempts.push_back( out );
		}
	}

	std::uint32_t group_sessions( std::vector< imported_attempt_t >& attempts ) {
		std::stable_sort( attempts.begin( ), attempts.end( ),
		                  []( const imported_attempt_t& left, const imported_attempt_t& right ) {
			                  return left.m_attempt.m_started_at < right.m_attempt.m_started_at;
		                  } );
		std::uint32_t sessions{ };
		std::int64_t  last_end{ };

		for( imported_attempt_t& attempt : attempts ) {
			const std::int64_t start = attempt.m_attempt.m_started_at;
			if( sessions == 0 || start - last_end > session_gap_seconds )
				++sessions;

			attempt.m_session = sessions - 1;
			last_end          = std::max( last_end, start + attempt.m_attempt.m_ticks / store_ticks_per_second );
		}

		return sessions;
	}

	bool offset_differs( const lss_run_t& run, std::int32_t start_ticks ) noexcept {
		return std::abs( run.m_offset_ticks - start_ticks ) > static_cast< std::int32_t >( store_ticks_per_second );
	}
}
