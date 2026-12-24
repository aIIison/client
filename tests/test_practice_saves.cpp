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

		constexpr test_t tests[]{
		    { "practice tools savestates", test_practice_savestates },
		    { "practice instant savestates", test_practice_instant_savestates },
		    { "practice while a run plays", test_practice_run_plays },
		};
	}

	// practice save tests go here, in this file only.
	test_table_t practice_saves_tests( ) noexcept {
		return make_table( tests );
	}
}
