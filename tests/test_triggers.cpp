#include "bridge/engine_bridge.h"
#include "fake_game/test_client.h"
#include "hud/share_code.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "timer_test_support.h"
#include "trigger_test_support.h"
#include "triggers/triggers.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace p2sr::tests {
	namespace {
		bool test_names_and_numbers( ) {
			rule_kind_t kind{ };
			action_t    action{ };
			if( !( parse_kind( "fly", kind, true ) && kind == rule_kind_t::crouch_fly && !parse_kind( "fly", kind ) &&
			       parse_kind( "crouch_fly", kind ) && parse_action( "force_start", action ) &&
			       action == action_t::force_start && !parse_action( "jump", action ) &&
			       kind_name( rule_kind_t::count ) == nullptr ) )
				return false;

			return format_decimal( 0.031f ) == "0.031" && format_decimal( -10272.05f ) == "-10272.05" &&
			       format_decimal( 65536.0f ) == "65536" && format_decimal( 0.0f ) == "0" &&
			       format_decimal( 127.99f ) == "127.99" && format_decimal( 1e10f ) == "10000000000" &&
			       format_decimal( -0.5f ) == "-0.5";
		}

		bool test_zones_and_names( ) {
			// a long thin box along x, then turned 90 degrees: along y.
			zone_t zone{ { 100.0f, 200.0f, 0.0f }, { 100.0f, 20.0f, 20.0f }, 0.0f };
			if( !( in_zone( zone, { 140.0f, 205.0f, 5.0f } ) && !in_zone( zone, { 100.0f, 240.0f, 0.0f } ) &&
			       !in_zone( zone, { 150.0f, 200.0f, 0.0f } ) && !in_zone( zone, { 100.0f, 200.0f, 10.0f } ) ) )
				return false;

			zone.m_angle = 90.0f;
			if( !( in_zone( zone, { 100.0f, 240.0f, 0.0f } ) && !in_zone( zone, { 140.0f, 200.0f, 0.0f } ) ) )
				return false;

			zone.m_angle = 45.0f;
			if( !( in_zone( zone, { 130.0f, 230.0f, 0.0f } ) && !in_zone( zone, { 130.0f, 170.0f, 0.0f } ) ) )
				return false;

			return name_matches( "door", "door" ) && !name_matches( "door", "door2" ) &&
			       name_matches( "door*", "door_left" ) && name_matches( "*", "anything" ) &&
			       !name_matches( "door*", "dor" ) && name_matches( "", nullptr );
		}

		bool test_fixtures( ) {
			// the four SAR cfgs import.
			trigger_set_t doors, tram, factory, hop;

			if( !import_fixture( "doors.cfg", doors ) || !import_fixture( "tramride.cfg", tram ) ||
			    !import_fixture( "factory.cfg", factory ) || !import_fixture( "funnel-hop.cfg", hop ) )
				return false;

			// what they hold.
			const rule_t& portal = doors.m_rules[ 3 ];

			if( !( doors.m_name == "Doors" && doors.m_maps == std::vector< std::string >{ "mp_coop_doors" } &&
			       doors.m_default_action == action_t::split && doors.m_rules.size( ) == 10 &&
			       doors.m_rules[ 0 ].m_kind == rule_kind_t::load &&
			       doors.m_rules[ 0 ].m_action == action_t::force_start && doors.m_rules[ 1 ].m_player == 0 &&
			       portal.m_kind == rule_kind_t::portal && portal.m_zone.m_center.m_x == -10272.05f &&
			       doors.m_rules[ 5 ].m_target_name == "team_door-team_proxy" &&
			       doors.m_rules[ 5 ].m_input_name == "OnProxyRelay1" &&
			       doors.m_rules[ 5 ].m_action == action_t::inherit &&
			       doors.m_conditions.m_categories == std::vector< std::string >{ "cm" } && tram.m_maps.size( ) == 2 &&
			       factory.m_rules[ 7 ].m_has_parameter && factory.m_rules[ 7 ].m_parameter == "Open" &&
			       hop.m_rules[ 3 ].m_kind == rule_kind_t::crouch_fly && hop.m_rules[ 3 ].m_player == 0 ) )
				return false;

			// and they survive an export.
			for( const char* name : { "doors.cfg", "tramride.cfg", "factory.cfg", "funnel-hop.cfg" } ) {
				if( !round_trips( read_text( trigger_fixture( name ) ), name ) )
					return false;
			}

			return true;
		}

		// the text is no set, and the reason says what is expected.
		bool read_fails( const char* text, const char* expected ) {
			trigger_set_t set;
			std::string   error;

			return !read_set( text, std::strlen( text ), set, error ) && error.find( expected ) != std::string::npos;
		}

		bool test_format_errors( ) {
			std::string   error;
			trigger_set_t set;

			// broken JSON sets, and a good one.
			const char* newer =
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

			// broken SAR cfgs.
			std::vector< trigger_set_t > sets;

			const char* unknown_option = "sar_speedrun_cc_start \"x\" map=m action=split\nsar_speedrun_cc_rule \"a\" "
			                             "zone center=0,0,0 size=1,1,1 angle=0 colour=red\nsar_speedrun_cc_finish\n";
			const char* other_map      = "sar_speedrun_cc_start \"x\" map=m action=split\nsar_speedrun_cc_rule \"a\" load "
			                             "map=n\nsar_speedrun_cc_finish\n";
			const char* unfinished =
			    "sar_speedrun_cc_start \"x\" map=m action=split\nsar_speedrun_cc_rule \"a\" load\n";

			// each is refused with its reason.
			return read_fails( newer, "newer" ) && read_fails( kind, "teleport" ) && read_fails( no_input, "input" ) &&
			       read_fails( twice, "twice" ) && read_fails( after, "doesn't exist" ) &&
			       read_fails( flat_zone, "size" ) && read_fails( "{", "JSON" ) &&
			       read_set( good, std::strlen( good ), set, error ) && set.m_rules[ 0 ].m_cycle_every == 4 &&
			       !import_sar( unknown_option, std::strlen( unknown_option ), sets, error ) &&
			       error.find( "line 2" ) != std::string::npos &&
			       !import_sar( other_map, std::strlen( other_map ), sets, error ) &&
			       !import_sar( unfinished, std::strlen( unfinished ), sets, error ) &&
			       !import_sar( "exec foo", 8, sets, error ) && error.find( "unknown command" ) != std::string::npos;
		}

		// the run through the set: a wrong input and a portal outside its zone give nothing.
		bool plays_doors( Events& events, const recorder_t& recorder ) {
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

			return true;
		}

		// a coop set stays off in single player and outside cm; clear and remove stop listening.
		bool keeps_to_conditions( Events& events, Matcher& matcher, trigger_set_t& doors ) {
			doors.m_conditions.m_coop = 1;
			if( !( matcher.set( doors, false, "cm" ) && !matcher.active( ) &&
			       events.listener_count( event_t::entity_input ) == 0 ) )
				return false;

			if( !( matcher.set( doors, true, "fullgame" ) && !matcher.active( ) ) )
				return false;

			if( !( matcher.set( doors, true, "cm" ) && events.listener_count( event_t::entity_input ) == 1 ) )
				return false;

			// cleared and removed, it listens to nothing.
			matcher.clear( );
			if( !( events.listener_count( event_t::entity_input ) == 0 ) )
				return false;

			matcher.remove( );

			if( events.listener_count( event_t::frame ) != 0 )
				return false;

			return true;
		}

		// the same set with the splits going into the CM timer.
		bool splits_the_cm_timer( trigger_set_t& doors ) {
			TestClient    client;
			Events&       timed = client.events( );
			timer::Timer& timer = client.get< timer::Timer >( );
			Matcher       to_timer;
			doors.m_conditions.m_coop = -1;

			if( !start_timer( client ) || !to_timer.install( timed, timer_listener( timer ) ) ||
			    !to_timer.set( doors, true, "cm" ) )
				return false;

			// one input, one split, timed from the start.
			timed.dispatch( level_start_event_t{ "mp_coop_doors", 100 } );
			timed.dispatch( cm_timer_start_event_t{ 100 } );
			timed.dispatch(
			    entity_input_event_t{ "team_door-team_proxy", "logic_coop_manager", "OnProxyRelay1", "", 250 } );

			return timer.split_count( ) == 1 &&
			       std::strcmp( timer.splits( )[ 0 ].m_split.m_name, "End Trigger Blue" ) == 0 &&
			       timer.splits( )[ 0 ].m_split.m_ticks == 150;
		}

		// the Doors set driven through Events, the way the engine bridge will.
		bool test_matcher_doors( ) {
			trigger_set_t doors;

			if( !import_fixture( "doors.cfg", doors ) )
				return false;

			// the Doors set in a matcher that writes down what it reports.
			Events     events;
			recorder_t recorder;
			Matcher    matcher;

			// entity inputs are listened to only while an active set has an
			// input rule.
			if( !matcher.install( events, recorder.listener( ) ) ||
			    events.listener_count( event_t::entity_input ) != 0 || !matcher.set( doors, true, "cm" ) ||
			    !matcher.active( ) || events.listener_count( event_t::entity_input ) != 1 )
				return false;

			return plays_doors( events, recorder ) && keeps_to_conditions( events, matcher, doors ) &&
			       splits_the_cm_timer( doors );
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

			// save, fire the rule, restore, fire it again.
			events.dispatch( level_start_event_t{ "mp_coop_doors", 100 } );
			Matcher::progress_t saved{ };
			matcher.save_progress( saved );
			events.dispatch(
			    entity_input_event_t{ "team_door-team_proxy", "logic_coop_manager", "OnProxyRelay1", "", 200 } );
			events.dispatch(
			    entity_input_event_t{ "team_door-team_proxy", "logic_coop_manager", "OnProxyRelay1", "", 201 } );
			if( !( matcher.restore_progress( saved ) ) )
				return false;

			events.dispatch(
			    entity_input_event_t{ "team_door-team_proxy", "logic_coop_manager", "OnProxyRelay1", "", 210 } );

			const std::string expected = "start@100 End Trigger Blue@200 End Trigger Blue@210 ";
			if( recorder.m_log != expected ) {
				std::printf( "  got: %s\n", recorder.m_log.c_str( ) );
				return false;
			}

			// progress saved before the set was loaded again is refused.
			return matcher.set( doors, true, "cm" ) && !matcher.restore_progress( saved );
		}

		// a load start, First's and Second's zones along x (Second after First) and a flags stop.
		trigger_set_t replay_set( ) {
			trigger_set_t set;
			set.m_name           = "Test";
			set.m_maps           = { "sp_test" };
			set.m_default_action = action_t::split;
			add_rule( set, "Start", rule_kind_t::load, action_t::start );
			add_rule( set, "First", rule_kind_t::zone ).m_zone = {
			    { 100.0f, 0.0f, 0.0f }, { 20.0f, 20.0f, 20.0f }, 0.0f };
			rule_t& second = add_rule( set, "Second", rule_kind_t::zone );
			second.m_zone  = { { 200.0f, 0.0f, 0.0f }, { 20.0f, 20.0f, 20.0f }, 0.0f };
			second.m_after = "First";
			add_rule( set, "Finish", rule_kind_t::flags, action_t::stop );

			return set;
		}

		// the player stands in second's box first (too early: it waits for First), then
		// walks along x through first's box and second's.
		std::vector< replay_point_t > replay_walk( ) {
			std::vector< replay_point_t > points;

			for( std::int32_t tick = 50; tick <= 300; ++tick ) {
				const float x = tick < 80 ? 200.0f : static_cast< float >( tick - 80 );
				points.push_back( { tick, { x, 0.0f, 0.0f } } );
			}

			return points;
		}

		// an entity or flags split can't be seen in positions, and without a start rule nothing runs.
		bool replay_refuses( const trigger_set_t& set, const std::vector< replay_point_t >& points ) {
			split_t splits[ 4 ]{ };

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

			if( !( replay_splits( entity, "cm", { points.data( ), points.size( ) }, splits, 4 ) == 0 &&
			       replay_splits( flags, "cm", { points.data( ), points.size( ) }, splits, 4 ) == 0 &&
			       replay_splits( unstarted, "cm", { points.data( ), points.size( ) }, splits, 4 ) == 0 &&
			       replay_splits( set, "cm", { }, splits, 4 ) == 0 ) )
				return false;

			return true;
		}

		// a recorded run's split times from its positions: zone splits
		// count from the load start, stop-only flags and end rules are
		// skipped, and a set that needs any other event gives none.
		bool test_replay_splits( ) {
			const trigger_set_t                 set    = replay_set( );
			const std::vector< replay_point_t > points = replay_walk( );

			// x = tick - 80 enters (90, 110) at tick 171 and (190, 210) at 271.
			split_t           splits[ 4 ]{ };
			const std::size_t count = replay_splits( set, "cm", { points.data( ), points.size( ) }, splits, 4 );
			if( !( count == 2 && std::strcmp( splits[ 0 ].m_name, "First" ) == 0 && splits[ 0 ].m_ticks == 121 &&
			       std::strcmp( splits[ 1 ].m_name, "Second" ) == 0 && splits[ 1 ].m_ticks == 221 ) )
				return false;

			if( !( replay_splits( set, "cm", { points.data( ), points.size( ) }, splits, 1 ) == 1 &&
			       splits[ 0 ].m_ticks == 121 ) )
				return false;

			return replay_refuses( set, points );
		}

		// every kind of rule once: a forced and a plain start, after, cycle, a jump, a crouch fly, pause and
		// resume, a turned zone, a class name and a wildcard.
		trigger_set_t hand_set( ) {
			trigger_set_t set;
			set.m_name           = "Test";
			set.m_maps           = { "sp_test" };
			set.m_default_action = action_t::split;

			// one rule of each kind.
			add_rule( set, "Begin", rule_kind_t::entity, action_t::start ).m_class_name = "logic_auto";
			set.m_rules.back( ).m_input_name                                            = "OnMapSpawn";

			rule_t& door        = add_rule( set, "Door", rule_kind_t::entity );
			door.m_target_name  = "door_*";
			door.m_input_name   = "Open";
			rule_t& after       = add_rule( set, "After Door", rule_kind_t::zone );
			after.m_zone        = { { 0.0f, 0.0f, 0.0f }, { 200.0f, 20.0f, 100.0f }, 90.0f };
			after.m_after       = "Door";
			rule_t& jump        = add_rule( set, "Jump", rule_kind_t::jump );
			jump.m_zone         = { { 500.0f, 0.0f, 0.0f }, { 100.0f, 100.0f, 100.0f }, 0.0f };
			rule_t& cycle       = add_rule( set, "Cycle", rule_kind_t::flags );
			cycle.m_cycle_every = 4;

			add_rule( set, "Fly", rule_kind_t::crouch_fly ).m_player             = 1;
			add_rule( set, "Hold", rule_kind_t::portal, action_t::pause ).m_zone = {
			    { 0.0f, 0.0f, 0.0f }, { 10.0f, 10.0f, 10.0f }, 0.0f };
			set.m_rules.back( ).m_portal = 1;
			add_rule( set, "Go", rule_kind_t::end, action_t::resume );
			add_rule( set, "Restart", rule_kind_t::load, action_t::force_start );

			return set;
		}

		// each rule fires once, when it should.
		bool reports_rules( Matcher& matcher, Events& events, const recorder_t& recorder ) {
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
			standing.m_player.m_buttons = sdk::IN_JUMP;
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

			return true;
		}

		// a set with too many rules is refused.
		bool refuses_too_many( Matcher& matcher, const trigger_set_t& set ) {
			trigger_set_t big = set;
			while( big.m_rules.size( ) <= Matcher::max_rules ) {
				rule_t extra = big.m_rules.back( );
				extra.m_name = "extra " + std::to_string( big.m_rules.size( ) );
				big.m_rules.push_back( extra );
			}

			return !matcher.set( big, false, "cm" ) && !matcher.active( );
		}

		// the rest by hand: start versus force_start, after, cycle, jump,
		// crouch fly, pause and resume, rotated zones, class names, wildcards.
		bool test_matcher_rules( ) {
			const trigger_set_t set = hand_set( );

			recorder_t recorder;
			Events     events;
			Matcher    matcher;

			if( !matcher.install( events, recorder.listener( ) ) || !matcher.set( set, false, "cm" ) )
				return false;

			return reports_rules( matcher, events, recorder ) && refuses_too_many( matcher, set );
		}

		// a place to stand in and to jump from for each robot, both the same.
		trigger_set_t robot_set( ) {
			trigger_set_t set;
			set.m_name           = "Robots";
			set.m_maps           = { "mp_coop_test" };
			set.m_default_action = action_t::split;
			add_rule( set, "Start", rule_kind_t::load, action_t::force_start );

			const zone_t place{ { 0.0f, 0.0f, 0.0f }, { 100.0f, 100.0f, 100.0f }, 0.0f };
			add_rule( set, "Blue In", rule_kind_t::zone ).m_player     = 0;
			set.m_rules.back( ).m_zone                                 = place;
			add_rule( set, "Orange In", rule_kind_t::zone ).m_player   = 1;
			set.m_rules.back( ).m_zone                                 = place;
			add_rule( set, "Blue Jump", rule_kind_t::jump ).m_player   = 0;
			set.m_rules.back( ).m_zone                                 = place;
			add_rule( set, "Orange Jump", rule_kind_t::jump ).m_player = 1;
			set.m_rules.back( ).m_zone                                 = place;

			return set;
		}

		// that robot walks into the place and jumps on the next tick; the state names the player and the partner.
		void walk_in( Events& events, robot_t controlled, robot_t walker, std::int32_t tick ) {
			game_state_t    state = state_at( tick, { 900.0f, 0.0f, 0.0f }, { 900.0f, 0.0f, 0.0f } );
			player_state_t& seen  = walker == controlled ? state.m_player : state.m_partner;
			seen.m_position       = { 0.0f, 0.0f, 0.0f };
			seen.m_grounded       = true;
			events.dispatch( frame_event_t{ 0, 0.0f, &state } );

			state.m_tick   = tick + 1;
			seen.m_buttons = sdk::IN_JUMP;
			events.dispatch( frame_event_t{ 0, 0.0f, &state } );
		}

		// orange goes, then blue, with the player on one robot and then maybe on the other.
		bool robots_split( robot_t first, robot_t second ) {
			TestClient client;
			Events&    events     = client.events( );
			robot_t&   controlled = client.game( ).m_robot;
			controlled            = first;

			recorder_t recorder;
			Matcher    matcher;
			if( !matcher.install( events, recorder.listener( ), &client.client( ).game( ) ) ||
			    !matcher.set( robot_set( ), true, "cm" ) )
				return false;

			events.dispatch( level_start_event_t{ "mp_coop_test", 0 } );
			walk_in( events, controlled, robot_t::orange, 10 );

			controlled = second;
			walk_in( events, controlled, robot_t::blue, 20 );

			const bool split = recorder.m_log == "start@0 Orange In@10 Orange Jump@11 Blue In@20 Blue Jump@21 ";
			if( !split )
				std::printf( "  got: %s\n", recorder.m_log.c_str( ) );

			return split;
		}

		// a rule for one robot is that robot's, whoever plays it.
		bool test_matcher_robots( ) {
			const bool live = robots_split( robot_t::blue, robot_t::blue ) &&
			                  robots_split( robot_t::orange, robot_t::orange ) &&
			                  robots_split( robot_t::blue, robot_t::orange ) &&
			                  robots_split( robot_t::orange, robot_t::blue );

			// a recorded run is one robot's.
			trigger_set_t set = robot_set( );
			set.m_rules.resize( 3 );  // the jumps go: positions don't show them

			const replay_point_t points[]{ { 0, { 900.0f, 0.0f, 0.0f } }, { 5, { 0.0f, 0.0f, 0.0f } } };
			split_t              splits[ 4 ]{ };
			const std::size_t    count = replay_splits( set, "cm", { points, 2 }, splits, 4, robot_t::orange );

			return live && count == 1 && std::strcmp( splits[ 0 ].m_name, "Orange In" ) == 0 && splits[ 0 ].m_ticks == 5;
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

			// a base set of the doors.
			trigger_set_t doors;
			if( !( import_fixture( "doors.cfg", doors ) ) )
				return false;

			write_file( base_path( folder.c_str( ), "mp_coop_doors" ), write_set( doors ) );

			// loaded where it applies, where it doesn't, and with no set.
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

			// a broken user file, then no map.
			write_file( user_path( folder.c_str( ), "mp_coop_doors" ), "{ broken" );
			if( !( !matcher.load_map( folder.c_str( ), "mp_coop_doors", true, "cm" ) && !matcher.active( ) &&
			       std::strstr( matcher.status( ), "user" ) ) )
				return false;

			if( !( matcher.load_map( folder.c_str( ), nullptr, true, "cm" ) && !matcher.active( ) &&
			       matcher.status( )[ 0 ] == '\0' ) )
				return false;

			return true;
		}

		// a demo tells whose set matches, and an edited one from the one before.
		bool test_set_identity( ) {
			TempFolder        root{ "triggers_identity" };
			const std::string folder = root.path( );
			const char* const map    = "mp_coop_doors";
			std::error_code   error_code;
			fs::create_directories( fs::u8path( root.file( "triggers/base" ) ), error_code );
			fs::create_directories( fs::u8path( root.file( "triggers/user" ) ), error_code );

			trigger_set_t doors;
			if( !import_fixture( "doors.cfg", doors ) )
				return false;

			// the base set, twice the same.
			write_file( base_path( folder.c_str( ), map ), write_set( doors ) );

			Matcher           matcher;
			const bool        base   = matcher.load_map( folder.c_str( ), map, true, "cm" );
			const std::string first  = matcher.digest( );
			const bool        named  = base && matcher.origin( ) == std::string{ "base" } && first.size( ) == 16;
			const bool        again  = matcher.load_map( folder.c_str( ), map, true, "cm" );
			const bool        steady = again && first == matcher.digest( );

			// the player's own: one rule goes, and the name stays.
			doors.m_rules.pop_back( );
			write_file( user_path( folder.c_str( ), map ), write_set( doors ) );

			const bool own    = matcher.load_map( folder.c_str( ), map, true, "cm" );
			const bool edited = own && matcher.origin( ) == std::string{ "user" } && first != matcher.digest( );

			// where it doesn't apply it is none.
			const bool elsewhere = matcher.load_map( folder.c_str( ), map, false, "fullgame" );
			const bool none      = elsewhere && !matcher.origin( )[ 0 ] && !matcher.digest( )[ 0 ];

			return named && steady && edited && none;
		}

		// a split's zone rule with the given action.
		void add_zone_split( trigger_set_t& set, const char* name, action_t action ) {
			add_rule( set, name, rule_kind_t::zone, action ).m_zone = {
			    { 0.0f, 0.0f, 0.0f }, { 10.0f, 10.0f, 10.0f }, 0.0f };
		}

		// the route the HUD lists: the set's split rules in order,
		// without starts and stops; none without a set that applies; every
		// change of the set counted.
		bool test_matcher_route( ) {
			trigger_set_t set;
			set.m_name           = "Route";
			set.m_maps           = { "sp_test" };
			set.m_default_action = action_t::split;

			// a start, two splits and a stop.
			add_zone_split( set, "Begin", action_t::start );
			add_zone_split( set, "Entry", action_t::inherit );
			add_zone_split( set, "Button", action_t::split );
			add_zone_split( set, "End", action_t::stop );

			// no set, no route; then the two splits.
			Matcher             matcher;
			const char*         names[ 8 ]{ };
			const std::uint32_t empty = matcher.revision( );
			if( !( matcher.split_names( names, 8 ) == 0 ) )
				return false;

			if( !( matcher.set( set, false, "cm" ) && matcher.revision( ) != empty &&
			       matcher.split_names( names, 8 ) == 2 && std::strcmp( names[ 0 ], "Entry" ) == 0 &&
			       std::strcmp( names[ 1 ], "Button" ) == 0 && matcher.split_names( names, 1 ) == 1 ) )
				return false;

			// a set that doesn't apply has none.
			const std::uint32_t loaded = matcher.revision( );
			set.m_conditions.m_coop    = 1;
			if( !( matcher.set( set, false, "cm" ) && !matcher.active( ) && matcher.split_names( names, 8 ) == 0 &&
			       matcher.revision( ) != loaded ) )
				return false;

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
		    { "triggers matcher robots", test_matcher_robots },
		    { "triggers matcher route", test_matcher_route },
		    { "triggers loading", test_loading },
		    { "triggers load map", test_load_map },
		    { "triggers set identity", test_set_identity },
		    { "triggers replay splits", test_replay_splits },
		};
	}

	const add_tests_t add{ tests };
}
