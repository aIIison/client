#include "config.h"
#include "config_file.h"
#include "events.h"
#include "practice/practice.h"
#include "practice/practice_logic.h"
#include "practice_support.h"
#include "recorded_partner/recorded_partner.h"
#include "recorded_partner/test_drive.h"
#include "recorded_partner/view_check.h"
#include "settings/settings_layout.h"
#include "settings/settings_model.h"
#include "test_demo_files.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace p2sr::tests {
	namespace {
		using namespace practice;
		using namespace recorded_partner;

		// halfway, then at the end two seconds later.
		bool times_pass( fake_engine_t& engine, Events& events ) {
			engine.m_state.m_tick              = 1060;
			engine.m_state.m_player.m_position = { 250, 0, 0 };
			events.dispatch( frame_event_t{ 1, 0.016f, &engine.m_state } );
			engine.m_state.m_tick              = 1120;
			engine.m_state.m_player.m_position = { 500, 0, 0 };
			events.dispatch( frame_event_t{ 2, 0.016f, &engine.m_state } );
			if( !( engine.m_toasts.size( ) == 1 && engine.m_toasts[ 0 ].find( "2.00" ) != std::string::npos &&
			       engine.m_teleports.size( ) == 2 ) )
				return false;

			return true;
		}

		// what a looping segment costs per frame while the end isn't reached (event dispatch included);
		// with no loop nothing listens at all.
		bool costs_little( fake_engine_t& engine, Events& events ) {
			constexpr std::int32_t frames      = 200000;
			engine.m_state.m_player.m_position = { 250, 0, 0 };
			const auto begin                   = std::chrono::steady_clock::now( );

			for( std::int32_t frame = 0; frame < frames; ++frame ) {
				engine.m_state.m_tick = 2000 + frame;
				events.dispatch( frame_event_t{ static_cast< std::uint64_t >( frame ), 0.016f, &engine.m_state } );
			}

			const double nanoseconds =
			    std::chrono::duration< double, std::nano >( std::chrono::steady_clock::now( ) - begin ).count( ) /
			    frames;
			std::printf( "  segment loop frame: %.1f ns per frame (event dispatch included)\n", nanoseconds );
			if( !( nanoseconds < 1000.0 && engine.m_toasts.size( ) == 1 ) )
				return false;

			return true;
		}

		// run mode ends the loop and stops the frames.
		bool ends_in_run_mode( const Practice& practice, Events& events ) {
			events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			if( !( !practice.looping( ) && events.listener_count( event_t::frame ) == 0 ) )
				return false;

			return true;
		}

		// a segment between two bookmarks: it starts at the first, times each
		// pass to the second with a toast, goes back, and listens to frames
		// only while it loops.
		bool test_practice_segment( ) {
			// // an engine in a map, with the tools installed.
			fake_engine_t engine;
			Events        events;
			Config        config;
			copy_text( engine.m_state.m_map, sizeof( engine.m_state.m_map ), "sp_a1_intro3" );
			engine.m_state.m_interval_per_tick = default_interval_per_tick;
			engine.m_mode                      = run_mode_t::practice;
			Practice practice;

			if( !practice.install( fake_sources( engine, events, config ) ) )
				return false;

			// // bookmarks 1 and 2.
			const char* save[ 3 ]{ "p2sr_bookmark", "save", "1" };
			engine.m_state.m_player = player_at( 0, 0, 0 );
			practice.bookmark( 3, save, &collect, &engine );
			save[ 2 ]               = "2";
			engine.m_state.m_player = player_at( 500, 0, 0 );
			practice.bookmark( 3, save, &collect, &engine );

			// // the loop starts at bookmark 1.
			const char* start[ 4 ]{ "p2sr_segment", "bookmarks", "1", "2" };
			engine.m_state.m_tick = 1000;
			practice.segment( 4, start, &collect, &engine );
			if( !( practice.looping( ) && engine.m_teleports.size( ) == 1 && engine.m_teleports[ 0 ].m_x == 0 &&
			       events.listener_count( event_t::frame ) == 1 ) )
				return false;

			if( !( times_pass( engine, events ) && costs_little( engine, events ) &&
			       ends_in_run_mode( practice, events ) ) )
				return false;

			practice.remove( );

			return true;
		}

		const char* switched_off( void* context ) {
			return static_cast< fake_engine_t* >( context )->m_timescale == 1.0f ? nullptr : "switched off";
		}

		bool splitscreen( void* context ) {
			return static_cast< fake_engine_t* >( context )->m_splitscreen;
		}

		// refused in Run mode, where the savestates row is off whatever it is set to; in practice a
		// load needs a save.
		bool saves_in_practice( Practice& practice, fake_engine_t& engine ) {
			const char* save[ 3 ]{ "p2sr_savestate", "save", "2" };
			const char* load[ 3 ]{ "p2sr_savestate", "load", "2" };

			if( !( feature_info( feature_t::savestates ).m_default == 1 ) )
				return false;

			// // nothing in run mode.
			engine.m_mode = run_mode_t::run;
			practice.savestate( 3, save, &collect, &engine );
			practice.savestate( 3, load, &collect, &engine );
			if( !( engine.m_commands.empty( ) ) )
				return false;

			// // no load before a save, then both reach the bridge.
			engine.m_mode                   = run_mode_t::practice;
			engine.m_state.m_challenge_mode = true;
			practice.savestate( 3, load, &collect, &engine );
			if( !( engine.m_commands.empty( ) && engine.said( "isn't saved on this map" ) ) )
				return false;

			practice.savestate( 3, save, &collect, &engine );
			Practice::instant_done( &practice, instant_done_t{ false, 2, true, 40.0, 1024, "" } );
			practice.savestate( 3, load, &collect, &engine );
			if( !( engine.m_commands == std::vector< std::string >{ "instant save 2", "instant load 2" } ) )
				return false;

			return true;
		}

		// online coop without the coop link refuses; test_coop_savestates.cpp has it with one.
		bool refuses_online_coop( Practice& practice, fake_engine_t& engine ) {
			const char* save[ 3 ]{ "p2sr_savestate", "save", "2" };
			const char* load[ 3 ]{ "p2sr_savestate", "load", "2" };

			engine.m_state.m_coop_role = coop_role_t::host;
			practice.savestate( 3, save, &collect, &engine );
			practice.savestate( 3, load, &collect, &engine );
			if( !( engine.m_commands.size( ) == 2 && engine.said( "the coop link isn't running" ) ) )
				return false;

			return true;
		}

		// split screen has both players here; a save that doesn't work says why.
		bool works_in_splitscreen( Practice& practice, fake_engine_t& engine ) {
			const char* save[ 3 ]{ "p2sr_savestate", "save", "2" };
			const char* load[ 3 ]{ "p2sr_savestate", "load", "2" };

			engine.m_splitscreen = true;
			practice.savestate( 3, save, &collect, &engine );
			practice.savestate( 3, load, &collect, &engine );
			if( !( engine.m_commands == std::vector< std::string >{ "instant save 2", "instant load 2",
			                                                        "instant save 2", "instant load 2" } ) )
				return false;

			engine.m_commands.resize( 2 );

			engine.m_splitscreen       = false;
			engine.m_state.m_coop_role = coop_role_t::none;
			engine.m_timescale         = 2.0f;
			practice.savestate( 3, save, &collect, &engine );

			return true;
		}

		// instant savestates go to the bridge, also in challenge mode and split screen, never in online coop
		// without the link; while they don't work a save says why.
		bool test_practice_instant_savestates( ) {
			// // an engine with instant savestates.
			fake_engine_t engine;
			Events        events;
			Config        config;
			copy_text( engine.m_state.m_map, sizeof( engine.m_state.m_map ), "sp_a1_intro3" );
			engine.m_mode              = run_mode_t::practice;
			practice_sources_t sources = fake_sources( engine, events, config );
			sources.m_instant          = fake_engine_t::instant;

			sources.m_instant_problem = switched_off;

			sources.m_splitscreen = splitscreen;

			Practice practice;

			if( !practice.install( sources ) )
				return false;

			// // when a save and a load go through.
			engine.m_timescale = 1.0f;

			if( !( saves_in_practice( practice, engine ) && refuses_online_coop( practice, engine ) &&
			       works_in_splitscreen( practice, engine ) ) )
				return false;

			practice.remove( );

			return engine.m_commands.size( ) == 2 && engine.said( "switched off" );
		}

		// while a takeover's run plays the player, neither a savestate nor a bookmark is saved or loaded.
		bool test_practice_run_plays( ) {
			fake_engine_t engine;
			Events        events;
			Config        config;
			copy_text( engine.m_state.m_map, "sp_a1_intro3" );
			engine.m_mode = run_mode_t::practice;

			practice_sources_t sources = fake_sources( engine, events, config );
			sources.m_instant          = fake_engine_t::instant;

			Practice practice;

			if( !practice.install( sources ) )
				return false;

			const char* const actions[]{ "save_savestate", "load_savestate", "save_bookmark", "load_bookmark" };

			// one of each is there to load.
			practice.action( "save_savestate" );
			Practice::instant_done( &practice, instant_done_t{ false, 1, true, 40.0, 1024, "" } );
			practice.action( "save_bookmark" );
			engine.m_commands.clear( );
			engine.m_toasts.clear( );

			engine.m_run_plays = true;

			for( const char* const action : actions )
				practice.action( action );

			if( !engine.m_commands.empty( ) || !engine.m_teleports.empty( ) || engine.m_toasts.size( ) != 4 ||
			    engine.m_toasts[ 0 ] != "savestates: wait until the takeover gives you the controls" )
				return false;

			// the player has the controls.
			engine.m_run_plays = false;

			for( const char* const action : actions )
				practice.action( action );

			return engine.m_commands == std::vector< std::string >{ "instant save 1", "instant load 1" } &&
			       engine.m_teleports.size( ) == 1;
		}

		// the client's answer in a start without instant savestates.
		const char* needs_instant( void* context ) {
			return static_cast< fake_engine_t* >( context )->m_timescale == 1.0f ? nullptr
			                                                                     : "savestates need Instant savestates";
		}

		// the binds' actions: slot 2 from the setting.
		bool binds_use_slot( Practice& practice, fake_engine_t& engine, Config& config ) {
			if( !config.set_integer( config.find( savestate_slot_setting ), 2 ) ||
			    !practice.action( "save_savestate" ) )
				return false;

			Practice::instant_done( &practice, instant_done_t{ false, 2, true, 40.0, 1024, "" } );

			if( !practice.action( "load_savestate" ) )
				return false;

			if( !( engine.m_commands == std::vector< std::string >{ "instant save 2", "instant load 2" } ) )
				return false;

			return true;
		}

		// savestates are instant ones or none: a start without them says what they need, and run mode and a
		// switched-off row refuse first.
		bool test_practice_savestates( ) {
			fake_engine_t engine;
			Events        events;
			Config        config;
			copy_text( engine.m_state.m_map, sizeof( engine.m_state.m_map ), "sp_a1_intro3" );
			practice_sources_t sources = fake_sources( engine, events, config );
			sources.m_instant          = fake_engine_t::instant;

			// the client's answer in a start without them.
			sources.m_instant_problem = needs_instant;

			Practice practice;

			if( !practice.install( sources ) )
				return false;

			const char* save[ 3 ]{ "p2sr_savestate", "save", "2" };
			const char* load[ 3 ]{ "p2sr_savestate", "load", "2" };
			const char* slot[ 3 ]{ "p2sr_savestate", "save", "0" };
			practice.savestate( 3, save, &collect, &engine );
			if( !( engine.m_commands.empty( ) ) )
				return false;

			engine.m_mode      = run_mode_t::practice;
			engine.m_timescale = 2.0f;
			practice.savestate( 3, save, &collect, &engine );
			practice.savestate( 3, load, &collect, &engine );

			if( !practice.action( "save_savestate" ) )
				return false;

			if( !( engine.m_commands.empty( ) && engine.said( "savestates need Instant savestates" ) &&
			       !engine.m_toasts.empty( ) && engine.m_toasts.back( ) == "savestates need Instant savestates" ) )
				return false;

			engine.m_timescale = 1.0f;
			engine.m_rows      = false;
			practice.savestate( 3, save, &collect, &engine );
			if( !( engine.m_commands.empty( ) && engine.said( "savestates is switched off" ) ) )
				return false;

			engine.m_rows = true;
			practice.savestate( 3, slot, &collect, &engine );
			if( !( engine.m_commands.empty( ) && engine.said( "the slot is a number from 1 to 9" ) ) )
				return false;

			if( !binds_use_slot( practice, engine, config ) )
				return false;

			practice.remove( );
			return true;
		}

		// a set of two entity rules around three zone rules, as a base set has them.
		triggers::trigger_set_t zone_set( ) {
			triggers::trigger_set_t set;
			set.m_name = "Portal Gun";
			set.m_maps = { "sp_a1_intro3" };
			const struct {
				const char*           m_name;
				triggers::rule_kind_t m_kind;
				float                 m_x;
			} rules[]{
			    { "Start", triggers::rule_kind_t::load, 0 },
			    { "Portal Entry", triggers::rule_kind_t::zone, 100 },
			    { "Door Trigger", triggers::rule_kind_t::entity, 0 },
			    { "Portal Passthrough", triggers::rule_kind_t::zone, 500 },
			    { "Ledge", triggers::rule_kind_t::zone, 900 },
			};

			for( const auto& entry : rules ) {
				triggers::rule_t rule{ };
				rule.m_name        = entry.m_name;
				rule.m_kind        = entry.m_kind;
				rule.m_zone        = { { entry.m_x, 0, 0 }, { 64, 64, 128 }, 0 };
				rule.m_target_name = entry.m_kind == triggers::rule_kind_t::entity ? "door" : "";
				rule.m_input_name  = entry.m_kind == triggers::rule_kind_t::entity ? "Open" : "";
				set.m_rules.push_back( rule );
			}

			return set;
		}

		// the choices list the set's zone rules after the "first" and "next" entries, and a pick resolves
		// names and those two entries.
		bool test_split_zones( ) {
			const triggers::trigger_set_t set = zone_set( );
			SplitZones                    zones;
			if( !( zones.count( ) == 0 && std::strcmp( zones.start_choices( )[ 0 ].m_id, first_zone_choice ) == 0 &&
			       std::strcmp( zones.end_choices( )[ 0 ].m_id, next_zone_choice ) == 0 &&
			       !zones.start_choices( )[ 1 ].m_id ) )
				return false;

			zones.set( set );
			const setting_choice_t* start = zones.start_choices( );
			if( !( zones.count( ) == 3 && std::strcmp( start[ 1 ].m_id, "Portal Entry" ) == 0 &&
			       std::strcmp( start[ 2 ].m_label, "Portal Passthrough" ) == 0 &&
			       std::strcmp( zones.end_choices( )[ 3 ].m_id, "Ledge" ) == 0 && !start[ 4 ].m_id ) )
				return false;

			const triggers::rule_t *first = nullptr, *second = nullptr;
			if( !( pick_split_zones( set, first_zone_choice, next_zone_choice, first, second ) &&
			       first->m_name == "Portal Entry" && second->m_name == "Portal Passthrough" ) )
				return false;

			if( !( pick_split_zones( set, "ledge", "Portal Entry", first, second ) && first->m_name == "Ledge" &&
			       second->m_name == "Portal Entry" ) )
				return false;

			if( !( pick_split_zones( set, "Portal Passthrough", next_zone_choice, first, second ) &&
			       second->m_name == "Ledge" ) )
				return false;

			// the last zone has no next one; the same zone twice, an entity rule
			// and an unknown name are no segment.
			if( !( !pick_split_zones( set, "Ledge", next_zone_choice, first, second ) &&
			       !pick_split_zones( set, "Ledge", "Ledge", first, second ) &&
			       !pick_split_zones( set, "Door Trigger", "Ledge", first, second ) &&
			       !pick_split_zones( set, "Portal Entry", "Nowhere", first, second ) ) )
				return false;

			zones.clear( );
			return zones.count( ) == 0 && !zones.start_choices( )[ 1 ].m_id;
		}

		// run mode: refused, and the lists hold no zone (nothing was read).
		bool refuses_loop( Practice& practice, fake_engine_t& engine, Events& events, Config& config ) {
			const setting_id_t start = config.find( split_loop_start_setting );

			events.dispatch( map_loaded_event_t{ "sp_a1_intro3" } );
			practice.action( "loop_splits" );
			if( !( !practice.looping( ) && engine.m_teleports.empty( ) && !config.info( start )->m_choices[ 1 ].m_id ) )
				return false;

			return true;
		}

		// practice mode reads the map's zones into the choices; the defaults loop from the first zone
		// to the next one.
		bool loops_default_zones( Practice& practice, fake_engine_t& engine, Events& events, Config& config ) {
			const setting_id_t end = config.find( split_loop_end_setting );

			engine.m_mode = run_mode_t::practice;
			events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			if( !( config.info( end )->m_choices[ 3 ].m_id &&
			       std::strcmp( config.info( end )->m_choices[ 3 ].m_id, "Ledge" ) == 0 ) )
				return false;

			practice.action( "loop_splits" );
			if( !( practice.looping( ) && engine.m_teleports.size( ) == 1 && engine.m_teleports[ 0 ].m_x == 100 &&
			       !engine.m_toasts.empty( ) &&
			       engine.m_toasts.back( ).find( "Loop between splits ends it" ) != std::string::npos ) )
				return false;

			practice.action( "loop_splits" );
			if( !( !practice.looping( ) ) )
				return false;

			return true;
		}

		// picked zones, and a pass timed when the player reaches the end zone.
		bool times_picked_zones( Practice& practice, fake_engine_t& engine, Events& events, Config& config ) {
			const setting_id_t start = config.find( split_loop_start_setting );
			const setting_id_t end   = config.find( split_loop_end_setting );

			engine.m_state.m_interval_per_tick = default_interval_per_tick;
			engine.m_state.m_tick              = 100;

			if( !config.set_text( start, "Portal Passthrough" ) || !config.set_text( end, "Ledge" ) )
				return false;

			practice.action( "loop_splits" );
			engine.m_state.m_tick              = 160;
			engine.m_state.m_player.m_position = { 900, 0, 0 };
			events.dispatch( frame_event_t{ 1, 0.016f, &engine.m_state } );
			if( !( engine.m_teleports.size( ) == 3 && engine.m_teleports[ 1 ].m_x == 500 &&
			       engine.m_toasts.back( ).find( "1.00" ) != std::string::npos ) )
				return false;

			practice.action( "loop_splits" );

			return true;
		}

		// the same zone twice says which controls to change.
		bool explains_same_zone( Practice& practice, fake_engine_t& engine, Config& config ) {
			const setting_id_t end = config.find( split_loop_end_setting );

			config.set_text( end, "Portal Passthrough" );
			practice.action( "loop_splits" );
			if( !( !practice.looping( ) &&
			       engine.m_toasts.back( ) ==
			           "segment: pick two different split zones of this map in Loop start split and Loop end split" ) )
				return false;

			return true;
		}

		// Loop between splits loops between the two zones picked in Settings, only in practice mode, and a
		// second press ends the loop.
		bool test_practice_split_loop( ) {
			// // a map with zones of its own.
			TempFolder      folder{ "split_loop" };
			std::error_code error;
			std::filesystem::create_directories(
			    std::filesystem::u8path( triggers::user_path( folder.path( ), "sp_a1_intro3" ) ).parent_path( ),
			    error );

			if( !write_file( triggers::user_path( folder.path( ), "sp_a1_intro3" ),
			                 triggers::write_set( zone_set( ) ) ) )
				return false;

			// // an engine in a map, with the tools installed.
			fake_engine_t engine;
			Events        events;
			Config        config;
			copy_text( engine.m_state.m_map, sizeof( engine.m_state.m_map ), "sp_a1_intro3" );
			practice_sources_t sources = fake_sources( engine, events, config );
			sources.m_user_data        = folder.path( );
			Practice practice;

			if( !practice.install( sources ) )
				return false;

			// // the loop, mode by mode and pick by pick.
			if( !( refuses_loop( practice, engine, events, config ) &&
			       loops_default_zones( practice, engine, events, config ) &&
			       times_picked_zones( practice, engine, events, config ) &&
			       explains_same_zone( practice, engine, config ) ) )
				return false;

			practice.remove( );

			return true;
		}

		constexpr test_t tests[]{
		    { "practice split zones", test_split_zones },
		    { "practice split zone loop", test_practice_split_loop },
		    { "practice tools savestates", test_practice_savestates },
		    { "practice instant savestates", test_practice_instant_savestates },
		    { "practice while a run plays", test_practice_run_plays },
		    { "practice tools segment", test_practice_segment },
		};
	}

	// practice save tests go here, in this file only.
	test_table_t practice_saves_tests( ) noexcept {
		return make_table( tests );
	}
}
