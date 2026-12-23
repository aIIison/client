#include "clock.h"
#include "config.h"
#include "hud/share_code.h"
#include "hud/share_panel.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "triggers/trigger_editor.h"
#include "triggers/trigger_tools.h"
#include "triggers/triggers.h"
#include "triggers/triggers_page.h"
#include "ui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <initializer_list>
#include <memory>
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
									numbers += ( numbers.empty( ) ? "" : "," ) +
									           format_decimal( std::strtof(
									               token.substr( start, comma - start ).c_str( ), nullptr ) );

									if( comma == std::string::npos )
										break;

									start = comma + 1;
								}

								token = key + "=" + numbers;
							}

							( equals != std::string::npos && !tokens.empty( ) && tokens[ 0 ] != "sar_on_load" ? options
							                                                                                  : tokens )
							    .push_back( token );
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
			const bool  names = parse_kind( "fly", kind, true ) && kind == rule_kind_t::crouch_fly &&
			                   !parse_kind( "fly", kind ) && parse_kind( "crouch_fly", kind ) &&
			                   std::strcmp( sar_kind_name( rule_kind_t::crouch_fly ), "fly" ) == 0 &&
			                   parse_action( "force_start", action ) && action == action_t::force_start &&
			                   !parse_action( "jump", action ) && kind_name( rule_kind_t::count ) == nullptr;

			return names && format_decimal( 0.031f ) == "0.031" && format_decimal( -10272.05f ) == "-10272.05" &&
			       format_decimal( 65536.0f ) == "65536" && format_decimal( 0.0f ) == "0" &&
			       format_decimal( 127.99f ) == "127.99" && format_decimal( 1e10f ) == "10000000000" &&
			       format_decimal( -0.5f ) == "-0.5";
		}

		bool test_zones_and_names( ) {
			// a long thin box along x, then turned 90 degrees: along y.
			zone_t     zone{ { 100.0f, 200.0f, 0.0f }, { 100.0f, 20.0f, 20.0f }, 0.0f };
			const bool straight = in_zone( zone, { 140.0f, 205.0f, 5.0f } ) &&
			                      !in_zone( zone, { 100.0f, 240.0f, 0.0f } ) &&
			                      !in_zone( zone, { 150.0f, 200.0f, 0.0f } ) &&
			                      !in_zone( zone, { 100.0f, 200.0f, 10.0f } );
			zone.m_angle      = 90.0f;
			const bool turned = in_zone( zone, { 100.0f, 240.0f, 0.0f } ) && !in_zone( zone, { 140.0f, 200.0f, 0.0f } );
			zone.m_angle      = 45.0f;
			const bool diagonal = in_zone( zone, { 130.0f, 230.0f, 0.0f } ) &&
			                      !in_zone( zone, { 130.0f, 170.0f, 0.0f } );

			return straight && turned && diagonal && name_matches( "door", "door" ) &&
			       !name_matches( "door", "door2" ) && name_matches( "door*", "door_left" ) &&
			       name_matches( "*", "anything" ) && !name_matches( "door*", "dor" ) && name_matches( "", nullptr );
		}

		bool test_fixtures( ) {
			trigger_set_t doors, tram, factory, hop;

			if( !import_fixture( "doors.cfg", doors ) || !import_fixture( "tramride.cfg", tram ) ||
			    !import_fixture( "factory.cfg", factory ) || !import_fixture( "funnel-hop.cfg", hop ) )
				return false;

			const rule_t& portal = doors.m_rules[ 3 ];

			const bool parsed =
			    doors.m_name == "Doors" && doors.m_maps == std::vector< std::string >{ "mp_coop_doors" } &&
			    doors.m_default_action == action_t::split && doors.m_rules.size( ) == 10 &&
			    doors.m_rules[ 0 ].m_kind == rule_kind_t::load &&
			    doors.m_rules[ 0 ].m_action == action_t::force_start && doors.m_rules[ 1 ].m_player == 0 &&
			    portal.m_kind == rule_kind_t::portal && portal.m_zone.m_center.m_x == -10272.05f &&
			    doors.m_rules[ 5 ].m_target_name == "team_door-team_proxy" &&
			    doors.m_rules[ 5 ].m_input_name == "OnProxyRelay1" &&
			    doors.m_rules[ 5 ].m_action == action_t::inherit &&
			    doors.m_conditions.m_categories == std::vector< std::string >{ "cm" } && tram.m_maps.size( ) == 2 &&
			    factory.m_rules[ 7 ].m_has_parameter && factory.m_rules[ 7 ].m_parameter == "Open" &&
			    hop.m_rules[ 3 ].m_kind == rule_kind_t::crouch_fly && hop.m_rules[ 3 ].m_player == 0;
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
			const char*   newer =
			    R"({ "version": 2, "name": "x", "maps": ["m"], "rules": [ { "name": "a", "kind": "load" } ] })";
			const char* kind =
			    R"({ "version": 1, "name": "x", "maps": ["m"], "rules": [ { "name": "a", "kind": "teleport" } ] })";
			const char* no_input =
			    R"({ "version": 1, "name": "x", "maps": ["m"], "rules": [ { "name": "a", "kind": "entity", "target_name": "t" } ] })";
			const char* twice =
			    R"({ "version": 1, "name": "x", "maps": ["m"], "rules": [ { "name": "a", "kind": "load" }, { "name": "a", "kind": "end" } ] })";
			const char* after =
			    R"({ "version": 1, "name": "x", "maps": ["m"], "rules": [ { "name": "a", "kind": "load", "after": "b" } ] })";
			const char* flat_zone =
			    R"({ "version": 1, "name": "x", "maps": ["m"], "rules": [ { "name": "a", "kind": "zone", "center": [0,0,0], "size": [1,0,1] } ] })";
			const char* good =
			    R"({ "version": 1, "name": "x", "maps": ["m"], "rules": [ { "name": "a", "kind": "zone", "center": [0,0,0], "size": [1,1,1], "cycle": [0, 4] } ] })";

			const auto fails = [ & ]( const char* text, const char* expected ) {
				return !read_set( text, std::strlen( text ), set, error ) &&
				       error.find( expected ) != std::string::npos;
			};

			std::vector< trigger_set_t > sets;
			const char* unknown_option = "sar_speedrun_cc_start \"x\" map=m action=split\nsar_speedrun_cc_rule \"a\" "
			                             "zone center=0,0,0 size=1,1,1 angle=0 colour=red\nsar_speedrun_cc_finish\n";
			const char* other_map = "sar_speedrun_cc_start \"x\" map=m action=split\nsar_speedrun_cc_rule \"a\" load "
			                        "map=n\nsar_speedrun_cc_finish\n";
			const char* unfinished =
			    "sar_speedrun_cc_start \"x\" map=m action=split\nsar_speedrun_cc_rule \"a\" load\n";

			return fails( newer, "newer" ) && fails( kind, "teleport" ) && fails( no_input, "input" ) &&
			       fails( twice, "twice" ) && fails( after, "doesn't exist" ) && fails( flat_zone, "size" ) &&
			       fails( "{", "JSON" ) && read_set( good, std::strlen( good ), set, error ) &&
			       set.m_rules[ 0 ].m_cycle_every == 4 &&
			       !import_sar( unknown_option, std::strlen( unknown_option ), sets, error ) &&
			       error.find( "line 2" ) != std::string::npos &&
			       !import_sar( other_map, std::strlen( other_map ), sets, error ) &&
			       !import_sar( unfinished, std::strlen( unfinished ), sets, error ) &&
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
					static_cast< recorder_t* >( context )->m_log += std::string( name ) + "@" + std::to_string( tick ) +
					                                                " ";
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

			// entity inputs are listened to only while an active set has an
			// input rule.
			if( !matcher.install( events, recorder.listener( ) ) ||
			    events.listener_count( event_t::entity_input ) != 0 || !matcher.set( doors, true, "cm" ) ||
			    !matcher.active( ) || events.listener_count( event_t::entity_input ) != 1 )
				return false;

			const vector_t     air{ 0.0f, 0.0f, 500.0f };
			const game_state_t flying = state_at( 101, air, air );
			const game_state_t landed = state_at( 160, air, { 5.0f, 5.0f, 10.0f } );
			events.dispatch( level_start_event_t{ "mp_coop_doors", 100 } );
			events.dispatch( frame_event_t{ 1, 0.0f, &flying } );
			events.dispatch( frame_event_t{ 2, 0.0f, &landed } );

			// the wrong input, then a portal outside the zone and one inside.
			events.dispatch(
			    entity_input_event_t{ "team_door-team_proxy", "logic_coop_manager", "OnProxyRelay2", "", 170 } );
			events.dispatch( portal_placed_event_t{ 0, 0, { 0.0f, 0.0f, 0.0f }, 180 } );
			events.dispatch( portal_placed_event_t{ 0, 0, { -10272.0f, -544.0f, 64.0f }, 190 } );
			events.dispatch(
			    entity_input_event_t{ "team_door-team_proxy", "logic_coop_manager", "OnProxyRelay1", "", 200 } );
			events.dispatch(
			    entity_input_event_t{ "team_door-team_proxy", "logic_coop_manager", "OnProxyRelay1", "", 201 } );
			events.dispatch( cm_flags_event_t{ 1, 300 } );
			events.dispatch( cm_flags_event_t{ 1, 301 } );
			events.dispatch( level_end_event_t{ "mp_coop_doors", 400 } );

			const std::string expected =
			    "start@100 Ground Orange@160 Portal@190 End Trigger Blue@200 Flags Orange@300 stop@400 ";
			if( recorder.m_log != expected ) {
				std::printf( "  got: %s\n", recorder.m_log.c_str( ) );
				return false;
			}

			// a coop-only set stays off in single player.
			doors.m_conditions.m_coop = 1;
			const bool off_in_single  = matcher.set( doors, false, "cm" ) && !matcher.active( ) &&
			                           events.listener_count( event_t::entity_input ) == 0;
			const bool off_outside_cm = matcher.set( doors, true, "fullgame" ) && !matcher.active( );
			const bool back_on        = matcher.set( doors, true, "cm" ) &&
			                     events.listener_count( event_t::entity_input ) == 1;
			matcher.clear( );
			const bool cleared = events.listener_count( event_t::entity_input ) == 0;
			matcher.remove( );

			if( !off_in_single || !off_outside_cm || !back_on || !cleared ||
			    events.listener_count( event_t::frame ) != 0 )
				return false;

			// the same run with the splits going into the CM timer.
			Events       timed;
			timer::Timer timer;
			Matcher      to_timer;
			doors.m_conditions.m_coop = -1;

			if( !timer.install( { &timed, nullptr, nullptr } ) || !to_timer.install( timed, timer_listener( timer ) ) ||
			    !to_timer.set( doors, true, "cm" ) )
				return false;

			timed.dispatch( level_start_event_t{ "mp_coop_doors", 100 } );
			timed.dispatch( cm_timer_start_event_t{ 100 } );
			timed.dispatch(
			    entity_input_event_t{ "team_door-team_proxy", "logic_coop_manager", "OnProxyRelay1", "", 250 } );

			return timer.split_count( ) == 1 &&
			       std::strcmp( timer.splits( )[ 0 ].m_split.m_name, "End Trigger Blue" ) == 0 &&
			       timer.splits( )[ 0 ].m_split.m_ticks == 150;
		}

		// an instant savestate keeps how far the set got: a rule that
		// fired after the save fires again once it loads, and progress of a
		// set that changed since is refused.
		bool test_matcher_progress( ) {
			trigger_set_t doors;

			if( !import_fixture( "doors.cfg", doors ) )
				return false;

			Events     events;
			recorder_t recorder;
			Matcher    matcher;

			if( !matcher.install( events, recorder.listener( ) ) || !matcher.set( doors, true, "cm" ) )
				return false;

			events.dispatch( level_start_event_t{ "mp_coop_doors", 100 } );
			Matcher::progress_t saved{ };
			matcher.save_progress( saved );
			events.dispatch(
			    entity_input_event_t{ "team_door-team_proxy", "logic_coop_manager", "OnProxyRelay1", "", 200 } );
			events.dispatch(
			    entity_input_event_t{ "team_door-team_proxy", "logic_coop_manager", "OnProxyRelay1", "", 201 } );
			const bool restored = matcher.restore_progress( saved );
			events.dispatch(
			    entity_input_event_t{ "team_door-team_proxy", "logic_coop_manager", "OnProxyRelay1", "", 210 } );

			const std::string expected = "start@100 End Trigger Blue@200 End Trigger Blue@210 ";
			if( !restored || recorder.m_log != expected ) {
				std::printf( "  got: %s\n", recorder.m_log.c_str( ) );
				return false;
			}

			return matcher.set( doors, true, "cm" ) && !matcher.restore_progress( saved );
		}

		// #256: a recorded run's split times from its positions: zone splits
		// count from the load start, stop-only flags and end rules are
		// skipped, and a set that needs any other event gives none.
		bool test_replay_splits( ) {
			trigger_set_t set;
			set.m_name           = "Test";
			set.m_maps           = { "sp_test" };
			set.m_default_action = action_t::split;

			rule_t start;
			start.m_name   = "Start";
			start.m_kind   = rule_kind_t::load;
			start.m_action = action_t::start;
			rule_t first;
			first.m_name   = "First";
			first.m_kind   = rule_kind_t::zone;
			first.m_zone   = { { 100.0f, 0.0f, 0.0f }, { 20.0f, 20.0f, 20.0f }, 0.0f };
			rule_t second  = first;
			second.m_name  = "Second";
			second.m_zone  = { { 200.0f, 0.0f, 0.0f }, { 20.0f, 20.0f, 20.0f }, 0.0f };
			second.m_after = "First";
			rule_t finish;
			finish.m_name   = "Finish";
			finish.m_kind   = rule_kind_t::flags;
			finish.m_action = action_t::stop;
			set.m_rules     = { start, first, second, finish };

			// the player stands in second's box first (too early: it waits for
			// First), then walks along x through first's box and second's.
			std::vector< replay_point_t > points;

			for( std::int32_t tick = 50; tick <= 300; ++tick ) {
				const float x = tick < 80 ? 200.0f : static_cast< float >( tick - 80 );
				points.push_back( { tick, { x, 0.0f, 0.0f } } );
			}

			// x = tick - 80 enters (90, 110) at tick 171 and (190, 210) at 271.
			split_t           splits[ 4 ]{ };
			const std::size_t count = replay_splits( set, "cm", points.data( ), points.size( ), splits, 4 );
			const bool        timed = count == 2 && std::strcmp( splits[ 0 ].m_name, "First" ) == 0 &&
			                   splits[ 0 ].m_ticks == 121 && std::strcmp( splits[ 1 ].m_name, "Second" ) == 0 &&
			                   splits[ 1 ].m_ticks == 221;
			const bool capped = replay_splits( set, "cm", points.data( ), points.size( ), splits, 1 ) == 1 &&
			                    splits[ 0 ].m_ticks == 121;

			// an entity split can't be seen in positions; a flags split neither.
			trigger_set_t entity = set;
			rule_t        door;
			door.m_name        = "Door";
			door.m_kind        = rule_kind_t::entity;
			door.m_target_name = "door";
			door.m_input_name  = "Open";
			entity.m_rules.push_back( door );
			trigger_set_t flags            = set;
			flags.m_rules.back( ).m_action = action_t::split;

			// no start rule: nothing runs, so no splits.
			trigger_set_t unstarted = set;
			unstarted.m_rules.erase( unstarted.m_rules.begin( ) );

			const bool refused = replay_splits( entity, "cm", points.data( ), points.size( ), splits, 4 ) == 0 &&
			                     replay_splits( flags, "cm", points.data( ), points.size( ), splits, 4 ) == 0 &&
			                     replay_splits( unstarted, "cm", points.data( ), points.size( ), splits, 4 ) == 0 &&
			                     replay_splits( set, "cm", nullptr, 0, splits, 4 ) == 0;

			if( !( timed && capped && refused ) )
				std::printf( "  count=%zu first=%d second=%d capped=%d refused=%d\n", count, splits[ 0 ].m_ticks,
				             splits[ 1 ].m_ticks, capped, refused );

			return timed && capped && refused;
		}

		// the rest by hand: start versus force_start, after, cycle, jump,
		// crouch fly, pause and resume, rotated zones, class names, wildcards.
		bool test_matcher_rules( ) {
			trigger_set_t set;
			set.m_name           = "Test";
			set.m_maps           = { "sp_test" };
			set.m_default_action = action_t::split;

			const auto rule = [ & ]( const char* name, rule_kind_t kind,
			                         action_t action = action_t::inherit ) -> rule_t& {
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
			rule_t& after       = rule( "After Door", rule_kind_t::zone );
			after.m_zone        = { { 0.0f, 0.0f, 0.0f }, { 200.0f, 20.0f, 100.0f }, 90.0f };
			after.m_after       = "Door";
			rule_t& jump        = rule( "Jump", rule_kind_t::jump );
			jump.m_zone         = { { 500.0f, 0.0f, 0.0f }, { 100.0f, 100.0f, 100.0f }, 0.0f };
			rule_t& cycle       = rule( "Cycle", rule_kind_t::flags );
			cycle.m_cycle_every = 4;
			rule( "Fly", rule_kind_t::crouch_fly ).m_player             = 1;
			rule( "Hold", rule_kind_t::portal, action_t::pause ).m_zone = {
			    { 0.0f, 0.0f, 0.0f }, { 10.0f, 10.0f, 10.0f }, 0.0f };
			set.m_rules.back( ).m_portal = 1;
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

			matcher.on_flags( 0, 41 );                       // cycle 4: moves to the next tick ending a cycle, 43
			events.dispatch( crouch_fly_event_t{ 0, 50 } );  // the wrong player
			events.dispatch( crouch_fly_event_t{ 1, 51 } );
			matcher.on_portal( 0, 0, { 0.0f, 0.0f, 0.0f }, 60 );  // blue: the rule wants orange
			matcher.on_portal( 0, 1, { 0.0f, 0.0f, 0.0f }, 61 );
			matcher.on_level_end( 70 );
			matcher.on_level_start( 80 );
			matcher.on_entity_input( { "door_left", "prop_door", "Open", "", 90 } );

			const std::string expected =
			    "start@10 Door@20 After Door@21 Jump@31 Cycle@43 Fly@51 pause@61 resume@70 start@80 Door@90 ";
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
			if( !( import_fixture( "doors.cfg", doors ) ) )
				return false;

			write_file( base_path( folder.c_str( ), "mp_coop_doors" ), write_set( doors ) );

			trigger_set_t loaded;
			std::string   error;
			if( !( load_for_map( folder.c_str( ), "mp_coop_doors", loaded, error ) && loaded.m_rules.size( ) == 10 ) )
				return false;

			doors.m_rules.resize( 2 );
			write_file( user_path( folder.c_str( ), "mp_coop_doors" ), write_set( doors ) );
			if( !( load_for_map( folder.c_str( ), "mp_coop_doors", loaded, error ) && loaded.m_rules.size( ) == 2 ) )
				return false;

			// a broken user file is reported, not skipped for the base one.
			write_file( user_path( folder.c_str( ), "mp_coop_doors" ), "{ broken" );
			if( !( !load_for_map( folder.c_str( ), "mp_coop_doors", loaded, error ) &&
			       error.find( "user" ) != std::string::npos ) )
				return false;

			if( !( !load_for_map( folder.c_str( ), "sp_a1_intro1", loaded, error ) && error.empty( ) ) )
				return false;

			return true;
		}

		// a map load reads its set and says what became of it; a broken file is the one failure.
		bool test_load_map( ) {
			TempFolder        root{ "triggers_load_map" };
			const std::string folder = root.path( );
			std::error_code   error_code;
			fs::create_directories( fs::u8path( root.file( "triggers/base" ) ), error_code );
			fs::create_directories( fs::u8path( root.file( "triggers/user" ) ), error_code );

			trigger_set_t doors;
			if( !( import_fixture( "doors.cfg", doors ) ) )
				return false;

			write_file( base_path( folder.c_str( ), "mp_coop_doors" ), write_set( doors ) );

			Matcher matcher;
			if( !( matcher.load_map( folder.c_str( ), "mp_coop_doors", true, "cm" ) && matcher.active( ) &&
			       std::strstr( matcher.status( ), "10 rules" ) ) )
				return false;

			if( !( matcher.load_map( folder.c_str( ), "mp_coop_doors", false, "fullgame" ) && !matcher.active( ) &&
			       std::strstr( matcher.status( ), "doesn't apply" ) ) )
				return false;

			if( !( matcher.load_map( folder.c_str( ), "sp_a1_intro1", false, "cm" ) && !matcher.active( ) &&
			       std::strstr( matcher.status( ), "no set for sp_a1_intro1" ) ) )
				return false;

			write_file( user_path( folder.c_str( ), "mp_coop_doors" ), "{ broken" );
			if( !( !matcher.load_map( folder.c_str( ), "mp_coop_doors", true, "cm" ) && !matcher.active( ) &&
			       std::strstr( matcher.status( ), "user" ) ) )
				return false;

			if( !( matcher.load_map( folder.c_str( ), nullptr, true, "cm" ) && !matcher.active( ) &&
			       matcher.status( )[ 0 ] == '\0' ) )
				return false;

			return true;
		}

		// the online update is on until the player turns the setting off.
		bool test_base_updates_setting( ) {
			Config config;
			if( !( base_updates_enabled( config ) ) )
				return false;

			const setting_id_t setting = config.find( "triggers_base_updates" );
			if( !( setting != invalid_setting && config.set_toggle( setting, false ) &&
			       !base_updates_enabled( config ) ) )
				return false;

			return config.set_toggle( setting, true ) && base_updates_enabled( config );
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
				    std::find( set.m_maps.begin( ), set.m_maps.end( ), map ) == set.m_maps.end( ) ||
				    set.m_source.m_upstream != base_upstream || set.m_source.m_commit.size( ) != 40 ||
				    ( !commit.empty( ) && set.m_source.m_commit != commit ) || set.m_source.m_file.size( ) < 5 ||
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
			if( !( import_fixture( "doors.cfg", mine ) ) )
				return false;

			mine.m_rules.resize( 2 );
			std::error_code error_code;
			fs::create_directories( fs::u8path( user_data + "/triggers/user" ), error_code );
			const std::string user_file = user_path( user_data.c_str( ), "mp_coop_doors" );
			write_file( user_file, write_set( mine ) );
			const std::string user_text = read_text( user_file );

			base_install_t result;
			if( !( install_base( shipped.c_str( ), user_data.c_str( ), result ) && result.m_sets == 3 &&
			       result.m_updated == 3 && result.m_failed == 0 &&
			       result.m_commit == "1111111111111111111111111111111111111111" && result.m_problem.empty( ) ) )
				return false;

			if( !( read_text( base_path( user_data.c_str( ), "sp_a1_tramride" ) ) ==
			       read_text( shipped + "/sp_a1_tramride.triggers.json" ) ) )
				return false;

			// nothing to do the second time.
			if( !( install_base( shipped.c_str( ), user_data.c_str( ), result ) && result.m_updated == 0 ) )
				return false;

			// a damaged installed file is replaced; a newer commit replaces them all.
			write_file( base_path( user_data.c_str( ), "st_a1_tramride" ), "{ broken" );
			if( !( install_base( shipped.c_str( ), user_data.c_str( ), result ) && result.m_updated == 1 ) )
				return false;

			write_shipped( root, "2222222222222222222222222222222222222222" );
			if( !( install_base( shipped.c_str( ), user_data.c_str( ), result ) && result.m_updated == 3 &&
			       result.m_commit == "2222222222222222222222222222222222222222" ) )
				return false;

			trigger_set_t loaded;
			std::string   error;
			if( !( load_for_map( user_data.c_str( ), "sp_a1_tramride", loaded, error ) &&
			       loaded.m_source.m_commit == "2222222222222222222222222222222222222222" ) )
				return false;

			// the user's file is untouched and still wins over base.
			if( !( read_text( user_file ) == user_text &&
			       load_for_map( user_data.c_str( ), "mp_coop_doors", loaded, error ) && loaded.m_rules.size( ) == 2 ) )
				return false;

			// the worker does the same, off the calling thread.
			BaseInstaller installer;
			write_shipped( root, "3333333333333333333333333333333333333333" );
			if( !( installer.start( shipped.c_str( ), user_data.c_str( ) ) ) )
				return false;

			installer.stop( );

			return installer.done( ) && installer.result( ).m_updated == 3 && installer.result( ).m_problem.empty( ) &&
			       read_text( user_file ) == user_text;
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
			if( !( import_fixture( "doors.cfg", mine ) ) )
				return false;

			write_file( user_path( user_data.c_str( ), "mp_coop_doors" ), write_set( mine ) );

			base_install_t result;
			if( !( !install_base( shipped.c_str( ), user_data.c_str( ), result ) &&
			       result.m_problem.find( "can't make" ) != std::string::npos && result.m_updated == 0 ) )
				return false;

			trigger_set_t loaded;
			std::string   error;
			if( !( load_for_map( user_data.c_str( ), "mp_coop_doors", loaded, error ) && loaded.m_name == "Doors" ) )
				return false;

			if( load_for_map( user_data.c_str( ), "sp_a1_tramride", loaded, error ) )
				return false;

			// a damaged shipped file is reported and skipped; the others install.
			fs::remove( fs::u8path( user_data + "/triggers/base" ), error_code );
			write_file( shipped + "/st_a1_tramride.triggers.json", "{ broken" );
			if( !( !install_base( shipped.c_str( ), user_data.c_str( ), result ) && result.m_updated == 2 &&
			       result.m_failed == 1 && result.m_problem.find( "st_a1_tramride" ) != std::string::npos ) )
				return false;

			return !install_base( root.file( "missing" ).c_str( ), user_data.c_str( ), result ) &&
			       result.m_problem.find( "no base set" ) != std::string::npos;
		}

		// the whole community set, when a checkout sits in the ignored
		// .tools/portal2-mtriggers (scripts/triggers_base.ps1 makes one);
		// skipped otherwise. the mtriggers.cfg files only exec the others.
		// with the checkout at the shipped commit, the shipped files must be
		// exactly what the importer makes of it.
		bool test_full_set( ) {
			const fs::path folder = fs::path{ __FILE__ }.parent_path( ).parent_path( ) / ".tools" / "portal2-mtriggers";
			std::error_code error_code;

			if( !fs::is_directory( folder, error_code ) )
				return true;

			std::size_t files = 0, failed = 0;

			for( const fs::directory_entry& entry : fs::recursive_directory_iterator( folder, error_code ) ) {
				if( entry.path( ).extension( ) != ".cfg" || entry.path( ).filename( ) == "mtriggers.cfg" )
					continue;

				++files;

				if( !round_trips( read_text( entry.path( ).u8string( ) ),
				                  entry.path( ).filename( ).u8string( ).c_str( ) ) )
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

			if( read_text( ( shipped_folder( ) / ( sets[ 0 ].m_maps[ 0 ] + ".triggers.json" ) ).u8string( ) )
			        .find( "\"commit\": \"" + head + "\"" ) != std::string::npos ) {
				for( const trigger_set_t& set : sets ) {
					for( const std::string& map : set.m_maps ) {
						if( read_text( ( shipped_folder( ) / ( map + ".triggers.json" ) ).u8string( ) ) !=
						    write_set( set ) )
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

		fake_github_t make_github( const char* commit, const char* date,
		                           std::vector< std::pair< std::string, std::string > > files ) {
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
				body = R"({ "sha": ")" + github->m_commit +
				       R"(", "commit": { "author": { "date": "2020-01-01T00:00:00Z" }, "committer": { "date": ")" +
				       github->m_date + R"(" } } })";
			else if( url == "https://api.github.com/repos/p2sr/portal2-mtriggers/git/trees/" + github->m_commit +
			                    "?recursive=1" ) {
				body =
				    R"({ "sha": ")" + github->m_commit +
				    R"(", "truncated": false, "tree": [ { "path": "README.md", "type": "blob" }, { "path": "portal2", "type": "tree" },)"
				    R"( { "path": "portal2/mtriggers.cfg", "type": "blob" })";

				for( const auto& file : github->m_files )
					body += R"(, { "path": ")" + file.first + R"(", "type": "blob" })";

				if( !github->m_extra_path.empty( ) )
					body += R"(, { "path": ")" + github->m_extra_path + R"(", "type": "blob" })";

				body += " ] }";
			}
			else {
				for( const auto& file : github->m_files ) {
					if( url == "https://raw.githubusercontent.com/p2sr/portal2-mtriggers/" + github->m_commit + "/" +
					               file.first &&
					    file.first != github->m_missing )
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
			if( !( import_fixture( "doors.cfg", mine ) ) )
				return false;

			mine.m_rules.resize( 2 );
			std::error_code error_code;
			fs::create_directories( fs::u8path( user_data + "/triggers/user" ), error_code );
			const std::string user_file = user_path( user_data.c_str( ), "mp_coop_doors" );
			write_file( user_file, write_set( mine ) );
			const std::string user_text = read_text( user_file );

			base_install_t installed;
			if( !( install_base( shipped.c_str( ), user_data.c_str( ), installed ) && installed.m_updated == 3 ) )
				return false;

			// upstream moved on: doors only (tramride's two maps were dropped), at 2000.
			fake_github_t github = make_github( "2222222222222222222222222222222222222222", "1970-01-01T00:33:20Z",
			                                    { { "portal2/coop/doors.cfg", read_text( fixture( "doors.cfg" ) ) } } );
			base_update_t result;
			if( !( update_base( user_data.c_str( ), fake_options( github, 50000 ), result ) && result.m_checked &&
			       result.m_updated && result.m_problem.empty( ) && result.m_commit == github.m_commit &&
			       github.m_requests == 3 && github.m_agents[ 0 ] == "P2SR-Client/test" ) )
				return false;

			upstream_commit_t manifest;
			trigger_set_t     loaded;
			std::string       error;
			if( !( read_upstream( base, manifest ) && manifest.m_commit == github.m_commit &&
			       manifest.m_committed_at == 2000 ) )
				return false;

			if( !( same_folder_files( base, { "mp_coop_doors.triggers.json", upstream_file } ) ) )
				return false;

			if( !( same_folder_files( user_data + "/triggers", { "base", "user", "update.json" } ) ) )
				return false;

			if( !( read_text( base_path( user_data.c_str( ), "mp_coop_doors" ) ).find( "portal2/coop/doors.cfg" ) !=
			       std::string::npos ) )
				return false;

			if( !( read_text( user_file ) == user_text &&
			       load_for_map( user_data.c_str( ), "mp_coop_doors", loaded, error ) && loaded.m_rules.size( ) == 2 ) )
				return false;

			// within a day nothing is asked; after it, an unchanged upstream changes nothing.
			if( !( update_base( user_data.c_str( ), fake_options( github, 50000 + base_update_interval - 1 ),
			                    result ) &&
			       !result.m_checked && github.m_requests == 3 ) )
				return false;

			if( !( update_base( user_data.c_str( ), fake_options( github, 50000 + base_update_interval ), result ) &&
			       result.m_checked && !result.m_updated && github.m_requests == 4 ) )
				return false;

			// a client shipping the older commit leaves the download alone...
			if( !( install_base( shipped.c_str( ), user_data.c_str( ), installed ) && installed.m_kept_newer &&
			       installed.m_updated == 0 && installed.m_commit == github.m_commit ) )
				return false;

			if( !( read_upstream( base, manifest ) && manifest.m_commit == github.m_commit ) )
				return false;

			// ...and one shipping a later commit replaces it, tramride included.
			write_shipped( root, "3333333333333333333333333333333333333333", 3000 );
			if( !( install_base( shipped.c_str( ), user_data.c_str( ), installed ) && !installed.m_kept_newer &&
			       installed.m_updated == 3 && installed.m_problem.empty( ) ) )
				return false;

			if( !( read_upstream( base, manifest ) &&
			       manifest.m_commit == "3333333333333333333333333333333333333333" ) )
				return false;

			if( !( load_for_map( user_data.c_str( ), "sp_a1_tramride", loaded, error ) &&
			       loaded.m_source.m_commit == "3333333333333333333333333333333333333333" ) )
				return false;

			// upstream's head being older than the installed set changes nothing either.
			if( !( update_base( user_data.c_str( ), fake_options( github, 50000 + 3 * base_update_interval ),
			                    result ) &&
			       result.m_checked && !result.m_updated &&
			       result.m_commit == "3333333333333333333333333333333333333333" ) )
				return false;

			return read_text( user_file ) == user_text;
		}

		// a download that fails anywhere leaves base/ as it was, says why, and
		// leaves nothing behind; a check that fails still counts for the day.
		bool test_base_update_failures( ) {
			TempFolder        root{ "triggers_update_bad" };
			const std::string user_data = root.file( "user data" );
			const std::string shipped   = root.file( "shipped" );
			const std::string base      = user_data + "/triggers/base";
			write_shipped( root, "1111111111111111111111111111111111111111", 1000 );
			base_install_t installed;
			if( !( install_base( shipped.c_str( ), user_data.c_str( ), installed ) ) )
				return false;

			const std::string doors = read_text( base_path( user_data.c_str( ), "mp_coop_doors" ) );

			fake_github_t github =
			    make_github( "2222222222222222222222222222222222222222", "1970-01-01T00:33:20Z",
			                 { { "portal2/coop/doors.cfg", read_text( fixture( "doors.cfg" ) ) },
			                   { "portal2/sp/tramride.cfg", read_text( fixture( "tramride.cfg" ) ) } } );
			const auto unchanged = [ & ]( const base_update_t& result, const char* problem ) {
				upstream_commit_t manifest;
				return !result.m_updated && result.m_problem.find( problem ) != std::string::npos &&
				       read_upstream( base, manifest ) &&
				       manifest.m_commit == "1111111111111111111111111111111111111111" &&
				       read_text( base_path( user_data.c_str( ), "mp_coop_doors" ) ) == doors &&
				       same_folder_files( user_data + "/triggers", { "base", "update.json" } );
			};

			std::int64_t  now = 100000;
			base_update_t result;

			// a file that answers 404.
			github.m_missing = "portal2/sp/tramride.cfg";
			if( !( !update_base( user_data.c_str( ), fake_options( github, now ), result ) && result.m_checked &&
			       unchanged( result, "404" ) ) )
				return false;

			// the failed check still counts: nothing is asked again today.
			const std::size_t asked = github.m_requests;
			if( !( update_base( user_data.c_str( ), fake_options( github, now + 60 ), result ) && !result.m_checked &&
			       github.m_requests == asked ) )
				return false;

			github.m_missing.clear( );

			// a file that doesn't convert.
			now += base_update_interval;
			github.m_files[ 1 ].second = "sar_speedrun_cc_rule \"Broken\" nonsense";
			if( !( !update_base( user_data.c_str( ), fake_options( github, now ), result ) &&
			       unchanged( result, "doesn't convert" ) ) )
				return false;

			github.m_files[ 1 ].second = read_text( fixture( "tramride.cfg" ) );

			// a path that would leave the staging folder.
			now += base_update_interval;
			github.m_extra_path = "portal2/../../evil.cfg";
			if( !( !update_base( user_data.c_str( ), fake_options( github, now ), result ) &&
			       unchanged( result, "won't download" ) && !fs::exists( fs::u8path( user_data ) / "evil.cfg" ) &&
			       !fs::exists( fs::u8path( root.path( ) ) / "evil.cfg" ) ) )
				return false;

			github.m_extra_path.clear( );

			// an unreadable commit answer, and no network at all.
			now += base_update_interval;
			github.m_date = "yesterday";
			if( !( !update_base( user_data.c_str( ), fake_options( github, now ), result ) &&
			       unchanged( result, "unreadable" ) ) )
				return false;

			now += base_update_interval;
			base_update_options_t offline = fake_options( github, now );
			offline.m_fetch               = []( void*, const os::http_request_t& ) {
                os::http_response_t response;
                response.m_status = os::http_status_t::network_error;

                return response;
			};

			if( !( !update_base( user_data.c_str( ), offline, result ) && unchanged( result, "network error" ) ) )
				return false;

			// with all fixed, it goes through.
			now += base_update_interval;
			github.m_date = "1970-01-01T00:33:20Z";

			return update_base( user_data.c_str( ), fake_options( github, now ), result ) && result.m_updated &&
			       read_text( base_path( user_data.c_str( ), "sp_a1_tramride" ) ).size( ) > 0;
		}

		// the worker asks the network only when given update options.
		bool test_base_update_worker( ) {
			TempFolder        root{ "triggers_update_worker" };
			const std::string user_data = root.file( "user data" );
			write_shipped( root, "1111111111111111111111111111111111111111", 1000 );
			fake_github_t github = make_github( "1111111111111111111111111111111111111111", "1970-01-01T00:16:40Z",
			                                    { } );

			BaseInstaller off;
			if( !( off.start( root.file( "shipped" ).c_str( ), user_data.c_str( ) ) ) )
				return false;

			off.stop( );
			if( !( off.done( ) && !off.update_asked( ) && github.m_requests == 0 && off.result( ).m_updated == 3 ) )
				return false;

			BaseInstaller               on;
			const base_update_options_t options = fake_options( github, 1000000 );
			if( !( on.start( root.file( "shipped" ).c_str( ), user_data.c_str( ), &options ) ) )
				return false;

			on.stop( );

			return on.done( ) && on.update_asked( ) && on.update_result( ).m_checked &&
			       !on.update_result( ).m_updated && on.update_result( ).m_problem.empty( ) && github.m_requests == 1;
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
			write_file( base + "/" + upstream_file,
			            write_upstream( { "0000000000000000000000000000000000000000", 1 } ) );

			base_update_t               result;
			const base_update_options_t options{ nullptr, nullptr, "P2SR-Client/live-test", unix_time( ), nullptr };
			const bool                  ok = update_base( user_data.c_str( ), options, result );
			upstream_commit_t           manifest;
			read_upstream( base, manifest );
			std::size_t maps = 0;

			for( const fs::directory_entry& entry : fs::directory_iterator( fs::u8path( base ), error_code ) )
				maps += entry.path( ).filename( ).u8string( ) != upstream_file;

			std::printf( "  live update: %s, %s at %lld, %zu map files%s%s\n", ok ? "ok" : "failed",
			             manifest.m_commit.c_str( ), static_cast< long long >( manifest.m_committed_at ), maps,
			             result.m_problem.empty( ) ? "" : ": ", result.m_problem.c_str( ) );

			return ok && result.m_updated && maps > 100 && result.m_commit == manifest.m_commit;
		}

		// ---- the editor (3.13) ------------------------------------------------------

		bool near( float value, float expected ) {
			return std::fabs( value - expected ) < 0.01f;
		}

		bool near( const vector_t& value, const vector_t& expected ) {
			return near( value.m_x, expected.m_x ) && near( value.m_y, expected.m_y ) &&
			       near( value.m_z, expected.m_z );
		}

		// test_engine.cpp's camera: at (10, 20, 30) looking along +x, 90
		// degrees wide, near 4 and far 4096, on a 1280 x 720 screen.
		view_matrix_t camera( ) {
			const float near_plane = 4.0f, far_plane = 4096.0f;
			const float a = far_plane / ( far_plane - near_plane ),
			            b = -near_plane * far_plane / ( far_plane - near_plane );

			return { { { 0, -1, 0, 20 }, { 0, 0, 1, -30 }, { a, 0, 0, -10 * a + b }, { 1, 0, 0, -10 } } };
		}

		// dropping, moving, resizing (dragging faces) and turning zones.
		bool test_editor_zones( ) {
			const zone_t dropped = zone_at( { 100.0f, 200.0f, 0.0f } );
			if( !( near( dropped.m_center, { 100.0f, 200.0f, 40.0f } ) && near( dropped.m_size, dropped_zone_size ) &&
			       dropped.m_angle == 0.0f && in_zone( dropped, { 100.0f, 200.0f, 1.0f } ) &&
			       in_zone( dropped, { 100.0f, 200.0f, 72.0f } ) ) )
				return false;

			// handles sit on the faces, in the zone's own turned axes.
			const zone_t turned{ { 0.0f, 0.0f, 0.0f }, { 100.0f, 50.0f, 20.0f }, 90.0f };
			if( !( near( handle_point( turned, handle_t::right ), { 0.0f, 50.0f, 0.0f } ) &&
			       near( handle_point( turned, handle_t::front ), { -25.0f, 0.0f, 0.0f } ) &&
			       near( handle_point( turned, handle_t::top ), { 0.0f, 0.0f, 10.0f } ) &&
			       near( handle_point( turned, handle_t::centre ), { 0.0f, 0.0f, 0.0f } ) ) )
				return false;

			// the right face follows a ray crossing its axis at y = 80; the left face stays at -50.
			zone_t zone = turned;
			if( !( drag_handle( zone, handle_t::right, { 30.0f, 80.0f, 100.0f }, { 0.0f, 0.0f, -1.0f } ) &&
			       near( zone.m_size.m_x, 130.0f ) && near( zone.m_center, { 0.0f, 15.0f, 0.0f } ) &&
			       near( handle_point( zone, handle_t::left ), { 0.0f, -50.0f, 0.0f } ) ) )
				return false;

			// past the opposite face the zone keeps min_zone_size.
			if( !( drag_handle( zone, handle_t::right, { 0.0f, -500.0f, 100.0f }, { 0.0f, 0.0f, -1.0f } ) &&
			       near( zone.m_size.m_x, min_zone_size ) &&
			       near( handle_point( zone, handle_t::left ), { 0.0f, -50.0f, 0.0f } ) ) )
				return false;

			// a ray along the axis can't say where the face goes.
			if( drag_handle( zone, handle_t::top, { 0.0f, 0.0f, 100.0f }, { 0.0f, 0.0f, -1.0f } ) )
				return false;

			// the top face goes up; the centre slides across the floor plane.
			zone = turned;
			if( !( drag_handle( zone, handle_t::top, { 50.0f, 0.0f, 40.0f }, { -1.0f, 0.0f, 0.0f } ) &&
			       near( zone.m_size.m_z, 50.0f ) && near( zone.m_center.m_z, 15.0f ) ) )
				return false;

			if( !( drag_handle( zone, handle_t::centre, { 300.0f, 300.0f, 115.0f }, { 0.0f, 0.0f, -1.0f } ) &&
			       near( zone.m_center, { 300.0f, 300.0f, 15.0f } ) &&
			       !drag_handle( zone, handle_t::centre, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f } ) ) )
				return false;

			// on screen: the handle nearest the click, within the radius.
			const view_matrix_t view = camera( );
			const zone_t        ahead{ { 110.0f, 20.0f, 30.0f }, { 40.0f, 40.0f, 40.0f }, 0.0f };
			float               x{ };
			float               y{ };
			if( !( world_to_screen( view, handle_point( ahead, handle_t::top ), 1280, 720, x, y ) &&
			       pick_handle( ahead, view, 1280, 720, x + 3.0f, y, 16.0f ) == handle_t::top &&
			       pick_handle( ahead, view, 1280, 720, 640.0f, 360.0f, 16.0f ) == handle_t::centre &&
			       pick_handle( ahead, view, 1280, 720, 10.0f, 10.0f, 16.0f ) == handle_t::count ) )
				return false;

			// the editor keeps zones of zone rules only, and angles in [0, 360).
			Editor editor;
			editor.begin( "sp_test", nullptr, set_origin_t::none );
			if( !( editor.add_zone( { 0.0f, 0.0f, 0.0f } ) && editor.set_zone( 0, zone_at( { 10.0f, 0.0f, 0.0f } ) ) &&
			       near( editor.set( ).m_rules[ 0 ].m_zone.m_center.m_x, 10.0f ) &&
			       editor.rotate_zone( 0, -rotate_step ) && near( editor.set( ).m_rules[ 0 ].m_zone.m_angle, 345.0f ) &&
			       editor.rotate_zone( 0, 30.0f ) && near( editor.set( ).m_rules[ 0 ].m_zone.m_angle, 15.0f ) &&
			       !editor.set_zone( 0, { { }, { 0.0f, 1.0f, 1.0f }, 0.0f } ) ) )
				return false;

			rule_t load;
			load.m_name = "Start";
			trigger_set_t with_load;
			with_load.m_name = "Test";
			with_load.m_maps = { "sp_test" };
			with_load.m_rules.push_back( load );
			editor.begin( "sp_test", &with_load, set_origin_t::base );
			if( !( !editor.set_zone( 0, zone_at( { 1.0f, 0.0f, 0.0f } ) ) && !editor.rotate_zone( 0, 15.0f ) &&
			       !editor.dirty( ) && editor.selected_zone( ) == nullptr ) )
				return false;

			return true;
		}

		logged_input_t input_of( const char* target, const char* class_name, const char* input,
		                         const char* parameter = "" ) {
			logged_input_t logged{ };
			copy_text( logged.m_target_name, target );
			copy_text( logged.m_class_name, class_name );
			copy_text( logged.m_input_name, input );
			copy_text( logged.m_parameter, parameter );

			return logged;
		}

		// picking inputs, renaming, reordering, actions and removing.
		bool test_editor_rules( ) {
			// the log keeps the newest distinct inputs; a repeat moves to the front.
			InputLog log;
			log.add( { "door", "prop_door", "Open", "", 1 } );
			log.add( { "", "logic_auto", "OnMapSpawn", "", 2 } );
			log.add( { "door", "prop_door", "Open", "", 3 } );
			if( !( log.count( ) == 2 && std::strcmp( log.newest( 0 ).m_target_name, "door" ) == 0 &&
			       log.newest( 0 ).m_tick == 3 && std::strcmp( log.newest( 1 ).m_class_name, "logic_auto" ) == 0 ) )
				return false;

			for( std::int32_t tick = 0; tick < 40; ++tick ) {
				const std::string name = "relay_" + std::to_string( tick );
				log.add( { name.c_str( ), "logic_relay", "Trigger", "", tick } );
			}

			if( !( log.count( ) == InputLog::capacity &&
			       std::strcmp( log.newest( 0 ).m_target_name, "relay_39" ) == 0 &&
			       std::strcmp( log.newest( InputLog::capacity - 1 ).m_target_name, "relay_8" ) == 0 ) )
				return false;

			Editor editor;
			editor.begin( "sp_test", nullptr, set_origin_t::none );
			if( !( editor.editing( ) && editor.set( ).m_name == "sp_test" && editor.set( ).m_maps.size( ) == 1 &&
			       editor.selected( ) == -1 ) )
				return false;

			// a named entity is matched by name, an unnamed one by class; the parameter is kept.
			if( !( editor.add_input( input_of( "door", "prop_door", "Open" ) ) &&
			       editor.add_input( input_of( "", "logic_auto", "OnMapSpawn" ) ) &&
			       editor.add_input( input_of( "door", "prop_door", "Open", "1" ) ) &&
			       !editor.add_input( input_of( "door", "prop_door", "" ) ) ) )
				return false;

			const std::vector< rule_t >& rules = editor.set( ).m_rules;
			if( !( rules.size( ) == 3 && rules[ 0 ].m_name == "door Open" && rules[ 0 ].m_target_name == "door" &&
			       rules[ 0 ].m_class_name.empty( ) && !rules[ 0 ].m_has_parameter &&
			       rules[ 1 ].m_name == "logic_auto OnMapSpawn" && rules[ 1 ].m_class_name == "logic_auto" &&
			       rules[ 2 ].m_name == "door Open 2" && rules[ 2 ].m_has_parameter && rules[ 2 ].m_parameter == "1" &&
			       editor.selected( ) == 2 && editor.dirty( ) ) )
				return false;

			// zones are named after the first free split number.
			if( !( editor.add_zone( { 0.0f, 0.0f, 0.0f } ) && editor.add_zone( { 0.0f, 0.0f, 0.0f } ) &&
			       rules[ 3 ].m_name == "Split 1" && rules[ 4 ].m_name == "Split 2" ) )
				return false;

			// renaming keeps names unique and moves "after" references along.
			editor.add_zone( { 0.0f, 0.0f, 0.0f } );
			const_cast< trigger_set_t& >( editor.set( ) ).m_rules[ 5 ].m_after = "door Open";
			if( !( !editor.rename( 0, "Split 1" ) && !editor.rename( 0, "" ) && editor.rename( 0, "Door" ) &&
			       rules[ 0 ].m_name == "Door" && rules[ 5 ].m_after == "Door" ) )
				return false;

			// reordering moves the rule and keeps it selected.
			if( !( editor.reorder( 5, -5 ) && rules[ 0 ].m_name == "Split 3" && rules[ 1 ].m_name == "Door" &&
			       editor.selected( ) == 0 && !editor.reorder( 0, -1 ) && !editor.reorder( 0, 6 ) &&
			       editor.reorder( 0, 1 ) && rules[ 1 ].m_name == "Split 3" ) )
				return false;

			// start, split or stop.
			if( !( editor.set_action( 0, action_t::start ) && rules[ 0 ].m_action == action_t::start &&
			       editor.set_action( 5, action_t::stop ) && !editor.set_action( 9, action_t::stop ) ) )
				return false;

			// removing a rule frees the rules that waited for it.
			if( !( editor.remove( 0 ) && rules[ 0 ].m_name == "Split 3" && rules[ 0 ].m_after.empty( ) &&
			       rules.size( ) == 5 && editor.select( 4 ) && editor.remove( 4 ) && editor.selected( ) == 3 &&
			       !editor.remove( 9 ) ) )
				return false;

			// a crouch fly split takes the first free number too.
			const std::size_t before = rules.size( );
			if( !( editor.add_crouch_fly( ) && editor.add_crouch_fly( ) && rules.size( ) == before + 2 &&
			       rules[ before ].m_name == "Crouch fly 1" && rules[ before + 1 ].m_name == "Crouch fly 2" &&
			       rules[ before ].m_kind == rule_kind_t::crouch_fly && rules[ before ].m_action == action_t::split &&
			       rules[ before ].m_player == 0 && rules[ before ].m_after.empty( ) && editor.remove( before ) &&
			       editor.remove( before ) && rules.size( ) == before ) )
				return false;

			// a full set takes no more.
			Editor full;
			full.begin( "sp_test", nullptr, set_origin_t::none );

			for( std::size_t index = 0; index < Matcher::max_rules; ++index )
				full.add_zone( { 0.0f, 0.0f, 0.0f } );

			if( !( full.set( ).m_rules.size( ) == Matcher::max_rules && !full.add_zone( { } ) &&
			       !full.add_crouch_fly( ) && !full.add_input( input_of( "a", "b", "c" ) ) ) )
				return false;

			editor.end( );
			return !editor.editing( ) && editor.set( ).m_rules.empty( );
		}

		// saving writes the user's file in the format of docs/triggers.md and
		// never the base set; the matcher uses it for the next attempt.
		bool test_editor_save( ) {
			TempFolder        root{ "triggers_editor" };
			const std::string folder = root.path( );
			std::error_code   error_code;
			fs::create_directories( fs::u8path( root.file( "triggers/base" ) ), error_code );

			trigger_set_t doors;
			if( !( import_fixture( "doors.cfg", doors ) ) )
				return false;

			write_file( base_path( folder.c_str( ), "mp_coop_doors" ), write_set( doors ) );
			const std::string base_before = read_text( base_path( folder.c_str( ), "mp_coop_doors" ) );

			trigger_set_t loaded;
			std::string   error;
			if( !( load_for_map( folder.c_str( ), "mp_coop_doors", loaded, error ) ) )
				return false;

			Editor editor;
			editor.begin( "mp_coop_doors", &loaded, set_origin_t::base );
			const std::size_t added = loaded.m_rules.size( );
			if( !( editor.add_zone( { 10.0f, 20.0f, 30.0f } ) && editor.rotate_zone( added, 45.0f ) &&
			       editor.rename( added, "Ledge" ) && editor.reorder( added, -1 ) ) )
				return false;

			// the user folder doesn't exist yet: saving makes it.
			if( !( editor.save( folder.c_str( ), error ) && editor.origin( ) == set_origin_t::user &&
			       !editor.dirty( ) ) )
				return false;

			const std::string user_text = read_text( user_path( folder.c_str( ), "mp_coop_doors" ) );
			if( !( user_text == write_set( editor.set( ) ) &&
			       read_text( base_path( folder.c_str( ), "mp_coop_doors" ) ) == base_before ) )
				return false;

			// the round trip: what loads is what was edited, and the user file wins.
			trigger_set_t reloaded;
			if( !( load_for_map( folder.c_str( ), "mp_coop_doors", reloaded, error ) &&
			       write_set( reloaded ) == user_text && reloaded.m_rules.size( ) == added + 1 ) )
				return false;

			if( !( reloaded.m_rules[ added - 1 ].m_name == "Ledge" &&
			       reloaded.m_rules[ added - 1 ].m_kind == rule_kind_t::zone &&
			       near( reloaded.m_rules[ added - 1 ].m_zone.m_angle, 45.0f ) &&
			       near( reloaded.m_rules[ added - 1 ].m_zone.m_center, { 10.0f, 20.0f, 70.0f } ) ) )
				return false;

			// a set validate refuses isn't written.
			Editor empty;
			empty.begin( "sp_empty", nullptr, set_origin_t::none );
			if( !( !empty.save( folder.c_str( ), error ) && !error.empty( ) &&
			       !fs::exists( fs::u8path( user_path( folder.c_str( ), "sp_empty" ) ), error_code ) ) )
				return false;

			// test at once: the matcher reads the saved set and the next attempt splits on the new zone.
			Editor fresh;
			fresh.begin( "sp_fresh", nullptr, set_origin_t::none );
			rule_t start;
			start.m_name   = "Start";
			start.m_action = action_t::force_start;
			const_cast< trigger_set_t& >( fresh.set( ) ).m_rules.push_back( start );
			if( !( fresh.add_zone( { 500.0f, 0.0f, 0.0f } ) && fresh.save( folder.c_str( ), error ) ) )
				return false;

			trigger_set_t saved;
			recorder_t    recorder;
			Events        events;
			Matcher       matcher;
			if( !( load_for_map( folder.c_str( ), "sp_fresh", saved, error ) &&
			       matcher.install( events, recorder.listener( ) ) && matcher.set( saved, false, "cm" ) ) )
				return false;

			matcher.on_level_start( 1 );
			matcher.on_state( state_at( 2, { 500.0f, 0.0f, 10.0f }, { }, false ) );

			if( recorder.m_log != "start@1 Split 1@2 " )
				std::printf( "  matcher: %s\n", recorder.m_log.c_str( ) );

			return recorder.m_log == "start@1 Split 1@2 ";
		}

		// undo: each change is a step, a drag or a typed name one
		// step, and a save makes every step back unsaved.
		bool test_editor_undo( ) {
			TempFolder        root{ "triggers_undo" };
			const std::string folder = root.path( );
			std::string       error;
			Editor            editor;
			editor.begin( "sp_test", nullptr, set_origin_t::none );
			if( !( !editor.can_undo( ) && !editor.undo( ) && editor.undo_label( ).empty( ) ) )
				return false;

			// add, rename (two edits, one step), turn, remove.
			if( !( editor.add_zone( { 0.0f, 0.0f, 0.0f } ) && editor.add_zone( { 100.0f, 0.0f, 0.0f } ) &&
			       editor.rename( 1, "Ledg" ) && editor.rename( 1, "Ledge" ) && editor.rotate_zone( 1, rotate_step ) &&
			       editor.remove( 0 ) && editor.set( ).m_rules.size( ) == 1 &&
			       editor.undo_label( ) == "Removed Split 1" ) )
				return false;

			if( !( editor.undo( ) && editor.set( ).m_rules.size( ) == 2 &&
			       editor.set( ).m_rules[ 0 ].m_name == "Split 1" && editor.selected( ) == 1 &&
			       editor.undo_label( ) == "Turned Ledge" && editor.undo( ) &&
			       near( editor.set( ).m_rules[ 1 ].m_zone.m_angle, 0.0f ) &&
			       editor.undo_label( ) == "Renamed Split 2" && editor.undo( ) &&
			       editor.set( ).m_rules[ 1 ].m_name == "Split 2" && editor.undo_label( ) == "Added Split 2" ) )
				return false;

			// one drag is one step until sealed; the next drag is its own.
			zone_t zone = editor.set( ).m_rules[ 1 ].m_zone;

			for( int move = 1; move <= 3; ++move ) {
				zone.m_center.m_x += 10.0f;
				if( !( editor.set_zone( 1, zone ) ) )
					return false;
			}

			editor.seal( );
			zone.m_center.m_x += 10.0f;
			if( !( editor.set_zone( 1, zone ) && editor.undo( ) &&
			       near( editor.set( ).m_rules[ 1 ].m_zone.m_center.m_x, 130.0f ) && editor.undo( ) &&
			       near( editor.set( ).m_rules[ 1 ].m_zone.m_center.m_x, 100.0f ) ) )
				return false;

			// reorder and action are steps; an action already set isn't.
			if( !( editor.reorder( 1, -1 ) && editor.undo_label( ) == "Moved Split 2 up" &&
			       editor.set_action( 0, action_t::stop ) && editor.undo_label( ) == "Changed Split 2's action" &&
			       editor.set_action( 0, action_t::stop ) && editor.undo( ) &&
			       editor.set( ).m_rules[ 0 ].m_action != action_t::stop && editor.undo( ) &&
			       editor.set( ).m_rules[ 0 ].m_name == "Split 1" ) )
				return false;

			// after a save, undo goes back to something the file doesn't hold.
			if( !( editor.save( folder.c_str( ), error ) && !editor.dirty( ) && editor.can_undo( ) && editor.undo( ) &&
			       editor.dirty( ) && editor.set( ).m_rules.size( ) == 1 ) )
				return false;

			// undo keeps undo_depth steps; begin and end forget them.
			for( std::size_t step = 0; step < Editor::undo_depth + 5; ++step ) {
				if( !( editor.rotate_zone( 0, rotate_step ) ) )
					return false;

				editor.seal( );
			}

			std::size_t steps = 0;
			while( editor.undo( ) )
				++steps;

			if( !( steps == Editor::undo_depth ) )
				return false;

			editor.add_zone( { 0.0f, 0.0f, 0.0f } );
			editor.begin( "sp_test", nullptr, set_origin_t::none );
			if( editor.can_undo( ) )
				return false;

			return true;
		}

		// the Triggers page's work: listing, revert and export.
		bool test_triggers_page( ) {
			TempFolder        root{ "triggers_page" };
			const std::string folder = root.path( );
			std::error_code   error_code;
			fs::create_directories( fs::u8path( root.file( "triggers/base" ) ), error_code );
			fs::create_directories( fs::u8path( root.file( "triggers/user" ) ), error_code );

			trigger_set_t doors;
			if( !( import_fixture( "doors.cfg", doors ) ) )
				return false;

			write_file( base_path( folder.c_str( ), "mp_coop_doors" ), write_set( doors ) );
			write_file( base_path( folder.c_str( ), "sp_a1_intro1" ), write_set( doors ) );
			write_file( root.file( "triggers/base/upstream.json" ),
			            write_upstream( { "a3c5992aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", 1 } ) );
			doors.m_rules.resize( 2 );
			write_file( user_path( folder.c_str( ), "mp_coop_doors" ), write_set( doors ) );
			write_file( user_path( folder.c_str( ), "sp_mine" ), write_set( doors ) );

			const std::vector< set_entry_t > sets = list_sets( folder.c_str( ) );
			if( !( sets.size( ) == 3 && sets[ 0 ].m_map == "mp_coop_doors" && sets[ 0 ].m_user && sets[ 0 ].m_base &&
			       sets[ 1 ].m_map == "sp_a1_intro1" && !sets[ 1 ].m_user && sets[ 1 ].m_base &&
			       sets[ 2 ].m_map == "sp_mine" && sets[ 2 ].m_user && !sets[ 2 ].m_base &&
			       list_sets( root.file( "nothing" ).c_str( ) ).empty( ) ) )
				return false;

			page_row_t row;
			page_row( sets[ 0 ], "a3c5992aaaa", "mp_coop_doors", row );
			if( !( row.m_user && row.m_current && std::strcmp( row.m_title, "Doors" ) == 0 &&
			       std::strcmp( row.m_state, "Your set" ) == 0 && std::strstr( row.m_detail, "a3c5992" ) &&
			       !std::strstr( row.m_detail, "a3c5992a" ) ) )
				return false;

			page_row( sets[ 1 ], "a3c5992aaaa", "mp_coop_doors", row );
			if( !( !row.m_user && !row.m_current && std::strcmp( row.m_state, "Base set" ) == 0 ) )
				return false;

			// revert reads Delete where there is no base set to go back to.
			if( !( std::strcmp( row.m_revert, "Revert to base" ) == 0 ) )
				return false;

			page_row( sets[ 2 ], "a3c5992aaaa", "mp_coop_doors", row );
			if( !( std::strcmp( row.m_revert, "Delete" ) == 0 && std::strstr( row.m_confirm, "no base set" ) ) )
				return false;

			// export writes SAR's syntax; it imports back to the same rules.
			std::string path;
			std::string error;
			if( !( export_user_set( folder.c_str( ), "mp_coop_doors", path, error ) &&
			       path == root.file( "triggers/export/mp_coop_doors.cfg" ) ) )
				return false;

			std::vector< trigger_set_t > imported;
			const std::string            exported = read_text( path );
			if( !( import_sar( exported.data( ), exported.size( ), imported, error ) && imported.size( ) == 1 &&
			       imported[ 0 ].m_rules.size( ) == 2 &&
			       !export_user_set( folder.c_str( ), "sp_a1_intro1", path, error ) ) )
				return false;

			// revert deletes the user file only: the base set is active again.
			const std::string base_before = read_text( base_path( folder.c_str( ), "mp_coop_doors" ) );
			trigger_set_t     loaded;
			if( !( revert_to_base( folder.c_str( ), "mp_coop_doors", error ) &&
			       !fs::exists( fs::u8path( user_path( folder.c_str( ), "mp_coop_doors" ) ), error_code ) &&
			       read_text( base_path( folder.c_str( ), "mp_coop_doors" ) ) == base_before &&
			       load_for_map( folder.c_str( ), "mp_coop_doors", loaded, error ) && loaded.m_rules.size( ) == 10 &&
			       !revert_to_base( folder.c_str( ), "mp_coop_doors", error ) &&
			       !revert_to_base( folder.c_str( ), "sp_a1_intro1", error ) &&
			       fs::exists( fs::u8path( base_path( folder.c_str( ), "sp_a1_intro1" ) ), error_code ) ) )
				return false;

			// the page lists the same, with a UI that has no backend.
			Ui             ui;
			game_state_t   state{ };
			TriggersPage   page;
			page_sources_t sources{ };
			int            edits{ };
			copy_text( state.m_map, "sp_mine" );
			sources.m_ui        = &ui;
			sources.m_user_data = folder.c_str( );
			sources.m_state     = &state;
			sources.m_edit      = []( void* context ) {
                ++*static_cast< int* >( context );
                return true;
			};

			sources.m_context = &edits;
			if( !( page.install( sources ) && page.row_count( ) == 3 && page.rows( )[ 0 ].m_current &&
			       page.rows( )[ 0 ].m_user && !page.revert( 1 ) && page.export_set( 0 ) ) )
				return false;

			// the player's own sets come first, then the base sets under their heading.
			if( !( !page.rows( )[ 0 ].m_first_base && page.rows( )[ 1 ].m_first_base &&
			       std::strcmp( page.rows( )[ 1 ].m_map, "mp_coop_doors" ) == 0 && !page.rows( )[ 2 ].m_first_base ) )
				return false;

			// revert asks first; cancel takes the question back, a base set's row never asks.
			if( !( page.confirming( ) == -1 && !page.ask_revert( 1 ) && page.ask_revert( 0 ) &&
			       page.confirming( ) == 0 &&
			       fs::exists( fs::u8path( user_path( folder.c_str( ), "sp_mine" ) ), error_code ) ) )
				return false;

			page.cancel_revert( );
			if( !( page.confirming( ) == -1 && page.ask_revert( 0 ) && page.revert( 0 ) && page.row_count( ) == 2 &&
			       page.confirming( ) == -1 && page.rows( )[ 0 ].m_first_base ) )
				return false;

			// Edit works on the loaded map's row only; another row says to load it.
			copy_text( state.m_map, "mp_coop_doors" );
			page.refresh( );
			if( !( page.edit( 0 ) && edits == 1 && !page.edit( 1 ) && edits == 1 &&
			       std::strstr( page.notice( ), "load" ) && page.edit_loaded( ) && edits == 2 ) )
				return false;

			page.remove( );

			return true;
		}

		// what the trigger tools are given in the tests.
		struct tools_fixture_t {
			Config       m_config;
			Events       m_events;
			WorldDraw    m_draw;
			game_state_t m_state{ };
			run_mode_t   m_mode{ run_mode_t::run };
			int          m_reloads{ };
			int          m_view_requests{ };
			std::string  m_printed;

			// the map's entities the bridge would read, or why it can't.
			map_entities_t m_entities;
			const char*    m_entities_reason{ };

			tools_sources_t sources( const char* user_data ) {
				tools_sources_t out{ };
				out.m_events    = &m_events;
				out.m_state     = &m_state;
				out.m_user_data = user_data;
				out.m_draw      = &m_draw;
				out.m_config    = &m_config;
				out.m_mode      = []( void* context ) { return static_cast< tools_fixture_t* >( context )->m_mode; };
				out.m_set_view  = []( void* context, bool ) {
                    ++static_cast< tools_fixture_t* >( context )->m_view_requests;
                    return true;
				};

				out.m_reload       = []( void* context ) { ++static_cast< tools_fixture_t* >( context )->m_reloads; };
				out.m_map_entities = []( void* context, map_entities_t& entities, const char*& reason ) {
					const auto& fixture = *static_cast< tools_fixture_t* >( context );
					entities            = fixture.m_entities;
					reason              = fixture.m_entities_reason;

					return !reason;
				};

				out.m_context = this;
				return out;
			}

			void command( TriggerTools& tools, const char* verb, const char* value = nullptr ) {
				const char* arguments[ 3 ]{ "p2sr_trigger", verb, value };
				tools.command( value ? 3 : 2, arguments, &print, this );
			}

			static void print( void* context, const char* line ) {
				static_cast< tools_fixture_t* >( context )->m_printed += std::string{ line } + "\n";
			}
		};

		// the tools: the practice-only gate, the console, the overlay, and
		// entity inputs on a coop guest.
		bool test_trigger_tools( ) {
			TempFolder        root{ "trigger_tools" };
			const std::string folder = root.path( );

			// a WorldDraw is too big for a test's stack.
			auto         fixture = std::make_unique< tools_fixture_t >( );
			TriggerTools tools;
			bool         ok = tools.install( fixture->sources( folder.c_str( ) ) );

			// nothing is drawn or edited while both are off, even with a map loaded.
			fixture->m_events.dispatch( map_loaded_event_t{ "sp_test" } );
			ok = ok && fixture->m_draw.count( ) == 0 && !tools.drawing( );

			// run mode: the editor and the view refuse with the practice message.
			tools.set_editor_enabled( false );
			fixture->command( tools, "edit" );
			fixture->command( tools, "view", "1" );
			ok = ok && !tools.editor( ).editing( ) && fixture->m_printed.find( "edit refused" ) != std::string::npos &&
			     fixture->m_printed.find( "view refused" ) != std::string::npos && fixture->m_view_requests == 0 &&
			     !tools.drop_zone( ) && std::strstr( tools.message( ), "Practice" );

			// practice: a zone dropped at the player is drawn, with its name and handles.
			fixture->m_mode = run_mode_t::practice;
			tools.set_editor_enabled( true );
			fixture->m_state.m_player.m_position = { 1.0f, 2.0f, 3.0f };
			ok                                   = ok && tools.drop_zone( ) && tools.editor( ).editing( ) &&
			     tools.editor( ).set( ).m_rules.size( ) == 1 && fixture->m_draw.count( ) == 2 + 7 && tools.drawing( );
			fixture->command( tools, "rename", "Ledge" );
			fixture->command( tools, "action", "stop" );
			fixture->command( tools, "save" );
			trigger_set_t loaded;
			std::string   error;
			ok = ok && fixture->m_reloads == 1 && load_for_map( folder.c_str( ), "sp_test", loaded, error ) &&
			     loaded.m_rules.size( ) == 1 && loaded.m_rules[ 0 ].m_name == "Ledge" &&
			     loaded.m_rules[ 0 ].m_action == action_t::stop && !tools.editor( ).dirty( );

			// a crouch fly split is saved and loaded.
			fixture->command( tools, "crouchfly" );
			fixture->command( tools, "save" );
			ok = ok && load_for_map( folder.c_str( ), "sp_test", loaded, error ) && loaded.m_rules.size( ) == 2 &&
			     loaded.m_rules[ 1 ].m_kind == rule_kind_t::crouch_fly &&
			     loaded.m_rules[ 1 ].m_name == "Crouch fly 1" && tools.remove_selected( );

			// entity inputs are picked while they can be seen; a coop guest can't see them.
			fixture->m_events.set_available( event_t::entity_input, true );
			fixture->m_events.dispatch( entity_input_event_t{ "door", "prop_door", "Open", "", 5 } );
			ok = ok && tools.inputs( ).count( ) == 1 && tools.pick_input( 0 ) &&
			     tools.editor( ).set( ).m_rules.size( ) == 2;
			fixture->m_events.set_available( event_t::entity_input, false );
			fixture->m_state.m_coop_role = coop_role_t::guest;
			const char* reason{ };
			ok = ok && !tools.inputs_available( reason ) && std::strstr( reason, "coop guest" ) &&
			     !tools.pick_input( 0 ) && std::strstr( tools.message( ), "Zones still work" ) && tools.drop_zone( );

			// another map ends the edit; with the view off the overlay is cleared.
			fixture->m_events.dispatch( map_loaded_event_t{ "sp_other" } );
			ok = ok && !tools.editor( ).editing( ) && fixture->m_draw.count( ) == 0 && !tools.drawing( ) &&
			     tools.inputs( ).count( ) == 0;

			// the view draws the loaded map's set (box and label) and clears when off.
			tools.set_view_enabled( true );
			fixture->m_events.dispatch( map_loaded_event_t{ "sp_test" } );
			ok = ok && tools.drawing( ) && fixture->m_draw.count( ) == 2;

			// #313: the level ends (the menu, a loading screen, a restart or the next
			// map): nothing of it stays drawn, and the next load draws its own set.
			fixture->m_events.dispatch( level_end_event_t{ "sp_test", 100 } );
			ok = ok && fixture->m_draw.count( ) == 0 && !tools.drawing( );
			fixture->m_events.dispatch( map_loaded_event_t{ "sp_test" } );
			ok = ok && tools.drawing( ) && fixture->m_draw.count( ) == 2;
			fixture->m_events.dispatch( level_end_event_t{ "sp_test", 200 } );
			fixture->m_events.dispatch( map_loaded_event_t{ "sp_other" } );
			ok = ok && fixture->m_draw.count( ) == 0 && !tools.drawing( );
			fixture->m_events.dispatch( map_loaded_event_t{ "sp_test" } );
			tools.set_view_enabled( false );
			ok = ok && fixture->m_draw.count( ) == 0 && !tools.drawing( );

			// leaving practice mode while editing stops the edit.
			ok = ok && tools.drop_zone( ) && tools.editor( ).editing( );
			tools.set_editor_enabled( false );
			ok = ok && !tools.editor( ).editing( ) && fixture->m_draw.count( ) == 0 &&
			     std::strstr( tools.message( ), "unsaved trigger edits were dropped" );

			// #641: the mode switched to Run and back, twice, with both on: cleared
			// each time, through a restart too, then the current set only.
			for( int time = 0; time < 2; ++time ) {
				tools.set_editor_enabled( true );
				tools.set_view_enabled( true );
				ok = ok && tools.drawing( ) && fixture->m_draw.count( ) == 2 && tools.drop_zone( ) &&
				     fixture->m_draw.count( ) == 2 + 2 + 7;
				tools.set_editor_enabled( false );
				tools.set_view_enabled( false );
				ok = ok && !tools.editor( ).editing( ) && !tools.drawing( ) && fixture->m_draw.count( ) == 0;
				fixture->m_events.dispatch( level_end_event_t{ "sp_test", 300 } );
				fixture->m_events.dispatch( map_loaded_event_t{ "sp_test" } );
				fixture->m_events.dispatch( level_start_event_t{ "sp_test", 1 } );
				ok = ok && !tools.drawing( ) && fixture->m_draw.count( ) == 0;
			}

			if( !ok )
				std::printf( "%s  message: %s\n", fixture->m_printed.c_str( ), tools.message( ) );

			tools.remove( );
			return ok && !tools.installed( );
		}

		// one entity of a map, with its outputs (target, input) after the others'.
		void add_entity( map_entities_t& entities, const char* class_name, const char* name, bool bounds,
		                 std::initializer_list< std::pair< const char*, const char* > > outputs = { } ) {
			map_entity_t entity{ };
			std::snprintf( entity.m_class_name, sizeof( entity.m_class_name ), "%s", class_name );
			std::snprintf( entity.m_target_name, sizeof( entity.m_target_name ), "%s", name );
			entity.m_bounds       = bounds;
			entity.m_center       = { static_cast< float >( entities.m_entities.size( ) ) * 100.0f, 0.0f, 64.0f };
			entity.m_size         = { 64.0f, 64.0f, 128.0f };
			entity.m_first_output = static_cast< std::uint32_t >( entities.m_outputs.size( ) );

			for( const auto& [ target, input ] : outputs ) {
				map_output_t output{ };
				std::snprintf( output.m_target, sizeof( output.m_target ), "%s", target );
				std::snprintf( output.m_input, sizeof( output.m_input ), "%s", input );
				entities.m_outputs.push_back( output );
			}

			entity.m_output_count = static_cast< std::uint32_t >( outputs.size( ) );
			entities.m_entities.push_back( entity );
		}

		rule_t entity_rule( const char* name, const char* target, const char* class_name, const char* input ) {
			rule_t rule;
			rule.m_name        = name;
			rule.m_kind        = rule_kind_t::entity;
			rule.m_target_name = target;
			rule.m_class_name  = class_name;
			rule.m_input_name  = input;

			return rule;
		}

		// a map for the picking tests: a door opened by a trigger, by a button
		// through a relay and by a far trigger through two relays; a catapult;
		// a lift found by a wildcard; and triggers no rule is tied to.
		map_entities_t test_map( ) {
			map_entities_t entities;
			add_entity( entities, "prop_testchamber_door", "door_0", true );  // 0
			add_entity( entities, "trigger_once", "tr_open", true,
			            { { "DOOR_0", "open" }, { "lift_tp", "Enable" } } );                       // 1
			add_entity( entities, "trigger_once", "tr_close", true, { { "door_0", "Close" } } );   // 2
			add_entity( entities, "logic_relay", "relay", false, { { "door_0", "Open" } } );       // 3
			add_entity( entities, "func_button", "button", true, { { "relay", "Trigger" } } );     // 4
			add_entity( entities, "logic_relay", "relay2", false, { { "relay", "Trigger" } } );    // 5
			add_entity( entities, "trigger_multiple", "far", true, { { "relay2", "Trigger" } } );  // 6
			add_entity( entities, "trigger_catapult", "cat", true );                               // 7
			add_entity( entities, "trigger_teleport", "lift_tp", true );                           // 8
			add_entity( entities, "trigger_once", "lift_on", true, { { "lift_tp", "Enable" } } );  // 9
			add_entity( entities, "trigger_hurt", "pit", true );                                   // 10
			add_entity( entities, "trigger_once", "no_box", false );                               // 11

			return entities;
		}

		// #429: which of the map's entities the trigger view draws.
		bool test_map_triggers( ) {
			if( !( target_matches( "door_*", "DOOR_1" ) && target_matches( "door_1", "door*" ) &&
			       !target_matches( "door", "door_1" ) && !target_matches( "name*", "na" ) &&
			       !target_matches( "door", "" ) && !target_matches( "", "door" ) ) )
				return false;

			trigger_set_t set;
			set.m_maps = { "sp_test" };
			rule_t zone;
			zone.m_name = "Ledge";
			zone.m_kind = rule_kind_t::zone;
			zone.m_zone = { { 0.0f, 0.0f, 0.0f }, { 10.0f, 10.0f, 10.0f }, 0.0f };
			set.m_rules = { zone, entity_rule( "Door", "door_0", "", "Open" ),
			                entity_rule( "Fling", "", "trigger_catapult", "" ),
			                entity_rule( "Lift", "lift_*", "", "Enable" ) };

			const map_entities_t      entities = test_map( );
			std::vector< map_pick_t > picks;
			const auto picked_as = [ & ]( const std::vector< std::pair< std::size_t, std::int32_t > >& expected ) {
				bool same = picks.size( ) == expected.size( );
				for( std::size_t index = 0; same && index < expected.size( ); ++index )
					same = picks[ index ].m_entity == expected[ index ].first &&
					       picks[ index ].m_rule == expected[ index ].second;

				if( !same ) {
					for( const map_pick_t& pick : picks )
						std::printf( "  pick %zu for %d\n", pick.m_entity, pick.m_rule );
				}

				return same;
			};

			// the door itself; the trigger that opens it (any case), not the one
			// that closes it; the button and the far trigger through the relays;
			// the catapult by class; the lift by wildcard and its trigger; each
			// entity once, for the first rule it is tied to.
			pick_map_triggers( set, entities, false, picks );
			if( !( picked_as( { { 0, 1 }, { 1, 1 }, { 4, 1 }, { 6, 1 }, { 7, 2 }, { 8, 3 }, { 9, 3 } } ) ) )
				return false;

			// every map trigger: the other trigger_* entities with a box, after them.
			pick_map_triggers( set, entities, true, picks );
			if( !( picked_as( { { 0, 1 },
			                    { 1, 1 },
			                    { 4, 1 },
			                    { 6, 1 },
			                    { 7, 2 },
			                    { 8, 3 },
			                    { 9, 3 },
			                    { 2, -1 },
			                    { 10, -1 } } ) ) )
				return false;

			// a box for each and a label for each tied one.
			auto draw = std::make_unique< WorldDraw >( );
			draw_map_triggers( *draw, set, entities, picks, 1 );
			if( !( draw->count( ) == 9 + 7 ) )
				return false;

			// a relay chain longer than the hops is not followed to its end.
			map_entities_t chain;
			add_entity( chain, "prop_testchamber_door", "door_0", false );
			add_entity( chain, "logic_relay", "r1", false, { { "door_0", "Open" } } );
			add_entity( chain, "logic_relay", "r2", false, { { "r1", "Trigger" } } );
			add_entity( chain, "logic_relay", "r3", false, { { "r2", "Trigger" } } );
			add_entity( chain, "trigger_once", "too_far", true, { { "r3", "Trigger" } } );
			pick_map_triggers( set, chain, false, picks );
			if( !( picks.empty( ) ) )
				return false;

			// #654: a named entity, or one an output names, is in the level.
			return !missing_from_map( set.m_rules[ 1 ], chain ) && missing_from_map( set.m_rules[ 2 ], chain ) &&
			       missing_from_map( set.m_rules[ 3 ], chain ) && !missing_from_map( zone, chain ) &&
			       !missing_from_map( entity_rule( "Relay", "r2", "", "Trigger" ), chain ) &&
			       !missing_from_map( set.m_rules[ 3 ], entities );
		}

		// #429: the tools read the map's entities once the level starts and draw
		// the ones the set is tied to; every map trigger follows its setting;
		// without the entities only the zones are drawn and the state says why.
		bool test_trigger_tools_map( ) {
			TempFolder        root{ "trigger_tools_map" };
			const std::string folder = root.path( );
			std::error_code   error_code;
			fs::create_directories( fs::u8path( root.file( "triggers/user" ) ), error_code );
			trigger_set_t set;
			set.m_name  = "Doors";
			set.m_maps  = { "sp_test" };
			set.m_rules = { entity_rule( "Door", "door_0", "", "Open" ) };
			write_file( user_path( folder.c_str( ), "sp_test" ), write_set( set ) );

			auto         fixture = std::make_unique< tools_fixture_t >( );
			TriggerTools tools;
			bool         ok     = tools.install( fixture->sources( folder.c_str( ) ) );
			fixture->m_mode     = run_mode_t::practice;
			fixture->m_entities = test_map( );
			tools.set_view_enabled( true );

			// the map loads: nothing is read until the level starts.
			fixture->m_events.dispatch( map_loaded_event_t{ "sp_test" } );
			ok = ok && fixture->m_draw.count( ) == 0;
			fixture->m_events.dispatch( level_start_event_t{ "sp_test", 1 } );
			ok = ok && tools.map_picks( ).size( ) == 4 && fixture->m_draw.count( ) == 4 + 4;

			// every map trigger, from its setting.
			const setting_id_t every = fixture->m_config.find( every_trigger_setting );
			ok                       = ok && every != invalid_setting && fixture->m_config.set_toggle( every, true ) &&
			     tools.map_picks( ).size( ) == 4 + 5 && fixture->m_draw.count( ) == 4 + 4 + 5;
			fixture->command( tools, "every", "0" );
			ok = ok && !fixture->m_config.toggle( every ) && fixture->m_draw.count( ) == 4 + 4;

			// the level ends: the entities are forgotten.
			fixture->m_events.dispatch( level_end_event_t{ "sp_test", 100 } );
			ok = ok && fixture->m_draw.count( ) == 0 && tools.map_entities( ).m_entities.empty( );

			// the entities can't be read: no map triggers, and the state says why.
			fixture->m_entities_reason = "no map runs on the server";
			fixture->m_events.dispatch( map_loaded_event_t{ "sp_test" } );
			fixture->m_events.dispatch( level_start_event_t{ "sp_test", 1 } );
			fixture->command( tools, "state" );
			ok = ok && tools.map_picks( ).empty( ) && fixture->m_printed.find( "not read" ) != std::string::npos &&
			     fixture->m_printed.find( "no map runs on the server" ) != std::string::npos;

			// the level started before the server's first frame: they are read
			// once it ran, and then nothing listens to the frames any more.
			ok                         = ok && fixture->m_events.listener_count( event_t::frame ) == 1;
			fixture->m_entities_reason = nullptr;
			fixture->m_events.dispatch( frame_event_t{ 1, 0.01f, &fixture->m_state } );
			ok                                = ok && tools.map_picks( ).empty( );
			fixture->m_state.m_server_visible = true;
			fixture->m_events.dispatch( frame_event_t{ 2, 0.01f, &fixture->m_state } );

			ok = ok && tools.map_picks( ).size( ) == 4 && fixture->m_events.listener_count( event_t::frame ) == 0;
			if( !ok )
				std::printf( "%s", fixture->m_printed.c_str( ) );

			// #654: the door removes itself. reopened, the editor still lists its
			// rule and only its trigger's box is gone from the world; removing the
			// rule leaves nothing of it.
			tools.set_view_enabled( false );
			tools.set_editor_enabled( true );
			fixture->m_entities = { };
			add_entity( fixture->m_entities, "trigger_once", "other", true );
			ok = ok && !tools.edit( ) && tools.editor( ).editing( ) && tools.map_picks( ).empty( ) &&
			     tools.editor( ).set( ).m_rules.size( ) == 1 && fixture->m_draw.count( ) == 0;
			fixture->m_printed.clear( );
			fixture->command( tools, "list" );
			ok = ok && fixture->m_printed.find( "Door (entity, Split), not in this level" ) != std::string::npos;
			fixture->m_entities = test_map( );
			tools.edit( );

			ok = ok && tools.map_picks( ).size( ) == 4 && tools.remove_selected( ) && tools.map_picks( ).empty( ) &&
			     tools.editor( ).selected( ) == -1 && fixture->m_draw.count( ) == 0;
			if( !ok )
				std::printf( "%s", fixture->m_printed.c_str( ) );

			tools.set_editor_enabled( false );
			tools.remove( );

			return ok && !tools.installed( );
		}

		// #660: a click in the world selects the rule whose zone, map trigger or
		// label is there; the selected zone's handles come first.
		bool test_trigger_tools_click( ) {
			TempFolder        root{ "trigger_tools_click" };
			const std::string folder  = root.path( );
			auto              fixture = std::make_unique< tools_fixture_t >( );
			tools_sources_t   sources = fixture->sources( folder.c_str( ) );
			sources.m_view            = []( void*, view_matrix_t& matrix, float& width, float& height ) {
                matrix = camera( );
                width  = 1000.0f;
                height = 1000.0f;

                return true;
			};

			std::error_code error_code;
			fs::create_directories( fs::u8path( root.file( "triggers/user" ) ), error_code );
			trigger_set_t set;
			set.m_name          = "Click";
			set.m_maps          = { "sp_test" };
			const auto add_zone = [ & ]( const char* name, const zone_t& zone ) {
				rule_t rule;
				rule.m_name = name;
				rule.m_kind = rule_kind_t::zone;
				rule.m_zone = zone;
				set.m_rules.push_back( rule );
			};

			// the camera is at 10, 20, 30 and looks along +x.
			add_zone( "Room", { { 10.0f, 20.0f, 30.0f }, { 900.0f, 900.0f, 900.0f }, 0.0f } );
			add_zone( "Far", { { 310.0f, 20.0f, 30.0f }, { 40.0f, 120.0f, 120.0f }, 0.0f } );
			add_zone( "Near", { { 210.0f, 20.0f, 30.0f }, { 40.0f, 60.0f, 60.0f }, 0.0f } );
			set.m_rules.push_back( entity_rule( "Door", "door", "", "Open" ) );
			write_file( user_path( folder.c_str( ), "sp_test" ), write_set( set ) );

			add_entity( fixture->m_entities, "trigger_once", "door", true );
			add_entity( fixture->m_entities, "trigger_multiple", "music", true, { { "song", "PlaySound" } } );
			fixture->m_entities.m_entities[ 0 ].m_center = { 210.0f, 100.0f, 30.0f };
			fixture->m_entities.m_entities[ 1 ].m_center = { 210.0f, -60.0f, 30.0f };

			TriggerTools tools;
			if( !( tools.install( sources ) ) )
				return false;

			fixture->m_mode = run_mode_t::practice;
			tools.set_editor_enabled( true );
			fixture->m_events.dispatch( map_loaded_event_t{ "sp_test" } );
			fixture->command( tools, "every", "1" );
			tools.edit( );
			const auto click = [ & ]( const vector_t& at, float down = 0.0f ) {
				float x{ }, y{ };
				world_to_screen( camera( ), at, 1000.0f, 1000.0f, x, y );
				tools.press( x, y + down );
				tools.release( );

				return tools.editor( ).selected( );
			};

			// the nearer of two boxes, not the room around them; then the far one's
			// body past the near one, and the door's trigger.
			const vector_t near_body{ 190.0f, 35.0f, 15.0f }, far_body{ 290.0f, 70.0f, 5.0f };
			if( !( click( near_body ) == 2 && click( far_body ) == 1 && click( { 210.0f, 100.0f, 30.0f } ) == 3 ) )
				return false;

			// a map trigger without a rule selects nothing and says what it is.
			if( !( click( { 210.0f, -60.0f, 30.0f } ) == -1 &&
			       std::strstr( tools.selected_detail( ), "trigger_multiple" ) &&
			       std::strstr( tools.selected_detail( ), "song PlaySound" ) ) )
				return false;

			// a label over the boxes behind it.
			if( !( click( { 210.0f, 20.0f, 60.0f }, -19.0f ) == 2 ) )
				return false;

			// the selected zone's handle drags it, though another box is in front of it.
			click( far_body );
			float x{ }, y{ };
			world_to_screen( camera( ), handle_point( set.m_rules[ 1 ].m_zone, handle_t::centre ), 1000.0f, 1000.0f, x,
			                 y );
			tools.press( x, y );
			if( !( tools.editor( ).selected( ) == 1 ) )
				return false;

			tools.release( );

			// without the room around everything, empty world selects nothing.
			tools.press( 1.0f, 1.0f );
			if( !( tools.editor( ).selected( ) == 0 && tools.remove_selected( ) ) )
				return false;

			tools.press( 1.0f, 1.0f );
			if( !( tools.editor( ).selected( ) == -1 && !tools.remove_selected( ) ) )
				return false;

			tools.remove( );

			return true;
		}

		// #313: the route the HUD lists: the set's split rules in order,
		// without starts and stops; none without a set that applies; every
		// change of the set counted.
		bool test_matcher_route( ) {
			trigger_set_t set;
			set.m_name           = "Route";
			set.m_maps           = { "sp_test" };
			set.m_default_action = action_t::split;
			const auto rule      = [ & ]( const char* name, action_t action ) {
                rule_t added;
                added.m_name   = name;
                added.m_kind   = rule_kind_t::zone;
                added.m_action = action;
                added.m_zone   = { { 0.0f, 0.0f, 0.0f }, { 10.0f, 10.0f, 10.0f }, 0.0f };
                set.m_rules.push_back( added );
			};

			rule( "Begin", action_t::start );
			rule( "Entry", action_t::inherit );
			rule( "Button", action_t::split );
			rule( "End", action_t::stop );

			Matcher             matcher;
			const char*         names[ 8 ]{ };
			const std::uint32_t empty = matcher.revision( );
			const bool          none  = matcher.split_names( names, 8 ) == 0;
			const bool          route = matcher.set( set, false, "cm" ) && matcher.revision( ) != empty &&
			                   matcher.split_names( names, 8 ) == 2 && std::strcmp( names[ 0 ], "Entry" ) == 0 &&
			                   std::strcmp( names[ 1 ], "Button" ) == 0 && matcher.split_names( names, 1 ) == 1;

			const std::uint32_t loaded = matcher.revision( );
			set.m_conditions.m_coop    = 1;
			const bool skipped         = matcher.set( set, false, "cm" ) && !matcher.active( ) &&
			                     matcher.split_names( names, 8 ) == 0 && matcher.revision( ) != loaded;

			return none && route && skipped;
		}

		// ---- sharing ------------------------------------------------------------

		// what the share tests put on the clipboard, in place of the player's.
		std::string g_clipboard;

		bool fake_copy( const char* text ) {
			g_clipboard = text ? text : "";
			return true;
		}

		bool fake_paste( std::string& text ) {
			text = g_clipboard;
			return !text.empty( );
		}

		// a set with a rule of each shape the format writes, for map.
		trigger_set_t shared_set( const char* name, const char* map ) {
			trigger_set_t set;
			set.m_name                    = name;
			set.m_maps                    = { map, std::string{ map } + "_alias" };
			set.m_conditions.m_coop       = 0;
			set.m_conditions.m_categories = { "cm" };
			set.m_source.m_upstream       = "p2sr/portal2-mtriggers";
			set.m_source.m_commit         = std::string( 40, 'a' );
			set.m_source.m_file           = "portal2/sp/test.cfg";
			const auto rule = []( const char* name, rule_kind_t kind, action_t action = action_t::inherit ) {
				rule_t made;
				made.m_name   = name;
				made.m_kind   = kind;
				made.m_action = action;

				return made;
			};

			rule_t start         = rule( "Start", rule_kind_t::load, action_t::force_start );
			rule_t ledge         = rule( "Ledge \"top\"", rule_kind_t::zone );
			ledge.m_zone         = { { 10.5f, -20.25f, 64.0f }, { 64.0f, 32.0f, 80.0f }, 15.0f };
			ledge.m_player       = 1;
			ledge.m_cycle_start  = 2;
			ledge.m_cycle_every  = 4;
			rule_t portal        = rule( "Portal", rule_kind_t::portal );
			portal.m_zone        = { { 0.0f, 0.0f, 0.0f }, { 128.0f, 1.0f, 128.0f }, 0.0f };
			portal.m_portal      = 1;
			portal.m_after       = "Ledge \"top\"";
			rule_t door          = rule( "Door", rule_kind_t::entity );
			door.m_target_name   = "exit_door*";
			door.m_input_name    = "Open";
			door.m_parameter     = "0.5";
			door.m_has_parameter = true;
			rule_t end           = rule( "End", rule_kind_t::end, action_t::stop );
			set.m_rules          = { start, ledge, portal, door, end };

			return set;
		}

		// a trigger set's round trip through a share code gives back the
		// same set, every field included; a set written by a newer client,
		// in its code or in its own version, is refused and never read.
		bool test_trigger_share_round_trip( ) {
			const trigger_set_t set  = shared_set( "Doors", "sp_test" );
			const std::string   code = share::encode( share::kind_t::trigger_set, format_version, write_set( set ) );
			std::string         payload, error;
			share::kind_t       kind{ };
			std::int32_t        version{ };
			trigger_set_t       read;
			const bool          round = code.rfind( "p2sr.triggers.1.", 0 ) == 0 &&
			                   share::decode( code, share::kind_t::trigger_set, format_version, payload, kind,
			                                  version ) == share::decode_t::ok &&
			                   read_set( payload.data( ), payload.size( ), read, error ) &&
			                   write_set( read ) == write_set( set ) && read.m_rules.size( ) == 5 &&
			                   read.m_rules[ 1 ].m_name == "Ledge \"top\"" && read.m_rules[ 2 ].m_portal == 1 &&
			                   read.m_rules[ 3 ].m_parameter == "0.5";

			// newer: by the code's version, or by the set's own.
			std::string newer_payload = write_set( set );
			newer_payload.replace( newer_payload.find( "\"version\": 1" ), 12, "\"version\": 2" );
			const std::string inner = share::encode( share::kind_t::trigger_set, format_version, newer_payload );

			const bool newer =
			    share::decode( share::encode( share::kind_t::trigger_set, format_version + 1, write_set( set ) ),
			                   share::kind_t::trigger_set, format_version, payload, kind,
			                   version ) == share::decode_t::newer &&
			    share::decode( inner, share::kind_t::trigger_set, format_version, payload, kind, version ) ==
			        share::decode_t::ok &&
			    !read_set( payload.data( ), payload.size( ), read, error ) &&
			    error.find( "newer client" ) != std::string::npos;
			if( !( round && newer ) )
				std::printf( "round=%d newer=%d error=%s\n", round, newer, error.c_str( ) );

			return round && newer;
		}

		// the trigger editor's Share panel: export copies the edited set's
		// code under its name; import previews a set for the loaded map in
		// the editor at once, Close puts back the set edited, and Import
		// saves it as the player's own file, which the matcher then uses like
		// any set the player made, in Run mode too. A set for another map, a
		// broken one or a newer one is refused and changes nothing, and in
		// Run mode the editor, the panel's import with it, is off.
		bool test_trigger_tools_share( ) {
			TempFolder        root{ "trigger_share" };
			const std::string folder  = root.path( );
			auto              fixture = std::make_unique< tools_fixture_t >( );
			Ui                ui;
			tools_sources_t   sources = fixture->sources( folder.c_str( ) );
			sources.m_ui              = &ui;
			TriggerTools tools;
			bool         ok = tools.install( sources );

			share::SharePanel& panel = tools.share_panel( );
			panel.set_clipboard( fake_copy, fake_paste );
			fixture->m_mode = run_mode_t::practice;
			tools.set_editor_enabled( true );
			fixture->m_events.dispatch( map_loaded_event_t{ "sp_test" } );
			fixture->m_state.m_player.m_position = { 1.0f, 2.0f, 3.0f };
			ok = ok && tools.drop_zone( ) && tools.editor( ).set( ).m_rules.size( ) == 1;

			// #661: the fired inputs fill their own panel's rows only while it is open.
			fixture->m_events.set_available( event_t::entity_input, true );
			fixture->m_events.dispatch( entity_input_event_t{ "door", "prop_door", "Open", "", 5 } );
			ok = ok && tools.inputs( ).count( ) == 1 && tools.input_rows( ) == 0;
			tools.show_inputs( true );
			ok = ok && tools.input_rows( ) == 1;

			// export: named after the set (a new set is named after its map).
			g_clipboard.clear( );
			ok = ok && panel.act( "toggle" ) && panel.mode( ) == share::panel_mode_t::exporting &&
			     std::strcmp( panel.name( ), "sp_test" ) == 0;
			panel.set_name( "My route" );
			ok = ok && panel.act( "copy" ) && g_clipboard.rfind( "p2sr.triggers.1.", 0 ) == 0;
			std::string   payload, error;
			share::kind_t kind{ };
			std::int32_t  version{ };
			trigger_set_t exported;
			ok = ok &&
			     share::decode( g_clipboard, share::kind_t::trigger_set, format_version, payload, kind, version ) ==
			         share::decode_t::ok &&
			     read_set( payload.data( ), payload.size( ), exported, error ) && exported.m_name == "My route" &&
			     exported.m_rules.size( ) == 1 && tools.editor( ).set( ).m_name == "sp_test";
			const bool exported_ok = ok;

			// import a set for another map, then a broken one: refused, nothing changes.
			panel.act( "import" );
			g_clipboard = share::encode( share::kind_t::trigger_set, format_version,
			                             write_set( shared_set( "Elsewhere", "sp_other" ) ) );
			ok = ok && !panel.act( "paste" ) && std::strstr( panel.note( ), "not sp_test" ) && !panel.ready( ) &&
			     tools.editor( ).set( ).m_rules.size( ) == 1;
			g_clipboard = share::encode( share::kind_t::trigger_set, format_version,
			                             "{ \"version\": 1, \"name\": \"x\" }" );
			ok          = ok && !panel.act( "paste" ) && std::strstr( panel.note( ), "can't be read" ) &&
			     tools.editor( ).set( ).m_rules.size( ) == 1;
			g_clipboard           = share::encode( share::kind_t::hud_layout, 1, "Name\ntimer 1 top_left 0 0\n" );
			ok                    = ok && !panel.act( "paste" ) && std::strstr( panel.note( ), "not a trigger set" );
			const bool refused_ok = ok;

			// a set for this map: previewed at once in the editor, Close puts the edit back.
			g_clipboard = share::encode( share::kind_t::trigger_set, format_version,
			                             write_set( shared_set( "Doors", "sp_test_alias" ) ) );
			ok          = ok && !panel.act( "paste" ) && std::strstr( panel.note( ), "not sp_test" );
			g_clipboard = share::encode( share::kind_t::trigger_set, format_version,
			                             write_set( shared_set( "Doors", "sp_test" ) ) );
			ok          = ok && panel.act( "paste" ) && panel.ready( ) && std::strcmp( panel.name( ), "Doors" ) == 0 &&
			     tools.editor( ).set( ).m_rules.size( ) == 5 && tools.editor( ).dirty( ) &&
			     std::strstr( panel.summary( ), "5 rules for sp_test" );
			panel.act( "close" );
			ok = ok && tools.editor( ).set( ).m_rules.size( ) == 1 && tools.editor( ).set( ).m_name == "sp_test" &&
			     !panel.showing( );
			const bool preview_ok = ok;

			// Import saves it under the name given as the player's own set.
			panel.act( "import" );
			ok = ok && panel.act( "paste" );
			panel.set_name( "Doors, imported" );
			const int     reloads = fixture->m_reloads;
			trigger_set_t loaded;
			ok = ok && panel.act( "keep" ) && !panel.showing( ) && fixture->m_reloads == reloads + 1 &&
			     !tools.editor( ).dirty( ) && load_for_map( folder.c_str( ), "sp_test", loaded, error ) &&
			     loaded.m_name == "Doors, imported" && loaded.m_rules.size( ) == 5 &&
			     fs::exists( fs::u8path( user_path( folder.c_str( ), "sp_test" ) ) ) &&
			     !fs::exists( fs::u8path( base_path( folder.c_str( ), "sp_test" ) ) );
			const bool kept_ok = ok;

			// the matcher reads it as the player's own set, the same in Run mode.
			Matcher     matcher;
			const char* names[ 8 ]{ };
			ok = ok && matcher.load_map( folder.c_str( ), "sp_test", false, "cm" ) && matcher.active( ) &&
			     matcher.split_names( names, 8 ) == 3;
			const bool match_ok = ok;

			// Run mode turns the editor off: an import being previewed is
			// dropped with the edit, and nothing more can be imported.
			panel.act( "import" );
			g_clipboard     = share::encode( share::kind_t::trigger_set, format_version,
			                                 write_set( shared_set( "Later", "sp_test" ) ) );
			ok              = ok && panel.act( "paste" ) && panel.ready( );
			fixture->m_mode = run_mode_t::run;
			tools.set_editor_enabled( false );
			trigger_set_t after;
			ok = ok && !panel.showing( ) && !tools.editor( ).editing( ) &&
			     load_for_map( folder.c_str( ), "sp_test", after, error ) && after.m_name == "Doors, imported";
			panel.act( "import" );
			ok                = ok && !panel.act( "paste" ) && !panel.ready( ) && !tools.editor( ).editing( );
			const bool run_ok = ok;

			if( !ok )
				std::printf( "exported=%d refused=%d preview=%d kept=%d match=%d run=%d note=%s message=%s\n",
				             exported_ok, refused_ok, preview_ok, kept_ok, match_ok, run_ok, panel.note( ),
				             tools.message( ) );

			g_clipboard.clear( );
			tools.remove( );

			return ok;
		}

		// the tools' undo, Stop editing's prompt and the panel's place,
		// and the world labels it dims.
		bool test_trigger_tools_stop( ) {
			TempFolder        root{ "trigger_tools_stop" };
			const std::string folder  = root.path( );
			auto              fixture = std::make_unique< tools_fixture_t >( );
			fixture->m_mode           = run_mode_t::practice;
			TriggerTools tools;
			if( !( tools.install( fixture->sources( folder.c_str( ) ) ) ) )
				return false;

			tools.set_editor_enabled( true );
			fixture->m_events.dispatch( map_loaded_event_t{ "sp_test" } );

			// nothing unsaved: Stop editing stops at once. (edit( ) starts the
			// edit; with no UI there is no panel to open.)
			tools.edit( );
			if( !( tools.editor( ).editing( ) && tools.request_stop( ) && !tools.editor( ).editing( ) &&
			       !tools.stop_prompt( ) ) )
				return false;

			// a removed zone comes back with undo.
			if( !( tools.drop_zone( ) && tools.drop_zone( ) && tools.remove_selected( ) &&
			       std::strstr( tools.message( ), "Removed Split 2" ) && tools.undo( ) &&
			       tools.editor( ).set( ).m_rules.size( ) == 2 &&
			       std::strstr( tools.message( ), "Undone: removed Split 2" ) ) )
				return false;

			if( !( tools.undo( ) && tools.undo( ) && !tools.undo( ) && tools.editor( ).set( ).m_rules.empty( ) &&
			       tools.drop_zone( ) ) )
				return false;

			// unsaved: it asks; Cancel keeps editing, Discard stops, dropping the zone.
			if( !( !tools.request_stop( ) && tools.stop_prompt( ) && tools.editor( ).editing( ) ) )
				return false;

			tools.answer_stop( stop_answer_t::cancel );
			if( !( !tools.stop_prompt( ) && tools.editor( ).editing( ) && tools.editor( ).dirty( ) &&
			       !tools.request_stop( ) ) )
				return false;

			tools.answer_stop( stop_answer_t::discard );
			std::error_code error_code;
			if( !( !tools.editor( ).editing( ) &&
			       !fs::exists( fs::u8path( user_path( folder.c_str( ), "sp_test" ) ), error_code ) ) )
				return false;

			// Save stops after writing the user's file.
			if( !( tools.drop_zone( ) && !tools.request_stop( ) ) )
				return false;

			tools.answer_stop( stop_answer_t::save );
			if( !( !tools.editor( ).editing( ) &&
			       fs::exists( fs::u8path( user_path( folder.c_str( ), "sp_test" ) ), error_code ) &&
			       fixture->m_reloads == 1 ) )
				return false;

			// the panel's place and fold are kept for the session.
			tools.set_panel_left( true );
			tools.set_collapsed( true );
			if( !( tools.panel_left( ) && tools.collapsed( ) ) )
				return false;

			tools.set_panel_left( false );
			tools.set_collapsed( false );
			if( !( !tools.panel_left( ) && !tools.collapsed( ) ) )
				return false;

			tools.remove( );

			return true;
		}

		constexpr test_t tests[]{
		    { "triggers names and numbers", test_names_and_numbers },
		    { "triggers zones and names", test_zones_and_names },
		    { "triggers fixtures", test_fixtures },
		    { "triggers format errors", test_format_errors },
		    { "triggers matcher doors", test_matcher_doors },
		    { "triggers matcher progress", test_matcher_progress },
		    { "triggers matcher rules", test_matcher_rules },
		    { "triggers matcher route", test_matcher_route },
		    { "triggers loading", test_loading },
		    { "triggers load map", test_load_map },
		    { "triggers update setting", test_base_updates_setting },
		    { "triggers base shipped", test_base_shipped },
		    { "triggers base install", test_base_install },
		    { "triggers base unwritable", test_base_unwritable },
		    { "triggers base update", test_base_update },
		    { "triggers base update failures", test_base_update_failures },
		    { "triggers base update worker", test_base_update_worker },
		    { "triggers base update live", test_base_update_live },
		    { "triggers full set", test_full_set },
		    { "triggers editor zones", test_editor_zones },
		    { "triggers editor rules", test_editor_rules },
		    { "triggers editor save", test_editor_save },
		    { "triggers editor undo", test_editor_undo },
		    { "triggers tools stop", test_trigger_tools_stop },
		    { "triggers page", test_triggers_page },
		    { "triggers tools", test_trigger_tools },
		    { "triggers map triggers", test_map_triggers },
		    { "triggers tools map triggers", test_trigger_tools_map },
		    { "triggers tools click", test_trigger_tools_click },
		    { "triggers replay splits", test_replay_splits },
		    { "triggers share round trip", test_trigger_share_round_trip },
		    { "triggers tools share", test_trigger_tools_share },
		};
	}

	// triggers tests go here, in this file only.
	test_table_t triggers_tests( ) noexcept {
		return make_table( tests );
	}
}
