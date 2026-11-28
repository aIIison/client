#include "clock.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "triggers/triggers.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace p2sr::tests {
	namespace {
		namespace fs = std::filesystem;
		using namespace triggers;

		std::string fixture( const char* name ) {
			return fixture_path( ( std::string{ "data/triggers/" } + name ).c_str( ) );
		}

		bool import_fixture( const char* name, trigger_set_t& set ) {
			const std::string            text = read_text( fixture( name ) );
			std::vector< trigger_set_t > sets;
			std::string                  error;
			if( text.empty( ) || !import_sar( text.data( ), text.size( ), sets, error ) || sets.size( ) != 1 ) {
				std::printf( "  %s: %s\n", name, error.c_str( ) );
				return false;
			}
			set = sets[ 0 ];
			return true;
		}

		// a cfg as comparable lines: comments and blank lines dropped, every
		// command's key=value options sorted and numbers written the one way,
		// so a re-export matches whatever order and spelling the original used.
		std::vector< std::string > normalized( const std::string& text ) {
			std::vector< std::string > lines;
			std::istringstream         stream( text );
			std::string                line;
			while( std::getline( stream, line ) ) {
				const std::size_t comment = line.find( "//" );
				if( comment != std::string::npos )
					line.erase( comment );

				std::vector< std::string > tokens, options;
				std::string                token;
				bool                       quoted = false;
				for( const char value : line + ' ' ) {
					if( value == '"' ) {
						quoted = !quoted;
						continue;
					}
					if( !quoted && ( value == ' ' || value == '\t' || value == '\r' ) ) {
						if( !token.empty( ) ) {
							const std::size_t equals = token.find( '=' );
							const std::string key    = equals == std::string::npos ? "" : token.substr( 0, equals );
							if( key == "center" || key == "size" || key == "angle" ) {
								std::string numbers;
								std::size_t start = equals + 1;
								while( start <= token.size( ) ) {
									const std::size_t comma = token.find( ',', start );
									numbers += ( numbers.empty( ) ? "" : "," ) + format_decimal( std::strtof( token.substr( start, comma - start ).c_str( ), nullptr ) );
									if( comma == std::string::npos )
										break;
									start = comma + 1;
								}
								token = key + "=" + numbers;
							}
							( equals != std::string::npos && !tokens.empty( ) && tokens[ 0 ] != "sar_on_load" ? options : tokens ).push_back( token );
						}
						token.clear( );
						continue;
					}
					token += value;
				}
				if( tokens.empty( ) )
					continue;

				std::sort( options.begin( ), options.end( ) );
				std::string joined;
				for( const std::string& part : tokens )
					joined += part + "|";
				for( const std::string& part : options )
					joined += part + "|";
				lines.push_back( joined );
			}

			return lines;
		}

		// import, export, import again: the same set and the same commands.
		bool round_trips( const std::string& original, const char* label ) {
			std::vector< trigger_set_t > sets, again;
			std::string                  error;
			if( !import_sar( original.data( ), original.size( ), sets, error ) || sets.empty( ) ) {
				std::printf( "  %s: import failed: %s\n", label, error.c_str( ) );
				return false;
			}

			std::string exported;
			for( const trigger_set_t& set : sets )
				exported += export_sar( set );
			if( !import_sar( exported.data( ), exported.size( ), again, error ) || again.size( ) != sets.size( ) ) {
				std::printf( "  %s: re-import failed: %s\n", label, error.c_str( ) );
				return false;
			}
			for( std::size_t index = 0; index < sets.size( ); ++index ) {
				if( write_set( sets[ index ] ) != write_set( again[ index ] ) ) {
					std::printf( "  %s: the set changed on the way through\n", label );
					return false;
				}
			}
			if( normalized( original ) != normalized( exported ) ) {
				std::printf( "  %s: the exported commands differ from the original\n", label );
				return false;
			}

			// and through our own format.
			for( const trigger_set_t& set : sets ) {
				const std::string json = write_set( set );
				trigger_set_t     read;
				if( !read_set( json.data( ), json.size( ), read, error ) || write_set( read ) != json ) {
					std::printf( "  %s: JSON round trip failed: %s\n", label, error.c_str( ) );
					return false;
				}
			}

			return true;
		}

		bool test_names_and_numbers( ) {
			rule_kind_t kind{ };
			action_t    action{ };
			const bool  names = parse_kind( "fly", kind, true ) && kind == rule_kind_t::crouch_fly && !parse_kind( "fly", kind ) && parse_kind( "crouch_fly", kind ) &&
			                   std::strcmp( sar_kind_name( rule_kind_t::crouch_fly ), "fly" ) == 0 && parse_action( "force_start", action ) && action == action_t::force_start &&
			                   !parse_action( "jump", action ) && kind_name( rule_kind_t::count ) == nullptr;

			return names && format_decimal( 0.031f ) == "0.031" && format_decimal( -10272.05f ) == "-10272.05" && format_decimal( 65536.0f ) == "65536" && format_decimal( 0.0f ) == "0" &&
			       format_decimal( 127.99f ) == "127.99" && format_decimal( 1e10f ) == "10000000000" && format_decimal( -0.5f ) == "-0.5";
		}

		bool test_zones_and_names( ) {
			// a long thin box along x, then turned 90 degrees: along y.
			zone_t     zone{ { 100.0f, 200.0f, 0.0f }, { 100.0f, 20.0f, 20.0f }, 0.0f };
			const bool straight = in_zone( zone, { 140.0f, 205.0f, 5.0f } ) && !in_zone( zone, { 100.0f, 240.0f, 0.0f } ) && !in_zone( zone, { 150.0f, 200.0f, 0.0f } ) &&
			                      !in_zone( zone, { 100.0f, 200.0f, 10.0f } );
			zone.m_angle        = 90.0f;
			const bool turned   = in_zone( zone, { 100.0f, 240.0f, 0.0f } ) && !in_zone( zone, { 140.0f, 200.0f, 0.0f } );
			zone.m_angle        = 45.0f;
			const bool diagonal = in_zone( zone, { 130.0f, 230.0f, 0.0f } ) && !in_zone( zone, { 130.0f, 170.0f, 0.0f } );

			return straight && turned && diagonal && name_matches( "door", "door" ) && !name_matches( "door", "door2" ) && name_matches( "door*", "door_left" ) &&
			       name_matches( "*", "anything" ) && !name_matches( "door*", "dor" ) && name_matches( "", nullptr );
		}

		bool test_fixtures( ) {
			trigger_set_t doors, tram, factory, hop;
			if( !import_fixture( "doors.cfg", doors ) || !import_fixture( "tramride.cfg", tram ) || !import_fixture( "factory.cfg", factory ) || !import_fixture( "funnel-hop.cfg", hop ) )
				return false;

			const rule_t& portal = doors.m_rules[ 3 ];
			const bool    parsed = doors.m_name == "Doors" && doors.m_maps == std::vector< std::string >{ "mp_coop_doors" } && doors.m_default_action == action_t::split &&
			                    doors.m_rules.size( ) == 10 && doors.m_rules[ 0 ].m_kind == rule_kind_t::load && doors.m_rules[ 0 ].m_action == action_t::force_start &&
			                    doors.m_rules[ 1 ].m_player == 0 && portal.m_kind == rule_kind_t::portal && portal.m_zone.m_center.m_x == -10272.05f &&
			                    doors.m_rules[ 5 ].m_target_name == "team_door-team_proxy" && doors.m_rules[ 5 ].m_input_name == "OnProxyRelay1" && doors.m_rules[ 5 ].m_action == action_t::inherit &&
			                    doors.m_conditions.m_categories == std::vector< std::string >{ "cm" } && tram.m_maps.size( ) == 2 && factory.m_rules[ 7 ].m_has_parameter &&
			                    factory.m_rules[ 7 ].m_parameter == "Open" && hop.m_rules[ 3 ].m_kind == rule_kind_t::crouch_fly && hop.m_rules[ 3 ].m_player == 0;
			if( !parsed )
				return false;

			for( const char* name : { "doors.cfg", "tramride.cfg", "factory.cfg", "funnel-hop.cfg" } ) {
				if( !round_trips( read_text( fixture( name ) ), name ) )
					return false;
			}

			return true;
		}

		bool test_format_errors( ) {
			std::string   error;
			trigger_set_t set;
			const char*   newer     = R"({ "version": 2, "name": "x", "maps": ["m"], "rules": [ { "name": "a", "kind": "load" } ] })";
			const char*   kind      = R"({ "version": 1, "name": "x", "maps": ["m"], "rules": [ { "name": "a", "kind": "teleport" } ] })";
			const char*   no_input  = R"({ "version": 1, "name": "x", "maps": ["m"], "rules": [ { "name": "a", "kind": "entity", "target_name": "t" } ] })";
			const char*   twice     = R"({ "version": 1, "name": "x", "maps": ["m"], "rules": [ { "name": "a", "kind": "load" }, { "name": "a", "kind": "end" } ] })";
			const char*   after     = R"({ "version": 1, "name": "x", "maps": ["m"], "rules": [ { "name": "a", "kind": "load", "after": "b" } ] })";
			const char*   flat_zone = R"({ "version": 1, "name": "x", "maps": ["m"], "rules": [ { "name": "a", "kind": "zone", "center": [0,0,0], "size": [1,0,1] } ] })";
			const char*   good      = R"({ "version": 1, "name": "x", "maps": ["m"], "rules": [ { "name": "a", "kind": "zone", "center": [0,0,0], "size": [1,1,1], "cycle": [0, 4] } ] })";

			const auto fails = [ & ]( const char* text, const char* expected ) {
				return !read_set( text, std::strlen( text ), set, error ) && error.find( expected ) != std::string::npos;
			};

			std::vector< trigger_set_t > sets;
			const char*                  unknown_option = "sar_speedrun_cc_start \"x\" map=m action=split\nsar_speedrun_cc_rule \"a\" zone center=0,0,0 size=1,1,1 angle=0 colour=red\nsar_speedrun_cc_finish\n";
			const char*                  other_map      = "sar_speedrun_cc_start \"x\" map=m action=split\nsar_speedrun_cc_rule \"a\" load map=n\nsar_speedrun_cc_finish\n";
			const char*                  unfinished     = "sar_speedrun_cc_start \"x\" map=m action=split\nsar_speedrun_cc_rule \"a\" load\n";

			return fails( newer, "newer" ) && fails( kind, "teleport" ) && fails( no_input, "input" ) && fails( twice, "twice" ) && fails( after, "doesn't exist" ) &&
			       fails( flat_zone, "size" ) && fails( "{", "JSON" ) && read_set( good, std::strlen( good ), set, error ) && set.m_rules[ 0 ].m_cycle_every == 4 &&
			       !import_sar( unknown_option, std::strlen( unknown_option ), sets, error ) && error.find( "line 2" ) != std::string::npos &&
			       !import_sar( other_map, std::strlen( other_map ), sets, error ) && !import_sar( unfinished, std::strlen( unfinished ), sets, error ) &&
			       !import_sar( "exec foo", 8, sets, error ) && error.find( "unknown command" ) != std::string::npos;
		}

		// what a matcher reported, in order.
		struct recorder_t {
			std::string m_log;

			listener_t listener( ) {
				listener_t out{ };
				out.m_context = this;
				out.m_start   = []( void* context, std::int32_t tick ) {
                    static_cast< recorder_t* >( context )->m_log += "start@" + std::to_string( tick ) + " ";
				};
				out.m_split = []( void* context, const char* name, std::int32_t tick ) {
					static_cast< recorder_t* >( context )->m_log += std::string( name ) + "@" + std::to_string( tick ) + " ";
				};
				out.m_stop = []( void* context, std::int32_t tick ) {
					static_cast< recorder_t* >( context )->m_log += "stop@" + std::to_string( tick ) + " ";
				};
				out.m_pause = []( void* context, std::int32_t tick ) {
					static_cast< recorder_t* >( context )->m_log += "pause@" + std::to_string( tick ) + " ";
				};
				out.m_resume = []( void* context, std::int32_t tick ) {
					static_cast< recorder_t* >( context )->m_log += "resume@" + std::to_string( tick ) + " ";
				};
				return out;
			}
		};

		game_state_t state_at( std::int32_t tick, vector_t blue, vector_t orange, bool orange_known = true ) {
			game_state_t state{ };
			state.m_tick               = tick;
			state.m_player.m_position  = blue;
			state.m_player.m_known     = true;
			state.m_partner.m_position = orange;
			state.m_partner.m_known    = orange_known;
			return state;
		}

		// the Doors set driven through Events, the way the engine bridge will.
		bool test_matcher_doors( ) {
			trigger_set_t doors;
			if( !import_fixture( "doors.cfg", doors ) )
				return false;

			Events     events;
			recorder_t recorder;
			Matcher    matcher;
			if( !matcher.install( events, recorder.listener( ) ) || !matcher.set( doors, true, "cm" ) || !matcher.active( ) )
				return false;

			const vector_t     air{ 0.0f, 0.0f, 500.0f };
			const game_state_t flying = state_at( 101, air, air );
			const game_state_t landed = state_at( 160, air, { 5.0f, 5.0f, 10.0f } );
			events.dispatch( level_start_event_t{ "mp_coop_doors", 100 } );
			events.dispatch( frame_event_t{ 1, 0.0f, &flying } );
			events.dispatch( frame_event_t{ 2, 0.0f, &landed } );
			// the wrong input, then a portal outside the zone and one inside.
			events.dispatch( entity_input_event_t{ "team_door-team_proxy", "logic_coop_manager", "OnProxyRelay2", "", 170 } );
			events.dispatch( portal_placed_event_t{ 0, 0, { 0.0f, 0.0f, 0.0f }, 180 } );
			events.dispatch( portal_placed_event_t{ 0, 0, { -10272.0f, -544.0f, 64.0f }, 190 } );
			events.dispatch( entity_input_event_t{ "team_door-team_proxy", "logic_coop_manager", "OnProxyRelay1", "", 200 } );
			events.dispatch( entity_input_event_t{ "team_door-team_proxy", "logic_coop_manager", "OnProxyRelay1", "", 201 } );
			events.dispatch( cm_flags_event_t{ 1, 300 } );
			events.dispatch( cm_flags_event_t{ 1, 301 } );
			events.dispatch( level_end_event_t{ "mp_coop_doors", 400 } );

			const std::string expected = "start@100 Ground Orange@160 Portal@190 End Trigger Blue@200 Flags Orange@300 stop@400 ";
			if( recorder.m_log != expected ) {
				std::printf( "  got: %s\n", recorder.m_log.c_str( ) );
				return false;
			}

			// a coop-only set stays off in single player.
			doors.m_conditions.m_coop = 1;
			const bool off_in_single  = matcher.set( doors, false, "cm" ) && !matcher.active( );
			const bool off_outside_cm = matcher.set( doors, true, "fullgame" ) && !matcher.active( );
			matcher.remove( );

			if( !off_in_single || !off_outside_cm || events.listener_count( event_t::frame ) != 0 )
				return false;

			// the same run with the splits going into the CM timer.
			Events       timed;
			timer::Timer timer;
			Matcher      to_timer;
			doors.m_conditions.m_coop = -1;
			if( !timer.install( { &timed, nullptr, nullptr } ) || !to_timer.install( timed, timer_listener( timer ) ) || !to_timer.set( doors, true, "cm" ) )
				return false;
			timed.dispatch( level_start_event_t{ "mp_coop_doors", 100 } );
			timed.dispatch( cm_timer_start_event_t{ 100 } );
			timed.dispatch( entity_input_event_t{ "team_door-team_proxy", "logic_coop_manager", "OnProxyRelay1", "", 250 } );

			return timer.split_count( ) == 1 && std::strcmp( timer.splits( )[ 0 ].m_split.m_name, "End Trigger Blue" ) == 0 && timer.splits( )[ 0 ].m_split.m_ticks == 150;
		}

		// the rest by hand: start versus force_start, after, cycle, jump,
		// crouch fly, pause and resume, rotated zones, class names, wildcards.
		bool test_matcher_rules( ) {
			trigger_set_t set;
			set.m_name           = "Test";
			set.m_maps           = { "sp_test" };
			set.m_default_action = action_t::split;

			const auto rule = [ & ]( const char* name, rule_kind_t kind, action_t action = action_t::inherit ) -> rule_t& {
				rule_t added;
				added.m_name   = name;
				added.m_kind   = kind;
				added.m_action = action;
				set.m_rules.push_back( added );
				return set.m_rules.back( );
			};
			rule( "Begin", rule_kind_t::entity, action_t::start ).m_class_name = "logic_auto";
			set.m_rules.back( ).m_input_name                                   = "OnMapSpawn";
			rule_t& door                                                       = rule( "Door", rule_kind_t::entity );
			door.m_target_name                                                 = "door_*";
			door.m_input_name                                                  = "Open";
			rule_t& after                                                      = rule( "After Door", rule_kind_t::zone );
			after.m_zone                                                       = { { 0.0f, 0.0f, 0.0f }, { 200.0f, 20.0f, 100.0f }, 90.0f };
			after.m_after                                                      = "Door";
			rule_t& jump                                                       = rule( "Jump", rule_kind_t::jump );
			jump.m_zone                                                        = { { 500.0f, 0.0f, 0.0f }, { 100.0f, 100.0f, 100.0f }, 0.0f };
			rule_t& cycle                                                      = rule( "Cycle", rule_kind_t::flags );
			cycle.m_cycle_every                                                = 4;
			rule( "Fly", rule_kind_t::crouch_fly ).m_player                    = 1;
			rule( "Hold", rule_kind_t::portal, action_t::pause ).m_zone        = { { 0.0f, 0.0f, 0.0f }, { 10.0f, 10.0f, 10.0f }, 0.0f };
			set.m_rules.back( ).m_portal                                       = 1;
			rule( "Go", rule_kind_t::end, action_t::resume );
			rule( "Restart", rule_kind_t::load, action_t::force_start );

			recorder_t recorder;
			Events     events;
			Matcher    matcher;
			if( !matcher.install( events, recorder.listener( ) ) || !matcher.set( set, false, "cm" ) )
				return false;

			const vector_t far{ 900.0f, 900.0f, 0.0f };
			const vector_t on_line{ 0.0f, 80.0f, 0.0f };  // inside the turned zone only
			matcher.on_entity_input( { "", "logic_auto", "OnMapSpawn", "", 10 } );
			matcher.on_entity_input( { "", "logic_auto", "OnMapSpawn", "", 11 } );  // start, not force: ignored
			matcher.on_state( state_at( 12, on_line, far ) );                       // waits for Door
			matcher.on_entity_input( { "door_left", "prop_door", "Open", "", 20 } );
			matcher.on_state( state_at( 21, on_line, far ) );

			// a jump: standing in the zone, the button goes down once.
			game_state_t standing        = state_at( 30, { 500.0f, 0.0f, 0.0f }, far );
			standing.m_player.m_grounded = true;
			matcher.on_state( standing );
			standing.m_tick             = 31;
			standing.m_player.m_buttons = button_jump;
			matcher.on_state( standing );

			matcher.on_flags( 0, 41 );    // cycle 4: moves to the next tick ending a cycle, 43
			matcher.crouch_fly( 0, 50 );  // the wrong player
			matcher.crouch_fly( 1, 51 );
			matcher.on_portal( 0, 0, { 0.0f, 0.0f, 0.0f }, 60 );  // blue: the rule wants orange
			matcher.on_portal( 0, 1, { 0.0f, 0.0f, 0.0f }, 61 );
			matcher.on_level_end( 70 );
			matcher.on_level_start( 80 );
			matcher.on_entity_input( { "door_left", "prop_door", "Open", "", 90 } );

			const std::string expected = "start@10 Door@20 After Door@21 Jump@31 Cycle@43 Fly@51 pause@61 resume@70 start@80 Door@90 ";
			if( recorder.m_log != expected ) {
				std::printf( "  got: %s\n", recorder.m_log.c_str( ) );
				return false;
			}

			// a set with too many rules is refused.
			trigger_set_t big = set;
			while( big.m_rules.size( ) <= Matcher::max_rules ) {
				rule_t extra = big.m_rules.back( );
				extra.m_name = "extra " + std::to_string( big.m_rules.size( ) );
				big.m_rules.push_back( extra );
			}
			return !matcher.set( big, false, "cm" ) && !matcher.active( );
		}

		// the user file replaces the base file for its map.
		bool test_loading( ) {
			TempFolder        root{ "triggers" };
			const std::string folder = root.path( );
			std::error_code   error_code;
			fs::create_directories( fs::u8path( root.file( "triggers/base" ) ), error_code );
			fs::create_directories( fs::u8path( root.file( "triggers/user" ) ), error_code );

			trigger_set_t doors;
			bool          ok = import_fixture( "doors.cfg", doors );
			write_file( base_path( folder.c_str( ), "mp_coop_doors" ), write_set( doors ) );

			trigger_set_t loaded;
			std::string   error;
			ok = ok && load_for_map( folder.c_str( ), "mp_coop_doors", loaded, error ) && loaded.m_rules.size( ) == 10;

			doors.m_rules.resize( 2 );
			write_file( user_path( folder.c_str( ), "mp_coop_doors" ), write_set( doors ) );
			ok = ok && load_for_map( folder.c_str( ), "mp_coop_doors", loaded, error ) && loaded.m_rules.size( ) == 2;

			// a broken user file is reported, not skipped for the base one.
			write_file( user_path( folder.c_str( ), "mp_coop_doors" ), "{ broken" );
			ok = ok && !load_for_map( folder.c_str( ), "mp_coop_doors", loaded, error ) && error.find( "user" ) != std::string::npos;
			ok = ok && !load_for_map( folder.c_str( ), "sp_a1_intro1", loaded, error ) && error.empty( );

			return ok;
		}

		// the base set the client ships (scripts/triggers_base.ps1 writes it).
		fs::path shipped_folder( ) {
			return fs::path{ __FILE__ }.parent_path( ).parent_path( ) / "src" / "features" / "triggers" / "base";
		}

		// every shipped file reads, is for its own map, and says where it came from.
		bool test_base_shipped( ) {
			std::size_t       files = 0;
			std::string       commit;
			std::error_code   error_code;
			upstream_commit_t manifest;
			if( !read_upstream( shipped_folder( ).u8string( ), manifest ) ) {
				std::printf( "  %s is missing or damaged\n", upstream_file );
				return false;
			}
			for( const fs::directory_entry& entry : fs::directory_iterator( shipped_folder( ), error_code ) ) {
				const std::string name = entry.path( ).filename( ).u8string( );
				const std::string map  = name.substr( 0, name.find( '.' ) );
				if( name == upstream_file )
					continue;
				const std::string text = read_text( entry.path( ).u8string( ) );
				trigger_set_t     set;
				std::string       error;
				if( !read_set( text.data( ), text.size( ), set, error ) || name != map + ".triggers.json" ||
				    std::find( set.m_maps.begin( ), set.m_maps.end( ), map ) == set.m_maps.end( ) || set.m_source.m_upstream != base_upstream ||
				    set.m_source.m_commit.size( ) != 40 || ( !commit.empty( ) && set.m_source.m_commit != commit ) || set.m_source.m_file.size( ) < 5 ||
				    set.m_source.m_file.compare( set.m_source.m_file.size( ) - 4, 4, ".cfg" ) != 0 ) {
					std::printf( "  %s: %s\n", name.c_str( ), error.empty( ) ? "wrong map or source" : error.c_str( ) );
					return false;
				}
				commit = set.m_source.m_commit;
				++files;
			}

			return files > 0 && commit == manifest.m_commit;
		}

		// a shipped folder with doors (one map) and tramride (two) at commit,
		// with its upstream.json when committed_at is given.
		void write_shipped( const TempFolder& root, const char* commit, std::int64_t committed_at = 0 ) {
			std::error_code error_code;
			fs::remove_all( fs::u8path( root.file( "shipped" ) ), error_code );
			fs::create_directories( fs::u8path( root.file( "shipped" ) ), error_code );
			std::vector< trigger_set_t > sets( 2 );
			import_fixture( "doors.cfg", sets[ 0 ] );
			import_fixture( "tramride.cfg", sets[ 1 ] );
			sets[ 0 ].m_source = { base_upstream, commit, "doors.cfg" };
			sets[ 1 ].m_source = { base_upstream, commit, "tramride.cfg" };
			std::string error;
			write_base( sets, { commit, committed_at }, root.file( "shipped" ), error );
			if( !committed_at )
				fs::remove( fs::u8path( root.file( "shipped" ) ) / upstream_file, error_code );
		}

		// first start fills base/, a new commit replaces it, user/ never changes.
		bool test_base_install( ) {
			TempFolder        root{ "triggers_base" };
			const std::string user_data = root.file( "user data" );
			const std::string shipped   = root.file( "shipped" );
			write_shipped( root, "1111111111111111111111111111111111111111" );

			// the player's own doors, which must survive every install.
			trigger_set_t mine;
			bool          ok = import_fixture( "doors.cfg", mine );
			mine.m_rules.resize( 2 );
			std::error_code error_code;
			fs::create_directories( fs::u8path( user_data + "/triggers/user" ), error_code );
			const std::string user_file = user_path( user_data.c_str( ), "mp_coop_doors" );
			write_file( user_file, write_set( mine ) );
			const std::string user_text = read_text( user_file );

			base_install_t result;
			ok = ok && install_base( shipped.c_str( ), user_data.c_str( ), result ) && result.m_sets == 3 && result.m_updated == 3 && result.m_failed == 0 &&
			     result.m_commit == "1111111111111111111111111111111111111111" && result.m_problem.empty( );
			ok = ok && read_text( base_path( user_data.c_str( ), "sp_a1_tramride" ) ) == read_text( shipped + "/sp_a1_tramride.triggers.json" );

			// nothing to do the second time.
			ok = ok && install_base( shipped.c_str( ), user_data.c_str( ), result ) && result.m_updated == 0;

			// a damaged installed file is replaced; a newer commit replaces them all.
			write_file( base_path( user_data.c_str( ), "st_a1_tramride" ), "{ broken" );
			ok = ok && install_base( shipped.c_str( ), user_data.c_str( ), result ) && result.m_updated == 1;
			write_shipped( root, "2222222222222222222222222222222222222222" );
			ok = ok && install_base( shipped.c_str( ), user_data.c_str( ), result ) && result.m_updated == 3 && result.m_commit == "2222222222222222222222222222222222222222";

			trigger_set_t loaded;
			std::string   error;
			ok = ok && load_for_map( user_data.c_str( ), "sp_a1_tramride", loaded, error ) && loaded.m_source.m_commit == "2222222222222222222222222222222222222222";

			// the user's file is untouched and still wins over base.
			ok = ok && read_text( user_file ) == user_text && load_for_map( user_data.c_str( ), "mp_coop_doors", loaded, error ) && loaded.m_rules.size( ) == 2;

			// the worker does the same, off the calling thread.
			BaseInstaller installer;
			write_shipped( root, "3333333333333333333333333333333333333333" );
			ok = ok && installer.start( shipped.c_str( ), user_data.c_str( ) );
			installer.stop( );

			return ok && installer.done( ) && installer.result( ).m_updated == 3 && installer.result( ).m_problem.empty( ) && read_text( user_file ) == user_text;
		}

		// a base folder that can't be made, or nothing shipped: said why, and user/ still loads.
		bool test_base_unwritable( ) {
			TempFolder        root{ "triggers_base_bad" };
			const std::string user_data = root.file( "user data" );
			const std::string shipped   = root.file( "shipped" );
			write_shipped( root, "1111111111111111111111111111111111111111" );

			std::error_code error_code;
			fs::create_directories( fs::u8path( user_data + "/triggers/user" ), error_code );
			write_file( user_data + "/triggers/base", "a file where the folder belongs" );
			trigger_set_t mine;
			bool          ok = import_fixture( "doors.cfg", mine );
			write_file( user_path( user_data.c_str( ), "mp_coop_doors" ), write_set( mine ) );

			base_install_t result;
			ok = ok && !install_base( shipped.c_str( ), user_data.c_str( ), result ) && result.m_problem.find( "can't make" ) != std::string::npos && result.m_updated == 0;

			trigger_set_t loaded;
			std::string   error;
			ok = ok && load_for_map( user_data.c_str( ), "mp_coop_doors", loaded, error ) && loaded.m_name == "Doors";
			ok = ok && !load_for_map( user_data.c_str( ), "sp_a1_tramride", loaded, error );

			// a damaged shipped file is reported and skipped; the others install.
			fs::remove( fs::u8path( user_data + "/triggers/base" ), error_code );
			write_file( shipped + "/st_a1_tramride.triggers.json", "{ broken" );
			ok = ok && !install_base( shipped.c_str( ), user_data.c_str( ), result ) && result.m_updated == 2 && result.m_failed == 1 &&
			     result.m_problem.find( "st_a1_tramride" ) != std::string::npos;

			return ok && !install_base( root.file( "missing" ).c_str( ), user_data.c_str( ), result ) && result.m_problem.find( "no base set" ) != std::string::npos;
		}

		// the whole community set, when a checkout sits in the ignored
		// .tools/portal2-mtriggers (scripts/triggers_base.ps1 makes one);
		// skipped otherwise. the mtriggers.cfg files only exec the others.
		// with the checkout at the shipped commit, the shipped files must be
		// exactly what the importer makes of it.
		bool test_full_set( ) {
			const fs::path  folder = fs::path{ __FILE__ }.parent_path( ).parent_path( ) / ".tools" / "portal2-mtriggers";
			std::error_code error_code;
			if( !fs::is_directory( folder, error_code ) )
				return true;

			std::size_t files = 0, failed = 0;
			for( const fs::directory_entry& entry : fs::recursive_directory_iterator( folder, error_code ) ) {
				if( entry.path( ).extension( ) != ".cfg" || entry.path( ).filename( ) == "mtriggers.cfg" )
					continue;
				++files;
				if( !round_trips( read_text( entry.path( ).u8string( ) ), entry.path( ).filename( ).u8string( ).c_str( ) ) )
					++failed;
			}
			std::printf( "  full set: %zu files, %zu failed\n", files, failed );

			// a detached checkout's .git/HEAD is its commit.
			std::vector< trigger_set_t > sets;
			std::string                  error, head = read_text( ( folder / ".git" / "HEAD" ).u8string( ) );
			head.erase( head.find_last_not_of( "\r\n" ) + 1 );
			if( !import_upstream( folder.u8string( ).c_str( ), head.c_str( ), sets, error ) || sets.size( ) != files ) {
				std::printf( "  import_upstream: %s\n", error.c_str( ) );
				return false;
			}
			std::size_t stale = 0;
			if( read_text( ( shipped_folder( ) / ( sets[ 0 ].m_maps[ 0 ] + ".triggers.json" ) ).u8string( ) ).find( "\"commit\": \"" + head + "\"" ) != std::string::npos ) {
				for( const trigger_set_t& set : sets ) {
					for( const std::string& map : set.m_maps ) {
						if( read_text( ( shipped_folder( ) / ( map + ".triggers.json" ) ).u8string( ) ) != write_set( set ) )
							++stale;
					}
				}
				std::printf( "  shipped set: %zu files differ from the importer's\n", stale );
			}

			return files > 0 && failed == 0 && stale == 0;
		}

		// a GitHub that serves one upstream commit: its commit, its tree and
		// its category files; anything else is a 404. counts every request.
		struct fake_github_t {
			std::string                                          m_commit;
			std::string                                          m_date;        // the committer date
			std::vector< std::pair< std::string, std::string > > m_files;       // path, text
			std::string                                          m_extra_path;  // listed in the tree only
			std::string                                          m_missing;     // listed, but answers 404
			std::size_t                                          m_requests{ };
			std::vector< std::string >                           m_agents;
		};

		fake_github_t make_github( const char* commit, const char* date, std::vector< std::pair< std::string, std::string > > files ) {
			fake_github_t github;
			github.m_commit = commit;
			github.m_date   = date;
			github.m_files  = std::move( files );
			return github;
		}

		os::http_response_t fake_fetch( void* context, const os::http_request_t& request ) {
			auto*             github = static_cast< fake_github_t* >( context );
			const std::string url    = request.m_url;
			++github->m_requests;
			github->m_agents.emplace_back( request.m_user_agent ? request.m_user_agent : "" );

			std::string body;
			if( url == "https://api.github.com/repos/p2sr/portal2-mtriggers/commits/HEAD" )
				body = R"({ "sha": ")" + github->m_commit + R"(", "commit": { "author": { "date": "2020-01-01T00:00:00Z" }, "committer": { "date": ")" + github->m_date + R"(" } } })";
			else if( url == "https://api.github.com/repos/p2sr/portal2-mtriggers/git/trees/" + github->m_commit + "?recursive=1" ) {
				body = R"({ "sha": ")" + github->m_commit + R"(", "truncated": false, "tree": [ { "path": "README.md", "type": "blob" }, { "path": "portal2", "type": "tree" },)"
				                                            R"( { "path": "portal2/mtriggers.cfg", "type": "blob" })";
				for( const auto& file : github->m_files )
					body += R"(, { "path": ")" + file.first + R"(", "type": "blob" })";
				if( !github->m_extra_path.empty( ) )
					body += R"(, { "path": ")" + github->m_extra_path + R"(", "type": "blob" })";
				body += " ] }";
			} else {
				for( const auto& file : github->m_files ) {
					if( url == "https://raw.githubusercontent.com/p2sr/portal2-mtriggers/" + github->m_commit + "/" + file.first && file.first != github->m_missing )
						body = file.second;
				}
			}
			if( body.empty( ) ) {
				os::http_response_t missing;
				missing.m_status = os::http_status_t::http_error;
				missing.m_code   = 404;
				return missing;
			}

			request.m_sink( request.m_sink_context, body.data( ), body.size( ) );
			os::http_response_t response;
			response.m_status = os::http_status_t::ok;
			response.m_code   = 200;
			return response;
		}

		base_update_options_t fake_options( fake_github_t& github, std::int64_t now ) {
			return { &fake_fetch, &github, "P2SR-Client/test", now, nullptr };
		}

		bool same_folder_files( const std::string& folder, const std::vector< std::string >& names ) {
			std::vector< std::string > found;
			std::error_code            error_code;
			for( const fs::directory_entry& entry : fs::directory_iterator( fs::u8path( folder ), error_code ) )
				found.push_back( entry.path( ).filename( ).u8string( ) );
			std::sort( found.begin( ), found.end( ) );
			std::vector< std::string > wanted = names;
			std::sort( wanted.begin( ), wanted.end( ) );
			return found == wanted;
		}

		// a newer upstream commit replaces base/ once a day; an older shipped
		// set never undoes it, a newer one does; user/ never changes.
		bool test_base_update( ) {
			TempFolder        root{ "triggers_update" };
			const std::string user_data = root.file( "user data" );
			const std::string shipped   = root.file( "shipped" );
			const std::string base      = user_data + "/triggers/base";
			write_shipped( root, "1111111111111111111111111111111111111111", 1000 );

			// the player's own doors, which must survive every update.
			trigger_set_t mine;
			bool          ok = import_fixture( "doors.cfg", mine );
			mine.m_rules.resize( 2 );
			std::error_code error_code;
			fs::create_directories( fs::u8path( user_data + "/triggers/user" ), error_code );
			const std::string user_file = user_path( user_data.c_str( ), "mp_coop_doors" );
			write_file( user_file, write_set( mine ) );
			const std::string user_text = read_text( user_file );

			base_install_t installed;
			ok = ok && install_base( shipped.c_str( ), user_data.c_str( ), installed ) && installed.m_updated == 3;

			// upstream moved on: doors only (tramride's two maps were dropped), at 2000.
			fake_github_t github = make_github( "2222222222222222222222222222222222222222", "1970-01-01T00:33:20Z", { { "portal2/coop/doors.cfg", read_text( fixture( "doors.cfg" ) ) } } );
			base_update_t result;
			ok = ok && update_base( user_data.c_str( ), fake_options( github, 50000 ), result ) && result.m_checked && result.m_updated && result.m_problem.empty( ) &&
			     result.m_commit == github.m_commit && github.m_requests == 3 && github.m_agents[ 0 ] == "P2SR-Client/test";
			upstream_commit_t manifest;
			trigger_set_t     loaded;
			std::string       error;
			ok = ok && read_upstream( base, manifest ) && manifest.m_commit == github.m_commit && manifest.m_committed_at == 2000;
			ok = ok && same_folder_files( base, { "mp_coop_doors.triggers.json", upstream_file } );
			ok = ok && same_folder_files( user_data + "/triggers", { "base", "user", "update.json" } );
			ok = ok && read_text( base_path( user_data.c_str( ), "mp_coop_doors" ) ).find( "portal2/coop/doors.cfg" ) != std::string::npos;
			ok = ok && read_text( user_file ) == user_text && load_for_map( user_data.c_str( ), "mp_coop_doors", loaded, error ) && loaded.m_rules.size( ) == 2;

			// within a day nothing is asked; after it, an unchanged upstream changes nothing.
			ok = ok && update_base( user_data.c_str( ), fake_options( github, 50000 + base_update_interval - 1 ), result ) && !result.m_checked && github.m_requests == 3;
			ok = ok && update_base( user_data.c_str( ), fake_options( github, 50000 + base_update_interval ), result ) && result.m_checked && !result.m_updated &&
			     github.m_requests == 4;

			// a client shipping the older commit leaves the download alone...
			ok = ok && install_base( shipped.c_str( ), user_data.c_str( ), installed ) && installed.m_kept_newer && installed.m_updated == 0 && installed.m_commit == github.m_commit;
			ok = ok && read_upstream( base, manifest ) && manifest.m_commit == github.m_commit;

			// ...and one shipping a later commit replaces it, tramride included.
			write_shipped( root, "3333333333333333333333333333333333333333", 3000 );
			ok = ok && install_base( shipped.c_str( ), user_data.c_str( ), installed ) && !installed.m_kept_newer && installed.m_updated == 3 && installed.m_problem.empty( );
			ok = ok && read_upstream( base, manifest ) && manifest.m_commit == "3333333333333333333333333333333333333333";
			ok = ok && load_for_map( user_data.c_str( ), "sp_a1_tramride", loaded, error ) && loaded.m_source.m_commit == "3333333333333333333333333333333333333333";

			// upstream's head being older than the installed set changes nothing either.
			ok = ok && update_base( user_data.c_str( ), fake_options( github, 50000 + 3 * base_update_interval ), result ) && result.m_checked && !result.m_updated &&
			     result.m_commit == "3333333333333333333333333333333333333333";

			return ok && read_text( user_file ) == user_text;
		}

		// a download that fails anywhere leaves base/ as it was, says why, and
		// leaves nothing behind; a check that fails still counts for the day.
		bool test_base_update_failures( ) {
			TempFolder        root{ "triggers_update_bad" };
			const std::string user_data = root.file( "user data" );
			const std::string shipped   = root.file( "shipped" );
			const std::string base      = user_data + "/triggers/base";
			write_shipped( root, "1111111111111111111111111111111111111111", 1000 );
			base_install_t    installed;
			bool              ok    = install_base( shipped.c_str( ), user_data.c_str( ), installed );
			const std::string doors = read_text( base_path( user_data.c_str( ), "mp_coop_doors" ) );

			fake_github_t github    = make_github( "2222222222222222222222222222222222222222", "1970-01-01T00:33:20Z", { { "portal2/coop/doors.cfg", read_text( fixture( "doors.cfg" ) ) }, { "portal2/sp/tramride.cfg", read_text( fixture( "tramride.cfg" ) ) } } );
			const auto    unchanged = [ & ]( const base_update_t& result, const char* problem ) {
                upstream_commit_t manifest;
                return !result.m_updated && result.m_problem.find( problem ) != std::string::npos && read_upstream( base, manifest ) &&
                       manifest.m_commit == "1111111111111111111111111111111111111111" && read_text( base_path( user_data.c_str( ), "mp_coop_doors" ) ) == doors &&
                       same_folder_files( user_data + "/triggers", { "base", "update.json" } );
			};
			std::int64_t  now = 100000;
			base_update_t result;

			// a file that answers 404.
			github.m_missing = "portal2/sp/tramride.cfg";
			ok               = ok && !update_base( user_data.c_str( ), fake_options( github, now ), result ) && result.m_checked && unchanged( result, "404" );
			// the failed check still counts: nothing is asked again today.
			const std::size_t asked = github.m_requests;
			ok                      = ok && update_base( user_data.c_str( ), fake_options( github, now + 60 ), result ) && !result.m_checked && github.m_requests == asked;
			github.m_missing.clear( );

			// a file that doesn't convert.
			now += base_update_interval;
			github.m_files[ 1 ].second = "sar_speedrun_cc_rule \"Broken\" nonsense";
			ok                         = ok && !update_base( user_data.c_str( ), fake_options( github, now ), result ) && unchanged( result, "doesn't convert" );
			github.m_files[ 1 ].second = read_text( fixture( "tramride.cfg" ) );

			// a path that would leave the staging folder.
			now += base_update_interval;
			github.m_extra_path = "portal2/../../evil.cfg";
			ok                  = ok && !update_base( user_data.c_str( ), fake_options( github, now ), result ) && unchanged( result, "won't download" ) &&
			     !fs::exists( fs::u8path( user_data ) / "evil.cfg" ) && !fs::exists( fs::u8path( root.path( ) ) / "evil.cfg" );
			github.m_extra_path.clear( );

			// an unreadable commit answer, and no network at all.
			now += base_update_interval;
			github.m_date = "yesterday";
			ok            = ok && !update_base( user_data.c_str( ), fake_options( github, now ), result ) && unchanged( result, "unreadable" );
			now += base_update_interval;
			base_update_options_t offline = fake_options( github, now );
			offline.m_fetch               = []( void*, const os::http_request_t& ) {
                os::http_response_t response;
                response.m_status = os::http_status_t::network_error;
                return response;
			};
			ok = ok && !update_base( user_data.c_str( ), offline, result ) && unchanged( result, "network error" );

			// with all fixed, it goes through.
			now += base_update_interval;
			github.m_date = "1970-01-01T00:33:20Z";
			return ok && update_base( user_data.c_str( ), fake_options( github, now ), result ) && result.m_updated && read_text( base_path( user_data.c_str( ), "sp_a1_tramride" ) ).size( ) > 0;
		}

		// the worker asks the network only when given update options.
		bool test_base_update_worker( ) {
			TempFolder        root{ "triggers_update_worker" };
			const std::string user_data = root.file( "user data" );
			write_shipped( root, "1111111111111111111111111111111111111111", 1000 );
			fake_github_t github = make_github( "1111111111111111111111111111111111111111", "1970-01-01T00:16:40Z", { } );

			BaseInstaller off;
			bool          ok = off.start( root.file( "shipped" ).c_str( ), user_data.c_str( ) );
			off.stop( );
			ok = ok && off.done( ) && !off.update_asked( ) && github.m_requests == 0 && off.result( ).m_updated == 3;

			BaseInstaller               on;
			const base_update_options_t options = fake_options( github, 1000000 );
			ok                                  = ok && on.start( root.file( "shipped" ).c_str( ), user_data.c_str( ), &options );
			on.stop( );
			return ok && on.done( ) && on.update_asked( ) && on.update_result( ).m_checked && !on.update_result( ).m_updated && on.update_result( ).m_problem.empty( ) &&
			       github.m_requests == 1;
		}

		// opt-in, like the leaderboard's live test: an empty file named
		// p2sr_live_tests in the working directory asks the real GitHub once.
		// a base set marked as older than any commit makes the update due.
		bool test_base_update_live( ) {
			std::error_code error_code;
			if( !fs::exists( "p2sr_live_tests", error_code ) )
				return true;

			TempFolder        root{ "triggers_update_live" };
			const std::string user_data = root.file( "user data" );
			const std::string base      = user_data + "/triggers/base";
			fs::create_directories( fs::u8path( base ), error_code );
			fs::create_directories( fs::u8path( user_data + "/triggers/user" ), error_code );
			write_file( base + "/" + upstream_file, write_upstream( { "0000000000000000000000000000000000000000", 1 } ) );

			base_update_t               result;
			const base_update_options_t options{ nullptr, nullptr, "P2SR-Client/live-test", unix_time( ), nullptr };
			const bool                  ok = update_base( user_data.c_str( ), options, result );
			upstream_commit_t           manifest;
			read_upstream( base, manifest );
			std::size_t maps = 0;
			for( const fs::directory_entry& entry : fs::directory_iterator( fs::u8path( base ), error_code ) )
				maps += entry.path( ).filename( ).u8string( ) != upstream_file;
			std::printf( "  live update: %s, %s at %lld, %zu map files%s%s\n", ok ? "ok" : "failed", manifest.m_commit.c_str( ), static_cast< long long >( manifest.m_committed_at ), maps,
			             result.m_problem.empty( ) ? "" : ": ", result.m_problem.c_str( ) );

			return ok && result.m_updated && maps > 100 && result.m_commit == manifest.m_commit;
		}

		constexpr test_t tests[]{
		    { "triggers names and numbers", test_names_and_numbers },
		    { "triggers zones and names", test_zones_and_names },
		    { "triggers fixtures", test_fixtures },
		    { "triggers format errors", test_format_errors },
		    { "triggers matcher doors", test_matcher_doors },
		    { "triggers matcher rules", test_matcher_rules },
		    { "triggers loading", test_loading },
		    { "triggers base shipped", test_base_shipped },
		    { "triggers base install", test_base_install },
		    { "triggers base unwritable", test_base_unwritable },
		    { "triggers base update", test_base_update },
		    { "triggers base update failures", test_base_update_failures },
		    { "triggers base update worker", test_base_update_worker },
		    { "triggers base update live", test_base_update_live },
		    { "triggers full set", test_full_set },
		};
	}

	// triggers tests go here, in this file only.
	test_table_t triggers_tests( ) noexcept {
		return make_table( tests );
	}
}
