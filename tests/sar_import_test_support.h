#pragma once

#include "callback.h"
#include "config.h"
#include "custom_actions/custom_actions.h"
#include "fake_game/test_client.h"
#include "game_options/game_options_model.h"
#include "game_options/game_options_screen.h"
#include "game_options/remembered_cvar.h"
#include "import/sar_apply.h"
#include "import/sar_files.h"
#include "import/sar_import.h"
#include "import/sar_import_screen.h"
#include "import/sar_plan.h"
#include "settings/feature_settings.h"
#include "settings/open_settings.h"
#include "settings/settings_keys.h"
#include "test_support.h"
#include "triggers/triggers.h"

#include <cstdio>
#include <cstring>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

// what the SAR import's test files share: a client to import into, and how to look into a plan.
namespace p2sr::tests {
	using game_options::GameOptionsScreen;
	using sar_import::action_plan_t;
	using sar_import::applied_t;
	using sar_import::bind_change_t;
	using sar_import::bind_text;
	using sar_import::can_undo;
	using sar_import::cfg_file_t;
	using sar_import::file_read_t;
	using sar_import::find_cfg_files;
	using sar_import::place_change_t;
	using sar_import::plan_setup;
	using sar_import::plan_t;
	using sar_import::SarImport;
	using sar_import::SarImportScreen;
	using sar_import::setting_change_t;
	using sar_import::skip_t;

	// the choices of the Demos row the import sets.
	inline constexpr setting_choice_t demo_blocks[]{ { "off", "Off" }, { "list", "The list" }, { "all", "All commands" } };

	// Crazy Box's route row, as Viewsnaps makes it from the routes: each choice "<svar>=<value>".
	inline constexpr setting_choice_t crazy_boxes[]{ { "viewsnap_crazy_box=easy", "Crazy Box Easy" },
	                                                 { "viewsnap_crazy_box=hard", "Crazy Box Hard" } };

	// a client with what an import reads and changes: the feature rows and the cvar rows it sets, the game's options and
	// binds, and the custom actions.
	struct bench_t {
		TempFolder                      m_data_folder{ "sar_import" };
		std::string                     m_user_data{ m_data_folder.path( ) };
		TestClient                      m_client;
		FakeGame&                       m_game{ m_client.game( ) };
		Config&                         m_config{ m_client.config( ) };
		settings::FeatureSettings&      m_rows{ m_client.get< settings::FeatureSettings >( ) };
		game_options::GameOptionsModel& m_options{ m_client.get< GameOptionsScreen >( ).model( ) };
		custom_actions::CustomActions&  m_actions{ m_client.get< custom_actions::CustomActions >( ) };
		game_options::RememberedCvar    m_fps;  // the FPS cap's kept setting, which changes by place

		// installs the rows, the game's side and the actions; a fresh user data folder.
		bool start( ) {
			m_game.m_variables = { { "cl_fov", "90" },
			                       { "cl_viewmodelfov", "50" },
			                       { "sensitivity", "2" },
			                       { "fps_max", "300" },
			                       { "volume", "0.5" } };

			m_client.set_user_data( m_user_data.c_str( ) );
			m_client.client( ).available( ).fill( true );
			m_client.client( ).apply_mode( run_mode_t::practice );

			if( !( m_client.start_settings( ) && m_client.start< settings::FeatureSettings >( ) && add_rows( ) &&
			       m_fps.install( m_config, game_options::remembered_fps_max ) ) )
				return false;

			m_rows.rows_added( );
			m_client.get< settings::OpenSettings >( ).screen( ).set_row_state(
			    member_callback< &settings::FeatureSettings::row_state >, &m_rows );

			if( !m_client.start< GameOptionsScreen, custom_actions::CustomActions, SarImport, SarImportScreen >( ) )
				return false;

			m_options.refresh( );
			return true;
		}

		// all_chosen: every file found is read, not only autoexec.cfg's.
		plan_t plan( const char* folder, bool all_chosen = false ) {
			const std::string         cfg   = fixture_path( ( std::string{ "fixtures/sar_import/" } + folder ).c_str( ) );
			std::vector< cfg_file_t > files = find_cfg_files( cfg );
			for( cfg_file_t& file : files )
				file.m_chosen = file.m_chosen || all_chosen;

			return plan_setup( cfg, files, m_client.client( ), false );
		}

		// -- what changes something, and the console then runs what it was sent --

		bool apply( const plan_t& plan, applied_t& result, std::string& error ) {
			return sent( sar_import::apply_plan( plan, m_client.client( ), result, error ) );
		}

		bool undo( std::string& error ) {
			return sent( sar_import::undo_import( m_client.client( ), error ) );
		}

		std::size_t keep( const std::vector< sar_import::kept_bind_t >& binds ) {
			return sent( sar_import::keep_binds( binds, m_client.client( ) ) );
		}

		template < typename result_t >
		result_t sent( result_t result ) {
			m_game.run_commands( );
			m_options.refresh( );

			return result;
		}

		// the feature rows the import sets, as the client adds them.
		bool add_rows( ) {
			const setting_info_t added[]{
			    { "fullbright", "client", "Video", "Fullbright", "Lights every surface.", setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr },
			    { "fullbright_brightness", "client", "Video", "Fullbright brightness", "How bright.", setting_type_t::decimal, 0.05, 0.0, 1.0, nullptr },
			    { "slow_walk", "client", "Movement", "Slow walk", "Walks slowly.", setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr },
			    { "slow_walk_speed", "client", "Movement", "Slow walk speed", "How fast.", setting_type_t::integer, 84.0, 0.0, 175.0, nullptr },
			    { "demo_commands_block", "client", "Demos", "Block demo commands", "Which.", setting_type_t::choice, 0.0, 0.0, 0.0, "all", demo_blocks, std::size( demo_blocks ) },
			    { "viewsnap_divider", "client", "Viewsnaps", "Count divider", "How far.", setting_type_t::integer, 500.0, 1.0, 5000.0, nullptr },
			    { "viewsnap_hint", "client", "Viewsnaps", "Show the hint", "Shows.", setting_type_t::toggle, 1.0, 0.0, 1.0, nullptr },
			    { "viewsnap_auto_arm", "client", "Viewsnaps", "Arm when the map loads", "Arms.", setting_type_t::toggle, 1.0, 0.0, 1.0, nullptr },
			    { "viewsnap_route_sp_a3_crazy_box", "client", "Viewsnaps", "Crazy Box", "Which.", setting_type_t::choice, 0.0, 0.0, 0.0, "viewsnap_crazy_box=easy", crazy_boxes, std::size( crazy_boxes ) },
			    { "practice_timescale", "client", "Practice", "Practice timescale", "How fast.", setting_type_t::decimal, 0.5, 0.1, 10.0, nullptr },
			};

			bool passed = true;
			for( const setting_info_t& row : added )
				passed = m_config.add( row ) != invalid_setting && passed;

			return passed;
		}
	};

	// every setting's value, the rows' values by place among them, but the
	// actions' list (its ids move on).
	inline std::string settings_text( const bench_t& bench ) {
		std::string out;

		for( setting_id_t setting = 0; setting < bench.m_config.count( ); ++setting ) {
			const setting_info_t* info = bench.m_config.info( setting );
			if( !info || std::strcmp( info->m_name, custom_actions::CustomActions::list_setting ) == 0 )
				continue;

			const bool text = info->m_type == setting_type_t::text || info->m_type == setting_type_t::choice;
			out += std::string{ info->m_name } + "=" +
			       ( text ? std::string{ bench.m_config.text( setting ) }
			              : std::to_string( bench.m_config.saved( setting ) ) ) +
			       "\n";
		}

		return out;
	}

	// a bench with the SAR import installed, null when it can't be.
	inline std::unique_ptr< bench_t > make_bench( ) {
		auto bench = std::make_unique< bench_t >( );
		if( !bench->start( ) )
			return nullptr;

		// on by default: a player turned it off, so that a setup which has it on changes it.
		if( !bench->m_config.set_toggle( bench->m_config.find( "feature_prevent_ehm" ), false ) )
			return nullptr;

		return bench;
	}

	// the plan, for a failing test's output.
	inline void dump( const plan_t& plan ) {
		for( const bind_change_t& bind : plan.m_binds )
			std::printf( "\n  bind %s: [%s] -> %s (%s) %s", settings::engine_key_name( bind.m_code ),
			             bind.m_before.c_str( ), bind_text( bind, 99 ).c_str( ), bind.m_what.c_str( ),
			             bind.m_file.c_str( ) );

		for( const setting_change_t& change : plan.m_settings )
			std::printf( "\n  setting %s: %s -> %s", change.m_step.m_row.c_str( ), change.m_before.c_str( ),
			             change.m_step.m_value.c_str( ) );

		for( const action_plan_t& action : plan.m_actions )
			std::printf( "\n  action %s: %s", action.m_action.m_name.c_str( ), action.m_summary.c_str( ) );

		for( const triggers::trigger_set_t& set : plan.m_triggers )
			std::printf( "\n  triggers %s (%zu rules)", set.m_name.c_str( ), set.m_rules.size( ) );

		for( const place_change_t& place : plan.m_places )
			std::printf( "\n  by place %s = %s in %s%s", place.m_step.m_row.c_str( ), place.m_step.m_value.c_str( ),
			             settings::place_label( place.m_place ).c_str( ),
			             place.m_normal_off ? " (off elsewhere)" : "" );

		for( const skip_t& skip : plan.m_skipped )
			std::printf( "\n  skipped %s: %s (%s)", skip.m_what.c_str( ), skip.m_reason.c_str( ),
			             skip.m_from.c_str( ) );

		for( const file_read_t& file : plan.m_files )
			std::printf( "\n  file %s%s", file.m_name.c_str( ), file.m_found ? "" : " (missing)" );

		std::printf( "\n" );
	}

	inline const bind_change_t* bind_of( const plan_t& plan, const char* key ) {
		for( const bind_change_t& bind : plan.m_binds ) {
			if( bind.m_code == settings::key_named( key ) )
				return &bind;
		}

		return nullptr;
	}

	inline const setting_change_t* setting_of( const plan_t& plan, const char* row ) {
		for( const setting_change_t& change : plan.m_settings ) {
			if( change.m_step.m_row == row )
				return &change;
		}

		return nullptr;
	}

	inline const action_plan_t* action_of( const plan_t& plan, const char* name ) {
		for( const action_plan_t& action : plan.m_actions ) {
			if( action.m_action.m_name == name )
				return &action;
		}

		return nullptr;
	}

	// the plan lists what among the lines it leaves out.
	inline bool skipped( const plan_t& plan, const char* what ) {
		for( const skip_t& skip : plan.m_skipped ) {
			if( skip.m_what.find( what ) != std::string::npos )
				return true;
		}

		return false;
	}

	// the plan binds key to expected.
	inline bool bound( const plan_t& plan, const char* key, const char* expected ) {
		const bind_change_t* bind = bind_of( plan, key );
		return bind && bind_text( *bind, 7 ) == expected;
	}

	// the key goes to an action that works in a place only, and nothing is bound for it.
	inline bool own_key( const plan_t& plan, const char* key ) {
		const bind_change_t* bind = bind_of( plan, key );
		return bind && bind->m_own_key && bind->m_action >= 0 && bind_text( *bind, 7 ).empty( );
	}

	// the plan sets row to value.
	inline bool changed( const plan_t& plan, const char* row, const char* value ) {
		const setting_change_t* change = setting_of( plan, row );
		return change && change->m_step.m_value == value;
	}
}
