#include "bridge/engine_bridge.h"
#include "config.h"
#include "fake_game/test_client.h"
#include "game_display.h"
#include "hud/share_code.h"
#include "hud/share_panel.h"
#include "private_member.h"
#include "run/timer.h"
#include "test_support.h"
#include "tests.h"
#include "trigger_test_support.h"
#include "triggers/split_triggers.h"
#include "triggers/trigger_editor.h"
#include "triggers/trigger_tools.h"
#include "triggers/triggers.h"
#include "world/world_draw.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <initializer_list>
#include <memory>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace p2sr::tests {
	namespace {
		// what the editor's panel shows, and what the editor keeps to itself.
		char ( TriggerTools::*g_message )[ 256 ]{ };
		char ( TriggerTools::*g_detail )[ 128 ]{ };  // of the selected rule, or the map trigger clicked
		bool TriggerTools::* g_stop_prompt{ };
		bool TriggerTools::* g_panel_left{ };
		bool TriggerTools::* g_collapsed{ };
		InputLog TriggerTools::* g_inputs{ };
		std::size_t TriggerTools::* g_input_rows{ };
		std::vector< map_pick_t > TriggerTools::* g_picks{ };
		map_entities_t TriggerTools::* g_entities{ };
		share::SharePanel TriggerTools::* g_share{ };
	}

	template struct private_member_t< g_message, &TriggerTools::m_message >;
	template struct private_member_t< g_detail, &TriggerTools::m_zone_text >;
	template struct private_member_t< g_stop_prompt, &TriggerTools::m_stop_prompt >;
	template struct private_member_t< g_panel_left, &TriggerTools::m_panel_left >;
	template struct private_member_t< g_collapsed, &TriggerTools::m_collapsed >;
	template struct private_member_t< g_inputs, &TriggerTools::m_inputs >;
	template struct private_member_t< g_input_rows, &TriggerTools::m_input_count >;
	template struct private_member_t< g_picks, &TriggerTools::m_picks >;
	template struct private_member_t< g_entities, &TriggerTools::m_entities >;
	template struct private_member_t< g_share, &TriggerTools::m_share >;

	namespace {
		// the trigger tools in a client that draws, with a folder of its own. it starts in Run mode, on no map.
		struct tools_fixture_t {
			TempFolder    m_root;
			TestClient    m_client;
			FakeGame&     m_game{ m_client.game( ) };
			Events&       m_events{ m_client.events( ) };
			TriggerTools& m_tools{ m_client.get< TriggerTools >( ) };
			WorldDraw&    m_draw{ m_client.client( ).game( ).world_draw( ) };
			std::string   m_printed;

			explicit tools_fixture_t( const char* name ) : m_root{ name } {
				m_client.set_user_data( m_root.path( ) );
			}

			// with the splits, which read a saved set again.
			bool start( ) {
				return m_client.start< GameDisplay, timer::Timer, SplitTriggers, TriggerTools, TriggerView >( );
			}

			// the matcher of those splits.
			Matcher& matcher( ) const {
				return m_client.get< SplitTriggers >( ).matcher( );
			}

			void mode( run_mode_t mode ) {
				m_client.client( ).apply_mode( mode );
			}

			// the view's row.
			bool view( bool on ) {
				return m_client.client( ).set_feature( TriggerView::which( ), on ? 1 : 0 );
			}

			void load( const char* map ) {
				m_game.enter( map );
				m_events.dispatch( map_loaded_event_t{ map } );
			}

			void command( const char* verb, const char* value = nullptr ) {
				const char* arguments[ 3 ]{ "p2sr_trigger", verb, value };
				m_tools.command( value ? 3 : 2, arguments, &print, this );
			}

			static void print( void* context, const char* line ) {
				static_cast< tools_fixture_t* >( context )->m_printed += std::string{ line } + "\n";
			}
		};

		// run mode: the editor and the view refuse with the practice message.
		bool refuses_in_run_mode( tools_fixture_t& fixture, TriggerTools& tools ) {
			fixture.command( "edit" );
			fixture.command( "view", "1" );
			if( !( !tools.editor( ).editing( ) && fixture.m_printed.find( "edit refused" ) != std::string::npos &&
			       fixture.m_printed.find( "view refused" ) != std::string::npos &&
			       fixture.m_client.client( ).feature( TriggerView::which( ) ) == 0 &&
			       !tools.drop_zone( ) && std::strstr( tools.*g_message, "Practice" ) ) )
				return false;

			return true;
		}

		// practice: a zone dropped at the player is drawn, then saved, a crouch fly split too.
		bool drops_and_saves( tools_fixture_t& fixture, TriggerTools& tools ) {
			const char* const folder = fixture.m_root.path( );
			fixture.mode( run_mode_t::practice );
			fixture.m_game.m_state.m_player.m_position = { 1.0f, 2.0f, 3.0f };
			if( !( tools.drop_zone( ) && tools.editor( ).editing( ) && tools.editor( ).set( ).m_rules.size( ) == 1 &&
			       fixture.m_draw.count( ) == 2 + 7 && tools.drawing( ) ) )
				return false;

			fixture.command( "rename", "Ledge" );
			fixture.command( "action", "stop" );
			fixture.command( "save" );
			trigger_set_t loaded;
			std::string   error;
			if( !( fixture.matcher( ).active( ) && load_for_map( folder, "sp_test", loaded, error ) &&
			       loaded.m_rules.size( ) == 1 && loaded.m_rules[ 0 ].m_name == "Ledge" &&
			       loaded.m_rules[ 0 ].m_action == action_t::stop && !tools.editor( ).dirty( ) ) )
				return false;

			// a crouch fly split is saved and loaded.
			fixture.command( "crouchfly" );
			fixture.command( "save" );
			if( !( load_for_map( folder, "sp_test", loaded, error ) && loaded.m_rules.size( ) == 2 &&
			       loaded.m_rules[ 1 ].m_kind == rule_kind_t::crouch_fly &&
			       loaded.m_rules[ 1 ].m_name == "Crouch fly 1" && tools.remove_selected( ) ) )
				return false;

			return true;
		}

		// entity inputs are picked while they can be seen; a coop guest can't see them.
		bool picks_inputs( tools_fixture_t& fixture, TriggerTools& tools ) {
			fixture.m_events.set_available( event_t::entity_input, true );
			fixture.m_events.dispatch( entity_input_event_t{ "door", "prop_door", "Open", "", 5 } );
			if( !( ( tools.*g_inputs ).count( ) == 1 && tools.pick_input( 0 ) &&
			       tools.editor( ).set( ).m_rules.size( ) == 2 ) )
				return false;

			// a coop guest sees no inputs, and zones still work.
			fixture.m_events.set_available( event_t::entity_input, false );
			fixture.m_game.m_state.m_coop_role = coop_role_t::guest;
			const char* reason{ };
			if( !( !tools.inputs_available( reason ) && std::strstr( reason, "coop guest" ) && !tools.pick_input( 0 ) &&
			       std::strstr( tools.*g_message, "Zones still work" ) && tools.drop_zone( ) ) )
				return false;

			return true;
		}

		// another map ends the edit; the view draws the loaded map's set and clears when off.
		bool follows_map( tools_fixture_t& fixture, TriggerTools& tools ) {
			fixture.load( "sp_other" );
			if( !( !tools.editor( ).editing( ) && fixture.m_draw.count( ) == 0 && !tools.drawing( ) &&
			       ( tools.*g_inputs ).count( ) == 0 ) )
				return false;

			// the view draws the loaded map's set (box and label) and clears when off.
			fixture.view( true );
			fixture.load( "sp_test" );
			if( !( tools.drawing( ) && fixture.m_draw.count( ) == 2 ) )
				return false;

			// the level ends (the menu, a loading screen, a restart or the next
			// map): nothing of it stays drawn, and the next load draws its own set.
			fixture.m_events.dispatch( level_end_event_t{ "sp_test", 100 } );
			if( !( fixture.m_draw.count( ) == 0 && !tools.drawing( ) ) )
				return false;

			fixture.load( "sp_test" );
			if( !( tools.drawing( ) && fixture.m_draw.count( ) == 2 ) )
				return false;

			fixture.m_events.dispatch( level_end_event_t{ "sp_test", 200 } );
			fixture.load( "sp_other" );
			if( !( fixture.m_draw.count( ) == 0 && !tools.drawing( ) ) )
				return false;

			fixture.load( "sp_test" );
			fixture.view( false );
			if( !( fixture.m_draw.count( ) == 0 && !tools.drawing( ) ) )
				return false;

			return true;
		}

		// leaving practice stops the edit; switched to Run and back twice, only the current set is drawn.
		bool clears_on_run_mode( tools_fixture_t& fixture, TriggerTools& tools ) {
			if( !( tools.drop_zone( ) && tools.editor( ).editing( ) ) )
				return false;

			fixture.mode( run_mode_t::run );
			if( !( !tools.editor( ).editing( ) && fixture.m_draw.count( ) == 0 &&
			       std::strstr( tools.*g_message, "unsaved trigger edits were dropped" ) ) )
				return false;

			// the mode switched to Run and back, twice, with both on: cleared
			// each time, through a restart too, then the current set only.
			for( int time = 0; time < 2; ++time ) {
				fixture.mode( run_mode_t::practice );
				fixture.view( true );
				if( !( tools.drawing( ) && fixture.m_draw.count( ) == 2 && tools.drop_zone( ) &&
				       fixture.m_draw.count( ) == 2 + 2 + 7 ) )
					return false;

				fixture.mode( run_mode_t::run );
				if( !( !tools.editor( ).editing( ) && !tools.drawing( ) && fixture.m_draw.count( ) == 0 ) )
					return false;

				fixture.m_events.dispatch( level_end_event_t{ "sp_test", 300 } );
				fixture.load( "sp_test" );
				fixture.m_events.dispatch( level_start_event_t{ "sp_test", 1 } );
				if( !( !tools.drawing( ) && fixture.m_draw.count( ) == 0 ) )
					return false;
			}

			return true;
		}

		// the tools: the practice-only gate, the console, the overlay, and
		// entity inputs on a coop guest.
		bool test_trigger_tools( ) {
			tools_fixture_t fixture{ "trigger_tools" };
			TriggerTools&   tools = fixture.m_tools;
			if( !fixture.start( ) )
				return false;

			// nothing is drawn or edited while both are off, even with a map loaded.
			fixture.load( "sp_test" );
			if( !( fixture.m_draw.count( ) == 0 && !tools.drawing( ) ) )
				return false;

			if( !( refuses_in_run_mode( fixture, tools ) && drops_and_saves( fixture, tools ) &&
			       picks_inputs( fixture, tools ) && follows_map( fixture, tools ) &&
			       clears_on_run_mode( fixture, tools ) ) )
				return false;

			// taken out while it edits, nothing of it stays.
			fixture.mode( run_mode_t::practice );
			if( !( tools.drop_zone( ) && tools.drawing( ) ) )
				return false;

			fixture.m_client.stop( );
			return !tools.works( ) && !tools.editor( ).editing( ) && fixture.m_draw.count( ) == 0;
		}

		// without a picture to draw on the console command still edits; there is no panel and nothing is drawn.
		bool test_trigger_tools_undrawn( ) {
			tools_fixture_t fixture{ "trigger_tools_undrawn" };
			TriggerTools&   tools = fixture.m_tools;
			if( !fixture.m_client.start< TriggerTools >( ) )
				return false;

			fixture.mode( run_mode_t::practice );
			fixture.load( "sp_test" );
			fixture.command( "edit" );

			return fixture.m_printed.find( "edit done" ) != std::string::npos && !tools.open( ) && tools.drop_zone( ) &&
			       !tools.drawing( ) && fixture.m_draw.count( ) == 0;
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

		// the picks are these entities for these rules, in order; prints them when not.
		bool picked_as( const std::vector< map_pick_t >&                             picks,
		                const std::vector< std::pair< std::size_t, std::int32_t > >& expected ) {
			bool same = picks.size( ) == expected.size( );

			for( std::size_t index = 0; same && index < expected.size( ); ++index )
				same = picks[ index ].m_entity == expected[ index ].first &&
				       picks[ index ].m_rule == expected[ index ].second;

			if( !same ) {
				for( const map_pick_t& pick : picks )
					std::printf( "  pick %zu for %d\n", pick.m_entity, pick.m_rule );
			}

			return same;
		}

		// which of the map's entities the trigger view draws.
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
			// the door, its openers (through the relays too, not the closer), the catapult by class, and the lift
			// by wildcard with its trigger; each entity once, for the first rule it is tied to.
			pick_map_triggers( set, entities, false, picks );
			if( !( picked_as( picks, { { 0, 1 }, { 1, 1 }, { 4, 1 }, { 6, 1 }, { 7, 2 }, { 8, 3 }, { 9, 3 } } ) ) )
				return false;

			// every map trigger: the other trigger_* entities with a box, after them.
			pick_map_triggers( set, entities, true, picks );
			if( !( picked_as( picks, { { 0, 1 },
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

			// a named entity, or one an output names, is in the level.
			return !missing_from_map( set.m_rules[ 1 ], chain ) && missing_from_map( set.m_rules[ 2 ], chain ) &&
			       missing_from_map( set.m_rules[ 3 ], chain ) && !missing_from_map( zone, chain ) &&
			       !missing_from_map( entity_rule( "Relay", "r2", "", "Trigger" ), chain ) &&
			       !missing_from_map( set.m_rules[ 3 ], entities );
		}

		// the entities are read once the level starts; every map trigger follows its setting.
		bool reads_at_level_start( tools_fixture_t& fixture, TriggerTools& tools ) {
			fixture.load( "sp_test" );
			if( !( fixture.m_draw.count( ) == 0 ) )
				return false;

			fixture.m_events.dispatch( level_start_event_t{ "sp_test", 1 } );
			if( !( ( tools.*g_picks ).size( ) == 4 && fixture.m_draw.count( ) == 4 + 4 ) )
				return false;

			// every map trigger, from its setting.
			Config&            config = fixture.m_client.config( );
			const setting_id_t every  = config.find( every_trigger_setting );
			if( !( every != invalid_setting && config.set_toggle( every, true ) &&
			       ( tools.*g_picks ).size( ) == 4 + 5 && fixture.m_draw.count( ) == 4 + 4 + 5 ) )
				return false;

			fixture.command( "every", "0" );
			if( !( !config.toggle( every ) && fixture.m_draw.count( ) == 4 + 4 ) )
				return false;

			// the level ends: the entities are forgotten.
			fixture.m_events.dispatch( level_end_event_t{ "sp_test", 100 } );
			if( !( fixture.m_draw.count( ) == 0 && ( tools.*g_entities ).m_entities.empty( ) ) )
				return false;

			return true;
		}

		// without the entities the state says why; before the server's first frame they are read
		// once it ran.
		bool waits_for_server( tools_fixture_t& fixture, TriggerTools& tools ) {
			fixture.m_game.m_map_entities.reset( );

			const std::size_t frames = fixture.m_events.listener_count( event_t::frame );
			fixture.load( "sp_test" );
			fixture.m_events.dispatch( level_start_event_t{ "sp_test", 1 } );
			fixture.command( "state" );
			if( !( ( tools.*g_picks ).empty( ) && fixture.m_printed.find( "not read" ) != std::string::npos &&
			       fixture.m_printed.find( "no map runs on the server" ) != std::string::npos ) )
				return false;

			// the level started before the server's first frame: they are read
			// once it ran, and then nothing listens to the frames any more.
			if( !( fixture.m_events.listener_count( event_t::frame ) == frames + 1 ) )
				return false;

			fixture.m_game.m_map_entities = test_map( );
			fixture.m_client.frame( );
			if( !( ( tools.*g_picks ).empty( ) ) )
				return false;

			fixture.m_game.m_state.m_server_visible = true;
			fixture.m_client.frame( );

			if( !( ( tools.*g_picks ).size( ) == 4 && fixture.m_events.listener_count( event_t::frame ) == frames ) )
				return false;

			return true;
		}

		// the door removes itself: reopened, the editor still lists its rule, only the box is gone.
		bool keeps_missing_rule( tools_fixture_t& fixture, TriggerTools& tools ) {
			fixture.view( false );
			fixture.m_game.m_map_entities = map_entities_t{ };
			add_entity( *fixture.m_game.m_map_entities, "trigger_once", "other", true );
			if( !( tools.edit( ) && tools.editor( ).editing( ) && ( tools.*g_picks ).empty( ) &&
			       tools.editor( ).set( ).m_rules.size( ) == 1 && fixture.m_draw.count( ) == 0 ) )
				return false;

			// the list says so.
			fixture.m_printed.clear( );
			fixture.command( "list" );
			if( !( fixture.m_printed.find( "Door (entity, Split), not in this level" ) != std::string::npos ) )
				return false;

			// back in the level, removing the rule takes its box too.
			fixture.m_game.m_map_entities = test_map( );
			tools.edit( );

			if( !( ( tools.*g_picks ).size( ) == 4 && tools.remove_selected( ) && ( tools.*g_picks ).empty( ) &&
			       tools.editor( ).selected( ) == -1 && fixture.m_draw.count( ) == 0 ) )
				return false;

			return true;
		}

		// a set for sp_test with one door rule, in the file at path.
		void write_door_set( const std::string& path, const char* name ) {
			std::error_code error_code;
			fs::create_directories( fs::u8path( path ).parent_path( ), error_code );

			trigger_set_t set;
			set.m_name  = name;
			set.m_maps  = { "sp_test" };
			set.m_rules = { entity_rule( "Door", "door_0", "", "Open" ) };
			write_file( path, write_set( set ) );
		}

		// the tools read the map's entities once the level starts and draw
		// the ones the set is tied to; every map trigger follows its setting;
		// without the entities only the zones are drawn and the state says why.
		bool test_trigger_tools_map( ) {
			tools_fixture_t fixture{ "trigger_tools_map" };
			TriggerTools&   tools = fixture.m_tools;
			write_door_set( user_path( fixture.m_root.path( ), "sp_test" ), "Doors" );

			// the tools in practice, with the view on.
			if( !fixture.start( ) )
				return false;

			fixture.m_game.m_map_entities = test_map( );
			fixture.mode( run_mode_t::practice );
			fixture.view( true );

			return reads_at_level_start( fixture, tools ) && waits_for_server( fixture, tools ) &&
			       keeps_missing_rule( fixture, tools );
		}

		void add_zone_rule( trigger_set_t& set, const char* name, const zone_t& zone ) {
			add_rule( set, name, rule_kind_t::zone ).m_zone = zone;
		}

		// clicks where the world point shows, down pixels below it; returns the rule then selected.
		auto click_at( TriggerTools& tools, const vector_t& at, float down = 0.0f ) {
			float x{ };
			float y{ };
			world_to_screen( camera( ), at, 1000.0f, 1000.0f, x, y );
			tools.press( x, y + down );
			tools.release( );

			return tools.editor( ).selected( );
		}

		// a set with a room around the camera, two boxes ahead of it and a door rule, saved as the user's.
		trigger_set_t write_click_set( const TempFolder& root ) {
			std::error_code error_code;
			fs::create_directories( fs::u8path( root.file( "triggers/user" ) ), error_code );
			trigger_set_t set;
			set.m_name = "Click";
			set.m_maps = { "sp_test" };

			// the camera is at 10, 20, 30 and looks along +x.
			add_zone_rule( set, "Room", { { 10.0f, 20.0f, 30.0f }, { 900.0f, 900.0f, 900.0f }, 0.0f } );
			add_zone_rule( set, "Far", { { 310.0f, 20.0f, 30.0f }, { 40.0f, 120.0f, 120.0f }, 0.0f } );
			add_zone_rule( set, "Near", { { 210.0f, 20.0f, 30.0f }, { 40.0f, 60.0f, 60.0f }, 0.0f } );
			set.m_rules.push_back( entity_rule( "Door", "door", "", "Open" ) );
			write_file( user_path( root.path( ), "sp_test" ), write_set( set ) );

			return set;
		}

		// clicks on boxes, a trigger without a rule, a label and the selected zone's handle.
		bool selects_by_click( TriggerTools& tools, const trigger_set_t& set ) {
			const vector_t near_body{ 190.0f, 35.0f, 15.0f }, far_body{ 290.0f, 70.0f, 5.0f };
			if( !( click_at( tools, near_body ) == 2 && click_at( tools, far_body ) == 1 &&
			       click_at( tools, { 210.0f, 100.0f, 30.0f } ) == 3 ) )
				return false;

			// a map trigger without a rule selects nothing and says what it is.
			if( !( click_at( tools, { 210.0f, -60.0f, 30.0f } ) == -1 &&
			       std::strstr( tools.*g_detail, "trigger_multiple" ) &&
			       std::strstr( tools.*g_detail, "song PlaySound" ) ) )
				return false;

			// a label over the boxes behind it.
			if( !( click_at( tools, { 210.0f, 20.0f, 60.0f }, -19.0f ) == 2 ) )
				return false;

			// the selected zone's handle drags it, though another box is in front of it.
			click_at( tools, far_body );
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

			return true;
		}

		// a click in the world selects the rule whose zone, map trigger or
		// label is there; the selected zone's handles come first.
		bool test_trigger_tools_click( ) {
			tools_fixture_t fixture{ "trigger_tools_click" };
			TriggerTools&   tools = fixture.m_tools;

			// the set, and a door and a music trigger in the level.
			const trigger_set_t set = write_click_set( fixture.m_root );

			map_entities_t entities;
			add_entity( entities, "trigger_once", "door", true );
			add_entity( entities, "trigger_multiple", "music", true, { { "song", "PlaySound" } } );
			entities.m_entities[ 0 ].m_center = { 210.0f, 100.0f, 30.0f };
			entities.m_entities[ 1 ].m_center = { 210.0f, -60.0f, 30.0f };

			fixture.m_game.m_map_entities = entities;
			fixture.m_game.m_view         = { camera( ), 1000.0f, 1000.0f };

			// edit it with every trigger drawn.
			if( !fixture.start( ) )
				return false;

			fixture.mode( run_mode_t::practice );
			fixture.load( "sp_test" );
			fixture.command( "every", "1" );
			tools.edit( );

			return selects_by_click( tools, set );
		}

		// ---- sharing ------------------------------------------------------------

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

			// a rule of each shape.
			rule_t start         = rule_of( "Start", rule_kind_t::load, action_t::force_start );
			rule_t ledge         = rule_of( "Ledge \"top\"", rule_kind_t::zone );
			ledge.m_zone         = { { 10.5f, -20.25f, 64.0f }, { 64.0f, 32.0f, 80.0f }, 15.0f };
			ledge.m_player       = 1;
			ledge.m_cycle_start  = 2;
			ledge.m_cycle_every  = 4;
			rule_t portal        = rule_of( "Portal", rule_kind_t::portal );
			portal.m_zone        = { { 0.0f, 0.0f, 0.0f }, { 128.0f, 1.0f, 128.0f }, 0.0f };
			portal.m_portal      = 1;
			portal.m_after       = "Ledge \"top\"";
			rule_t door          = rule_of( "Door", rule_kind_t::entity );
			door.m_target_name   = "exit_door*";
			door.m_input_name    = "Open";
			door.m_parameter     = "0.5";
			door.m_has_parameter = true;
			rule_t end           = rule_of( "End", rule_kind_t::end, action_t::stop );
			set.m_rules          = { start, ledge, portal, door, end };

			return set;
		}

		// the tools with the tests' clipboard, in Practice on sp_test.
		struct share_rig_t {
			tools_fixture_t    m_fixture{ "trigger_share" };
			TriggerTools&      m_tools{ m_fixture.m_tools };
			share::SharePanel& m_panel{ m_tools.*g_share };

			bool start( ) {
				if( !m_fixture.start( ) )
					return false;

				m_panel.set_clipboard( fake_copy, fake_paste );
				m_fixture.mode( run_mode_t::practice );
				m_fixture.load( "sp_test" );

				return true;
			}

			// pastes the code of a set named Doors, so the editor shows it.
			bool preview( ) {
				g_clipboard = share::encode( share::kind_t::trigger_set, format_version,
				                             write_set( shared_set( "Doors", "sp_test" ) ) );
				m_panel.act( "import" );

				return m_panel.act( "paste" ) && m_panel.ready( ) && m_tools.editor( ).set( ).m_name == "Doors";
			}

			// the set in the editor, and the one in the player's own file, as text.
			std::string edited( ) const {
				return write_set( m_tools.editor( ).set( ) );
			}

			std::string saved( ) const {
				return read_text( user_path( m_fixture.m_root.path( ), "sp_test" ) );
			}
		};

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
			if( !( code.rfind( "p2sr.triggers.1.", 0 ) == 0 &&
			       share::decode( code, share::kind_t::trigger_set, format_version, payload, kind, version ) ==
			           share::decode_t::ok &&
			       read_set( payload.data( ), payload.size( ), read, error ) && write_set( read ) == write_set( set ) &&
			       read.m_rules.size( ) == 5 && read.m_rules[ 1 ].m_name == "Ledge \"top\"" &&
			       read.m_rules[ 2 ].m_portal == 1 && read.m_rules[ 3 ].m_parameter == "0.5" ) )
				return false;

			// newer: by the code's version, or by the set's own.
			std::string newer_payload = write_set( set );
			newer_payload.replace( newer_payload.find( "\"version\": 1" ), 12, "\"version\": 2" );
			const std::string inner = share::encode( share::kind_t::trigger_set, format_version, newer_payload );

			if( !( share::decode( share::encode( share::kind_t::trigger_set, format_version + 1, write_set( set ) ),
			                      share::kind_t::trigger_set, format_version, payload, kind,
			                      version ) == share::decode_t::newer &&
			       share::decode( inner, share::kind_t::trigger_set, format_version, payload, kind, version ) ==
			           share::decode_t::ok &&
			       !read_set( payload.data( ), payload.size( ), read, error ) &&
			       error.find( "newer client" ) != std::string::npos ) )
				return false;

			return true;
		}

		// the fired inputs fill their own panel's rows only while it is open.
		bool fills_input_rows( tools_fixture_t& fixture, TriggerTools& tools ) {
			fixture.m_events.set_available( event_t::entity_input, true );
			fixture.m_events.dispatch( entity_input_event_t{ "door", "prop_door", "Open", "", 5 } );
			if( !( ( tools.*g_inputs ).count( ) == 1 && tools.*g_input_rows == 0 ) )
				return false;

			tools.show_inputs( true );
			if( !( tools.*g_input_rows == 1 ) )
				return false;

			return true;
		}

		// export: named after the set (a new set is named after its map).
		bool exports_set( TriggerTools& tools, share::SharePanel& panel ) {
			g_clipboard.clear( );
			if( !( panel.act( "toggle" ) && panel.mode( ) == share::panel_mode_t::exporting &&
			       std::strcmp( panel.name( ), "sp_test" ) == 0 ) )
				return false;

			panel.set_name( "My route" );
			if( !( panel.act( "copy" ) && g_clipboard.rfind( "p2sr.triggers.1.", 0 ) == 0 ) )
				return false;

			// the code holds the set under that name; the edited set keeps its own.
			std::string   payload, error;
			share::kind_t kind{ };
			std::int32_t  version{ };
			trigger_set_t exported;
			if( !( share::decode( g_clipboard, share::kind_t::trigger_set, format_version, payload, kind, version ) ==
			           share::decode_t::ok &&
			       read_set( payload.data( ), payload.size( ), exported, error ) && exported.m_name == "My route" &&
			       exported.m_rules.size( ) == 1 && tools.editor( ).set( ).m_name == "sp_test" ) )
				return false;

			return true;
		}

		// a set for another map, a broken one and another kind are refused and change nothing.
		bool refuses_imports( TriggerTools& tools, share::SharePanel& panel ) {
			panel.act( "import" );
			g_clipboard = share::encode( share::kind_t::trigger_set, format_version,
			                             write_set( shared_set( "Elsewhere", "sp_other" ) ) );
			if( !( !panel.act( "paste" ) && std::strstr( panel.note( ), "not sp_test" ) && !panel.ready( ) &&
			       tools.editor( ).set( ).m_rules.size( ) == 1 ) )
				return false;

			// a broken set.
			g_clipboard = share::encode( share::kind_t::trigger_set, format_version,
			                             "{ \"version\": 1, \"name\": \"x\" }" );
			if( !( !panel.act( "paste" ) && std::strstr( panel.note( ), "can't be read" ) &&
			       tools.editor( ).set( ).m_rules.size( ) == 1 ) )
				return false;

			// a HUD layout.
			g_clipboard = share::encode( share::kind_t::hud_layout, 1, "Name\ntimer 1 top_left 0 0\n" );
			if( !( !panel.act( "paste" ) && std::strstr( panel.note( ), "not a trigger set" ) ) )
				return false;

			return true;
		}

		// a set for this map is previewed at once in the editor; Close puts the edit back.
		bool previews_import( TriggerTools& tools, share::SharePanel& panel ) {
			// another map's name first, then this map's.
			g_clipboard = share::encode( share::kind_t::trigger_set, format_version,
			                             write_set( shared_set( "Doors", "sp_test_alias" ) ) );
			if( !( !panel.act( "paste" ) && std::strstr( panel.note( ), "not sp_test" ) ) )
				return false;

			g_clipboard = share::encode( share::kind_t::trigger_set, format_version,
			                             write_set( shared_set( "Doors", "sp_test" ) ) );
			if( !( panel.act( "paste" ) && panel.ready( ) && std::strcmp( panel.name( ), "Doors" ) == 0 &&
			       tools.editor( ).set( ).m_rules.size( ) == 5 && tools.editor( ).dirty( ) &&
			       text_is( panel.summary( ),
			                "5 rules for sp_test, 3 splits. Import saves it as your own set for this map." ) ) )
				return false;

			// Close brings the edit back.
			panel.act( "close" );
			if( !( tools.editor( ).set( ).m_rules.size( ) == 1 && tools.editor( ).set( ).m_name == "sp_test" &&
			       !panel.showing( ) ) )
				return false;

			return true;
		}

		// Import saves it under the name given as the player's own set, which the matcher reads.
		bool keeps_import( tools_fixture_t& fixture, TriggerTools& tools, share::SharePanel& panel,
		                   const std::string& folder ) {
			std::string error;

			panel.act( "import" );
			if( !( panel.act( "paste" ) ) )
				return false;

			panel.set_name( "Doors, imported" );
			trigger_set_t loaded;
			if( !( !fixture.matcher( ).active( ) && panel.act( "keep" ) && !panel.showing( ) && fixture.matcher( ).active( ) &&
			       !tools.editor( ).dirty( ) && load_for_map( folder.c_str( ), "sp_test", loaded, error ) &&
			       loaded.m_name == "Doors, imported" && loaded.m_rules.size( ) == 5 &&
			       fs::exists( fs::u8path( user_path( folder.c_str( ), "sp_test" ) ) ) &&
			       !fs::exists( fs::u8path( base_path( folder.c_str( ), "sp_test" ) ) ) ) )
				return false;

			// the matcher reads it as the player's own set, the same in Run mode.
			Matcher     matcher;
			const char* names[ 8 ]{ };
			if( !( matcher.load_map( folder.c_str( ), "sp_test", false, "cm" ) && matcher.active( ) &&
			       matcher.split_names( names, 8 ) == 3 ) )
				return false;

			return true;
		}

		// Run mode turns the editor off: a previewed import is dropped with the edit.
		bool drops_import_in_run_mode( tools_fixture_t& fixture, TriggerTools& tools, share::SharePanel& panel,
		                               const std::string& folder ) {
			std::string error;

			panel.act( "import" );
			g_clipboard = share::encode( share::kind_t::trigger_set, format_version,
			                             write_set( shared_set( "Later", "sp_test" ) ) );
			if( !( panel.act( "paste" ) && panel.ready( ) ) )
				return false;

			fixture.mode( run_mode_t::run );
			trigger_set_t after;
			if( !( !panel.showing( ) && !tools.editor( ).editing( ) &&
			       load_for_map( folder.c_str( ), "sp_test", after, error ) && after.m_name == "Doors, imported" ) )
				return false;

			panel.act( "import" );
			if( !( !panel.act( "paste" ) && !panel.ready( ) && !tools.editor( ).editing( ) ) )
				return false;

			return true;
		}

		// the Share panel: export copies the edited set's code; import previews a set for the loaded map and saves
		// it as the player's own. other sets are refused, and Run mode turns it off.
		bool test_trigger_tools_share( ) {
			share_rig_t rig;
			if( !rig.start( ) )
				return false;

			// a new set with one zone.
			const std::string  folder  = rig.m_fixture.m_root.path( );
			tools_fixture_t&   fixture = rig.m_fixture;
			TriggerTools&      tools   = rig.m_tools;
			share::SharePanel& panel   = rig.m_panel;

			fixture.m_game.m_state.m_player.m_position = { 1.0f, 2.0f, 3.0f };
			if( !( tools.drop_zone( ) && tools.editor( ).set( ).m_rules.size( ) == 1 ) )
				return false;

			// export, refusals, preview, import, then Run mode.
			if( !( fills_input_rows( fixture, tools ) && exports_set( tools, panel ) &&
			       refuses_imports( tools, panel ) && previews_import( tools, panel ) &&
			       keeps_import( fixture, tools, panel, folder ) &&
			       drops_import_in_run_mode( fixture, tools, panel, folder ) ) )
				return false;

			g_clipboard.clear( );
			return true;
		}

		// one undo takes an import back, with or without an edit before it: the old set is there again, unsaved.
		bool undoes_import( bool edited_first ) {
			share_rig_t rig;
			write_door_set( user_path( rig.m_fixture.m_root.path( ), "sp_test" ), "Mine" );
			if( !( rig.start( ) && rig.m_tools.edit( ) && ( !edited_first || rig.m_tools.drop_zone( ) ) ) )
				return false;

			// the import is the player's own set now.
			const std::string before   = rig.edited( );
			const std::string imported = write_set( shared_set( "Doors", "sp_test" ) );
			if( !( rig.preview( ) && rig.m_panel.act( "keep" ) && rig.saved( ) == imported &&
			       !rig.m_tools.editor( ).dirty( ) ) )
				return false;

			// undone: the old set is back, and the file still holds the import.
			if( !( rig.m_tools.undo( ) && text_is( rig.m_tools.*g_message, "Undone: imported Doors." ) &&
			       rig.edited( ) == before && rig.m_tools.editor( ).dirty( ) && rig.saved( ) == imported ) )
				return false;

			// Save and test writes the old set again; the edit before the import is the next step.
			return rig.m_tools.save( ) && rig.saved( ) == before && rig.m_tools.undo( ) == edited_first;
		}

		bool test_trigger_import_undo( ) {
			return undoes_import( true ) && undoes_import( false );
		}

		// an import that can't be saved leaves no undo step.
		bool test_trigger_import_failed( ) {
			share_rig_t rig;
			if( !( rig.start( ) && rig.m_tools.drop_zone( ) ) )
				return false;

			// a folder stands where the file goes: the preview stays.
			const Editor&     editor  = rig.m_tools.editor( );
			const std::string before  = rig.edited( );
			const fs::path    blocked = fs::u8path( user_path( rig.m_fixture.m_root.path( ), "sp_test" ) );
			std::error_code   error_code;
			fs::create_directories( blocked, error_code );

			if( !( rig.preview( ) && !rig.m_panel.act( "keep" ) && rig.m_panel.failed( ) && rig.m_panel.ready( ) &&
			       std::strstr( rig.m_panel.note( ), "couldn't be written" ) &&
			       editor.undo_label( ) == "Added Split 1" ) )
				return false;

			// Close brings the edit back, with its own step only.
			rig.m_panel.act( "close" );
			if( !( rig.edited( ) == before && editor.dirty( ) && editor.undo_label( ) == "Added Split 1" ) )
				return false;

			// the next try works, and leaves one step.
			fs::remove( blocked, error_code );
			return rig.preview( ) && rig.m_panel.act( "keep" ) && rig.m_tools.undo( ) && rig.edited( ) == before &&
			       editor.undo_label( ) == "Added Split 1";
		}

		// the panel says when Import replaces a set of the player's own; the community's set isn't one.
		bool test_trigger_import_summary( ) {
			share_rig_t rig;
			write_door_set( base_path( rig.m_fixture.m_root.path( ), "sp_test" ), "Community" );
			if( !( rig.start( ) && rig.m_tools.edit( ) && rig.preview( ) &&
			       text_is( rig.m_panel.summary( ),
			                "5 rules for sp_test, 3 splits. Import saves it as your own set for this map." ) ) )
				return false;

			// kept, it is the player's own, which the next one replaces.
			return rig.m_panel.act( "keep" ) && rig.preview( ) &&
			       text_is( rig.m_panel.summary( ),
			                "5 rules for sp_test, 3 splits. Import replaces your own set for this map." );
		}

		// Save and test does nothing while an import is only previewed.
		bool test_trigger_import_preview( ) {
			share_rig_t rig;
			write_door_set( user_path( rig.m_fixture.m_root.path( ), "sp_test" ), "Mine" );
			if( !( rig.start( ) && rig.m_tools.edit( ) && rig.preview( ) ) )
				return false;

			// neither the button nor the console command writes the file.
			const tools_fixture_t& fixture = rig.m_fixture;
			const std::string      mine    = rig.saved( );
			fixture.matcher( ).clear( );
			rig.m_fixture.command( "save" );
			if( !( !rig.m_tools.save( ) && fixture.m_printed.find( "save refused" ) != std::string::npos &&
			       rig.saved( ) == mine && !fixture.matcher( ).active( ) && rig.m_panel.ready( ) ) )
				return false;

			// Close brings back the player's set, which is still the saved one.
			rig.m_panel.act( "close" );
			if( !( rig.edited( ) == mine && !rig.m_tools.editor( ).dirty( ) ) )
				return false;

			// it saves again, also while the panel's export side shows.
			rig.m_panel.act( "export" );
			if( !( rig.m_tools.save( ) && fixture.matcher( ).active( ) ) )
				return false;

			// Stop editing drops a preview without asking: nothing of the player's own is unsaved.
			return rig.preview( ) && rig.m_tools.request_stop( ) && !rig.m_tools.editor( ).editing( ) &&
			       rig.saved( ) == mine;
		}

		// what is changed in a preview is part of the import: Close drops it too, and one undo takes back all of it.
		bool test_trigger_import_changed( ) {
			share_rig_t rig;
			if( !( rig.start( ) && rig.m_tools.drop_zone( ) && rig.m_tools.drop_zone( ) ) )
				return false;

			// undo holds still in a preview, and the editor offers neither it nor Save.
			const Editor&     editor = rig.m_tools.editor( );
			const std::string before = rig.edited( );
			if( !( rig.preview( ) && rig.m_tools.drop_zone( ) &&
			       text_is( rig.m_tools.*g_message, "Added Split 1 where you stand. Import to use it." ) &&
			       rig.m_tools.remove_selected( ) && text_is( rig.m_tools.*g_message, "Removed Split 1." ) &&
			       !rig.m_tools.undo( ) ) )
				return false;

			// Close: the edit is as it was, the selected zone and the undo steps too.
			rig.m_panel.act( "close" );
			if( !( rig.edited( ) == before && editor.selected( ) == 1 && editor.undo_label( ) == "Added Split 2" &&
			       text_is( rig.m_tools.*g_message, "" ) ) )
				return false;

			// Import, with a rule less.
			if( !( rig.preview( ) && rig.m_tools.remove_selected( ) && rig.m_panel.act( "keep" ) &&
			       editor.set( ).m_rules.size( ) == 4 && rig.m_tools.undo( ) ) )
				return false;

			return text_is( rig.m_tools.*g_message, "Undone: imported Doors." ) && rig.edited( ) == before &&
			       editor.undo_label( ) == "Added Split 2";
		}

		// nothing unsaved stops at once; a removed zone comes back with undo.
		bool stops_and_undoes( TriggerTools& tools ) {
			tools.edit( );
			if( !( tools.editor( ).editing( ) && tools.request_stop( ) && !tools.editor( ).editing( ) &&
			       !( tools.*g_stop_prompt ) ) )
				return false;

			// a removed zone comes back with undo.
			if( !( tools.drop_zone( ) && tools.drop_zone( ) && tools.remove_selected( ) &&
			       std::strstr( tools.*g_message, "Removed Split 2" ) && tools.undo( ) &&
			       tools.editor( ).set( ).m_rules.size( ) == 2 &&
			       std::strstr( tools.*g_message, "Undone: removed Split 2" ) ) )
				return false;

			if( !( tools.undo( ) && tools.undo( ) && !tools.undo( ) && tools.editor( ).set( ).m_rules.empty( ) &&
			       tools.drop_zone( ) ) )
				return false;

			return true;
		}

		// unsaved: it asks; Cancel keeps editing, Discard drops the zone, Save writes the file.
		bool asks_before_stopping( const tools_fixture_t& fixture, TriggerTools& tools, const std::string& folder ) {
			if( !( !tools.request_stop( ) && tools.*g_stop_prompt && tools.editor( ).editing( ) ) )
				return false;

			tools.answer_stop( stop_answer_t::cancel );
			if( !( !( tools.*g_stop_prompt ) && tools.editor( ).editing( ) && tools.editor( ).dirty( ) &&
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
			       fixture.matcher( ).active( ) ) )
				return false;

			return true;
		}

		// the panel's place and fold are kept for the session.
		bool keeps_panel_place( TriggerTools& tools ) {
			tools.set_panel_left( true );
			tools.set_collapsed( true );
			if( !( tools.*g_panel_left && tools.*g_collapsed ) )
				return false;

			tools.set_panel_left( false );
			tools.set_collapsed( false );
			if( !( !( tools.*g_panel_left ) && !( tools.*g_collapsed ) ) )
				return false;

			return true;
		}

		// the tools' undo, Stop editing's prompt and the panel's place,
		// and the world labels it dims.
		bool test_trigger_tools_stop( ) {
			// the tools editing a map in practice.
			tools_fixture_t fixture{ "trigger_tools_stop" };
			TriggerTools&   tools = fixture.m_tools;
			if( !fixture.start( ) )
				return false;

			fixture.mode( run_mode_t::practice );
			fixture.load( "sp_test" );

			return stops_and_undoes( tools ) && asks_before_stopping( fixture, tools, fixture.m_root.path( ) ) &&
			       keeps_panel_place( tools );
		}

		constexpr test_t tests[]{
		    { "triggers tools stop", test_trigger_tools_stop },
		    { "triggers tools", test_trigger_tools },
		    { "triggers tools undrawn", test_trigger_tools_undrawn },
		    { "triggers map triggers", test_map_triggers },
		    { "triggers tools map triggers", test_trigger_tools_map },
		    { "triggers tools click", test_trigger_tools_click },
		    { "triggers share round trip", test_trigger_share_round_trip },
		    { "triggers tools share", test_trigger_tools_share },
		    { "triggers import undo", test_trigger_import_undo },
		    { "triggers import failed", test_trigger_import_failed },
		    { "triggers import summary", test_trigger_import_summary },
		    { "triggers import preview", test_trigger_import_preview },
		    { "triggers import changed", test_trigger_import_changed },
		};
	}

	const add_tests_t add{ tests };
}
