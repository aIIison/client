#include "config.h"
#include "custom_actions/custom_actions.h"
#include "custom_actions/step_rows.h"
#include "feature_table.h"
#include "files.h"
#include "game_options/game_options_model.h"
#include "game_options/remembered_cvar.h"
#include "game_options_test_support.h"
#include "import/sar_apply.h"
#include "import/sar_condition.h"
#include "import/sar_files.h"
#include "import/sar_import_screen.h"
#include "screen_input.h"
#include "import/sar_plan.h"
#include "import/sar_script.h"
#include "import/sar_tables.h"
#include "settings/feature_settings.h"
#include "settings/settings_keys.h"
#include "settings/settings_model.h"
#include "test_support.h"
#include "tests.h"
#include "triggers/triggers.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iterator>
#include <map>
#include <memory>
#include <string>

namespace p2sr::tests {
	namespace {
		using custom_actions::step_kind_t;
		using custom_actions::store_row;
		using sar_import::action_plan_t;
		using sar_import::applied_t;
		using sar_import::apply_plan;
		using sar_import::apply_targets_t;
		using sar_import::bind_change_t;
		using sar_import::bind_text;
		using sar_import::can_undo;
		using sar_import::cfg_file_t;
		using sar_import::client_keys;
		using sar_import::condition_holds;
		using sar_import::condition_node_t;
		using sar_import::condition_scope;
		using sar_import::condition_world_t;
		using sar_import::expand_function;
		using sar_import::file_read_t;
		using sar_import::find_cfg_files;
		using sar_import::find_sar_cvar;
		using sar_import::game_file;
		using sar_import::import_sources_t;
		using sar_import::import_state;
		using sar_import::import_state_t;
		using sar_import::keep_binds;
		using sar_import::parse_condition;
		using sar_import::place_change_t;
		using sar_import::plan_setup;
		using sar_import::plan_sources_t;
		using sar_import::plan_t;
		using sar_import::review_line_t;
		using sar_import::row_range_t;
		using sar_import::sar_cvar_t;
		using sar_import::sar_cvar_value;
		using sar_import::sar_cvars;
		using sar_import::SarImportScreen;
		using sar_import::scope_t;
		using sar_import::section_count;
		using sar_import::section_t;
		using sar_import::setting_change_t;
		using sar_import::skip_t;
		using sar_import::undo_import;
		using sar_import::value_map_t;

		// the choices of the Demos row the import sets.
		constexpr setting_choice_t demo_blocks[]{ { "off", "Off" }, { "list", "The list" }, { "all", "All commands" } };

		// Crazy Box's route row, as Viewsnaps makes it from the routes: each choice "<svar>=<value>".
		constexpr setting_choice_t crazy_boxes[]{ { "viewsnap_crazy_box=easy", "Crazy Box Easy" },
		                                          { "viewsnap_crazy_box=hard", "Crazy Box Hard" } };

		// a client in miniature, as the custom actions' tests make it: the config with the feature rows and the cvar
		// rows the import sets, Settings' model, a made-up game's options and binds, and the actions; Apply and Undo
		// go through it as the client's do.
		struct bench_t {
			Config                         m_config;
			settings::FeatureSettings      m_rows;
			settings::SettingsModel        m_model{ m_config };
			game_options::GameOptionsModel m_options;
			game_options::RememberedCvar   m_fps;  // the FPS cap's kept setting, which changes by place
			custom_actions::CustomActions  m_actions;
			fake_game_t                    m_game;
			TempFolder                     m_data_folder{ "sar_import" };
			std::string                    m_user_data{ m_data_folder.path( ) };

			// installs the rows, the game's side and the actions; a fresh user data folder.
			bool start( ) {
				m_game.m_variables = { { "cl_fov", 90.0f },
				                       { "cl_viewmodelfov", 50.0f },
				                       { "sensitivity", 2.0f },
				                       { "fps_max", 300.0f },
				                       { "volume", 0.5f } };

				settings::FeatureSettings::sources_t sources{ };
				sources.m_context   = this;
				sources.m_apply     = &apply_nothing;
				sources.m_available = &always_available;
				sources.m_mode      = &practice_mode;
				if( !( m_rows.install( m_config, sources ) && add_rows( ) &&
				       m_fps.install( m_config, game_options::remembered_fps_max ) ) )
					return false;

				m_rows.rows_added( );
				m_model.set_row_state( member_callback< &settings::FeatureSettings::row_state >, &m_rows );

				game_options::sources_t game{ };
				game.m_context  = &m_game;
				game.m_variable = &fake_game_t::read_variable;
				game.m_command  = &fake_game_t::run_command;
				game.m_binding  = &fake_game_t::read_binding;

				m_options.set_sources( game );
				m_options.refresh( );

				custom_actions::targets_t targets{ };
				targets.m_context = this;
				targets.m_read    = &read_value;
				targets.m_write   = &write_value;
				targets.m_command = &accept_command;
				m_actions.set_targets( targets );

				return m_actions.install( m_config );
			}

			// all_chosen: every file found is read, not only autoexec.cfg's.
			plan_t plan( const char* folder, bool all_chosen = false ) {
				const std::string         cfg   = fixture_path( ( std::string{ "fixtures/sar_import/" } + folder ).c_str( ) );
				std::vector< cfg_file_t > files = find_cfg_files( cfg );
				for( cfg_file_t& file : files )
					file.m_chosen = file.m_chosen || all_chosen;

				return plan( cfg, files );
			}

			// the plan for files in a cfg folder, as the client makes it.
			plan_t plan( const std::string& cfg, const std::vector< cfg_file_t >& files ) {
				const std::vector< custom_actions::step_row_t > found = custom_actions::step_rows( m_config, m_options );
				plan_sources_t                                  sources;
				sources.m_rows      = &found;
				sources.m_context   = this;
				sources.m_binding   = &bound_command;
				sources.m_placeable = &row_placeable;

				return plan_setup( cfg, files, sources );
			}

			apply_targets_t targets( ) {
				apply_targets_t out;
				out.m_context    = this;
				out.m_binding    = &bound_command;
				out.m_bind       = &bind_key;
				out.m_read       = &read_value;
				out.m_write      = &write_value;
				out.m_store      = &store_value;
				out.m_places     = &row_places;
				out.m_set_places = &set_row_places;
				out.m_actions    = &m_actions;
				out.m_user_data  = m_user_data;

				return out;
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

			// -- what the client's callbacks do, on a bench --

			static run_mode_t practice_mode( void* ) {
				return run_mode_t::practice;
			}

			static const char* bound_command( void* context, std::int32_t code ) {
				return fake_game_t::read_binding( &static_cast< bench_t* >( context )->m_game, code );
			}

			static bool read_value( void* context, const custom_actions::step_t& step, std::string& value ) {
				auto& self = *static_cast< bench_t* >( context );
				return custom_actions::read_step( self.m_config, self.m_options, step, value );
			}

			static bool write_value( void* context, const custom_actions::step_t& step, const char* value ) {
				auto& self = *static_cast< bench_t* >( context );
				return custom_actions::write_step( self.m_config, self.m_model, self.m_options, step, value );
			}

			static bool row_placeable( void* context, const char* setting ) {
				const auto& self = *static_cast< bench_t* >( context );
				return self.m_rows.placeable( self.m_config.find( setting ) );
			}

			static bool bind_key( void* context, std::int32_t code, const char* command ) {
				return static_cast< bench_t* >( context )->m_options.bind( code, command );
			}

			static bool store_value( void* context, const custom_actions::step_t& step, const char* value ) {
				return store_row( static_cast< bench_t* >( context )->m_config, step, value );
			}

			static std::vector< settings::exception_t > row_places( void* context, const char* setting ) {
				const auto& self = *static_cast< bench_t* >( context );
				return self.m_rows.places( self.m_config.find( setting ) );
			}

			static bool set_row_places( void* context, const char* setting,
			                            const std::vector< settings::exception_t >& exceptions ) {
				auto& self = *static_cast< bench_t* >( context );
				return self.m_rows.set_places( self.m_config.find( setting ), exceptions );
			}

			~bench_t( ) {
				m_actions.remove( );
				m_rows.remove( );
				m_fps.remove( );
			}
		};

		// every setting's value, the rows' values by place among them, but the
		// actions' list (its ids move on).
		std::string settings_text( const bench_t& bench ) {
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
		std::unique_ptr< bench_t > make_bench( ) {
			auto bench = std::make_unique< bench_t >( );
			if( !bench->start( ) )
				return nullptr;

			// on by default: a player turned it off, so that a setup which has it on changes it.
			if( !bench->m_config.set_toggle( bench->m_config.find( "feature_prevent_ehm" ), false ) )
				return nullptr;

			return bench;
		}

		// the plan, for a failing test's output.
		void dump( const plan_t& plan ) {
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

		const bind_change_t* bind_of( const plan_t& plan, const char* key ) {
			for( const bind_change_t& bind : plan.m_binds ) {
				if( bind.m_code == settings::key_named( key ) )
					return &bind;
			}

			return nullptr;
		}

		const setting_change_t* setting_of( const plan_t& plan, const char* row ) {
			for( const setting_change_t& change : plan.m_settings ) {
				if( change.m_step.m_row == row )
					return &change;
			}

			return nullptr;
		}

		const action_plan_t* action_of( const plan_t& plan, const char* name ) {
			for( const action_plan_t& action : plan.m_actions ) {
				if( action.m_action.m_name == name )
					return &action;
			}

			return nullptr;
		}

		// the plan lists what among the lines it leaves out.
		bool skipped( const plan_t& plan, const char* what ) {
			for( const skip_t& skip : plan.m_skipped ) {
				if( skip.m_what.find( what ) != std::string::npos )
					return true;
			}

			return false;
		}

		// the plan binds key to expected.
		bool bound( const plan_t& plan, const char* key, const char* expected ) {
			const bind_change_t* bind = bind_of( plan, key );
			return bind && bind_text( *bind, 7 ) == expected;
		}

		// the key goes to an action that works in a place only, and nothing is bound for it.
		bool own_key( const plan_t& plan, const char* key ) {
			const bind_change_t* bind = bind_of( plan, key );
			return bind && bind->m_own_key && bind->m_action >= 0 && bind_text( *bind, 7 ).empty( );
		}

		// the plan sets row to value.
		bool changed( const plan_t& plan, const char* row, const char* value ) {
			const setting_change_t* change = setting_of( plan, row );
			return change && change->m_step.m_value == value;
		}

		// ---- the reader -------------------------------------------------

		// the functions of a cfg, expanded into the binds and actions they make.
		bool test_function_expansion( ) {
			// arguments, svars and escapes.
			const std::map< std::string, std::string > svars{ { "amount", "0.3" } };
			return expand_function( "a $1 $2; b $+2; c $#", { "x", "y", "z" }, svars ) == "a x y; b y z; c 3" &&
			       expand_function( "say $'hi$'; cost $$5; $-x $amount", { }, svars ) == "say \"hi\"; cost $5; x 0.3";
		}

		// a cfg's conditions, resolved by what they ask.
		bool test_conditions( ) {
			// a condition holds, and names the maps and mode it is scoped to.
			condition_node_t                           node;
			const std::map< std::string, std::string > svars{ { "category", "sp_cm" }, { "mode", "1" } };
			const std::map< std::string, std::string > cvars{ { "sv_cheats", "0" } };
			condition_world_t                          world;
			world.m_svars = &svars;
			world.m_cvars = &cvars;
			if( !( parse_condition( "?mode=1 & !#sv_cheats=1 | coop", node ) && condition_holds( node, world ) ) )
				return false;

			if( !parse_condition( "(map=a|map=b) & cm", node ) )
				return false;

			scope_t scope;
			if( !( condition_scope( node, world, scope ) && scope.m_maps.size( ) == 2 &&
			       scope.m_where == settings::only_in::challenge_mode ) )
				return false;

			if( !( parse_condition( "!coop", node ) && condition_scope( node, world, scope ) &&
			       scope.m_maps.empty( ) && scope.m_where == settings::only_in::single_player ) )
				return false;

			return !parse_condition( "(cm", node );
		}

		// ---- plans from fixtures ----------------------------------------

		// srconfigs as published: its README's scroll binds and a few of
		// its toggles bound, as a runner has them in config.cfg.
		bool test_srconfigs( ) {
			auto bench = make_bench( );
			if( !bench )
				return false;

			bench->m_game.m_binds[ sdk::MOUSE_WHEEL_UP ]        = "+scrollup";
			bench->m_game.m_binds[ sdk::MOUSE_WHEEL_DOWN ]      = "+scrolldown";
			bench->m_game.m_binds[ settings::key_named( "F" ) ] = "fullbright_toggle";
			bench->m_game.m_binds[ settings::key_named( "G" ) ] = "useswap_toggle";
			bench->m_game.m_binds[ settings::key_named( "B" ) ] = "dialogue_toggle";
			bench->m_game.m_binds[ settings::key_named( "R" ) ] = "do_reset";
			bench->m_game.m_binds[ settings::key_named( "Z" ) ] = "+slowwalk 50";
			bench->m_game.m_binds[ settings::key_named( "X" ) ] = "toggleduck";
			bench->m_game.m_binds[ settings::key_named( "W" ) ] = "+forward";
			bench->m_game.m_binds[ settings::key_named( "V" ) ] = "viewsnap_next";
			bench->m_game.m_binds[ settings::key_named( "N" ) ] = "viewsnap_prev";
			bench->m_game.m_binds[ settings::key_named( "M" ) ] = "reset_sens";
			const plan_t plan                                   = bench->plan( "srconfigs" );

			// the scroll wheel jumps; use-swap's toggle sends both wheel keys to Use.
			const action_plan_t* useswap = action_of( plan, "Use-swap" );

			const bool binds = bound( plan, "MWHEELUP", "+jump" ) && bound( plan, "MWHEELDOWN", "+jump" ) &&
			                   bound( plan, "F", "p2sr_toggle fullbright" ) && bound( plan, "G", "+p2sr_action 7" ) &&
			                   bound( plan, "B", "p2sr_toggle feature_dialogue_mute" ) &&
			                   bound( plan, "R", "p2sr_restart" ) && bound( plan, "Z", "+p2sr_hold slow_walk" ) &&
			                   bound( plan, "X", "+p2sr_action 7" ) && !bind_of( plan, "W" ) && useswap &&
			                   useswap->m_action.m_mode == custom_actions::mode_t::toggle && useswap->m_action.m_steps.size( ) == 1 &&
			                   useswap->m_action.m_steps[ 0 ].m_kind == step_kind_t::key_remap &&
			                   useswap->m_action.m_steps[ 0 ].m_row == "MWHEELUP" &&
			                   useswap->m_action.m_steps[ 0 ].m_value == "+use" && action_of( plan, "Toggle duck" );

			// its settings: the SAR rows it sets, fullbright_amount (srconfigs' 0.1, now off the default), the slow
			// walk speed in the bind; its own machinery collapses to one line. srconfigs' defaults for its svars
			// change nothing; the rows the client has on already (Keep partners, Auto demos) stay as they are.
			const bool settings =
			    changed( plan, "feature_prevent_ehm", "1" ) && changed( plan, "feature_no_focus_sleep", "1" ) &&
			    changed( plan, "slow_walk_speed", "50" ) && changed( plan, "fullbright_brightness", "0.1" ) &&
			    changed( plan, "viewsnap_divider", "400" ) &&
			    changed( plan, "viewsnap_route_sp_a3_crazy_box", "viewsnap_crazy_box=hard" ) &&
			    bound( plan, "V", "p2sr_snap next" ) && bound( plan, "N", "p2sr_snap prev" ) &&
			    bound( plan, "M", "p2sr_snap reset" ) && changed( plan, "viewsnap_auto_arm", "0" ) &&
			    !skipped( plan, "viewsnap_next" ) && plan.m_settings.size( ) == 7 &&
			    skipped( plan, "srconfigs' own setup" ) && plan.m_triggers.empty( ) && plan.m_places.empty( );

			// applied, the rows and binds are there; Undo puts them back.
			const setting_id_t divider = bench->m_config.find( "viewsnap_divider" );
			applied_t          result;
			std::string        error;

			const bool undo = apply_plan( plan, bench->targets( ), result, error ) &&
			                  bench->m_game.m_binds[ settings::key_named( "V" ) ] == "p2sr_snap next" &&
			                  bench->m_config.saved( divider ) == 400.0 && undo_import( bench->targets( ), error ) &&
			                  bench->m_game.m_binds[ settings::key_named( "V" ) ] == "viewsnap_next" &&
			                  bench->m_config.saved( divider ) == 500.0;
			if( !( binds && settings && undo ) )
				dump( plan );

			return binds && settings && undo;
		}

		// the action remaps the wheel up to jump, held or toggled as mode says.
		bool remaps( const action_plan_t* action, custom_actions::mode_t mode ) {
			return action && action->m_action.m_mode == mode && action->m_action.m_steps.size( ) == 1 &&
			       action->m_action.m_steps[ 0 ].m_kind == step_kind_t::key_remap &&
			       action->m_action.m_steps[ 0 ].m_row == "MWHEELUP" &&
			       action->m_action.m_steps[ 0 ].m_value == "+jump";
		}

		// an alias that rebinds a key while held or switched on is a custom
		// action that remaps it; one that leaves the key on another bind isn't.
		bool test_rebind_aliases( ) {
			auto bench = make_bench( );
			if( !bench )
				return false;

			const plan_t plan = bench->plan( "rebind" );

			// held and toggled rebinds are remaps; one onto another bind isn't.
			const bool result = remaps( action_of( plan, "jumpscript" ), custom_actions::mode_t::hold ) &&
			                    remaps( action_of( plan, "wheeljump" ), custom_actions::mode_t::toggle ) &&
			                    !action_of( plan, "+stuck" ) && skipped( plan, "+stuck" ) &&
			                    bound( plan, "MOUSE4", "+p2sr_action 7" ) && bound( plan, "J", "+p2sr_action 7" ) &&
			                    !bind_of( plan, "MWHEELUP" );
			if( !result )
				dump( plan );

			return result;
		}

		// Slow walk is a key held on Keys & mouse. srconfigs' hold comes
		// over as that key with its speed; its switch, and an alias that
		// switches the speeds, come over as the held key, and the review says so.
		bool test_slow_walk_import( ) {
			// srconfigs' held key and its switch.
			auto bench = make_bench( );
			if( !bench )
				return false;

			bench->m_game.m_binds[ settings::key_named( "Z" ) ] = "+slowwalk 50";
			bench->m_game.m_binds[ settings::key_named( "C" ) ] = "slowwalk_toggle";
			const plan_t         plan                           = bench->plan( "srconfigs" );
			const bind_change_t* held                           = bind_of( plan, "Z" );
			const bind_change_t* switched                       = bind_of( plan, "C" );
			const bool           srconfigs                      = bound( plan, "Z", "+p2sr_hold slow_walk" ) &&
			                       bound( plan, "C", "+p2sr_hold slow_walk" ) &&
			                       held->m_what == "Slow walk \xC2\xB7 On while held" &&
			                       switched->m_what.find( "no switch" ) != std::string::npos &&
			                       changed( plan, "slow_walk_speed", "50" ) && !setting_of( plan, "slow_walk" );

			const plan_t game  = bench->plan( "game" );
			const bool   alias = bound( game, "K", "+p2sr_hold slow_walk" ) &&
			                   bind_of( game, "K" )->m_what.find( "no switch" ) != std::string::npos;

			const bool result = srconfigs && alias;
			if( !result ) {
				dump( plan );
				dump( game );
			}

			return result;
		}

		// a bind through srconfigs' cm_only is a custom action that works only in challenge mode.
		bool test_cm_only_bind( ) {
			auto bench = make_bench( );
			if( !bench )
				return false;

			bench->m_game.m_binds[ settings::key_named( "J" ) ] = "cm_only fullbright_toggle";
			const plan_t plan                                   = bench->plan( "srconfigs" );

			// the key runs the action, and the action keeps the place.
			const action_plan_t* fullbright = action_of( plan, "Fullbright" );
			const bool           result     = own_key( plan, "J" ) && fullbright &&
			                    fullbright->m_action.m_place.m_where == settings::only_in::challenge_mode;
			if( !result )
				dump( plan );

			return result;
		}

		// the plan has one action on Duck, held, only in where.
		bool ducks_only_in( const plan_t& plan, settings::condition_t where ) {
			const action_plan_t* duck = action_of( plan, "Duck" );
			return duck && plan.m_actions.size( ) == 1 && duck->m_action.m_place.m_where == where &&
			       duck->m_action.m_mode == custom_actions::mode_t::press && duck->m_action.m_steps.size( ) == 1 &&
			       duck->m_action.m_steps[ 0 ].m_row == "+duck";
		}

		// a game action behind srconfigs' cm_only and its kind is a custom action for that place, nested ones for both.
		bool test_only_in_game_actions( ) {
			namespace only_in = settings::only_in;

			struct case_t {
				const char*           m_bind;
				settings::condition_t m_where;
			};

			constexpr case_t cases[]{
			    { "+cm_only duck", only_in::challenge_mode },
			    { "cm_only +duck", only_in::challenge_mode },
			    { "+non_cm_only duck", only_in::fullgame },
			    { "+cat_only coop_cm duck", only_in::challenge_mode | only_in::coop },
			    { "cm_only cat_only coop_cm +duck", only_in::challenge_mode | only_in::coop },
			};

			bool result = true;

			for( const case_t& each : cases ) {
				auto bench = make_bench( );
				if( !bench )
					return false;

				bench->m_game.m_binds[ settings::key_named( "J" ) ] = each.m_bind;
				const plan_t plan                                   = bench->plan( "srconfigs" );

				if( own_key( plan, "J" ) && ducks_only_in( plan, each.m_where ) )
					continue;

				std::printf( "\n  %s", each.m_bind );
				dump( plan );
				result = false;
			}

			return result;
		}

		// what a place can't hold is listed, never dropped.
		bool test_only_in_left_out( ) {
			bool result = true;

			for( const char* bind : { "cm_only say hi", "+cm_only \"duck; use\"", "+non_cat_only fullgame duck",
			                          "+cat_only workshop duck", "+cm_only" } ) {
				auto bench = make_bench( );
				if( !bench )
					return false;

				bench->m_game.m_binds[ settings::key_named( "J" ) ] = bind;
				const plan_t plan                                   = bench->plan( "srconfigs" );

				if( !bind_of( plan, "J" ) && skipped( plan, bind ) )
					continue;

				std::printf( "\n  %s", bind );
				dump( plan );
				result = false;
			}

			return result;
		}

		// the plan has an action that restarts in challenge mode only, worded for people.
		bool restarts_in_cm( const plan_t& plan ) {
			const action_plan_t* restart = action_of( plan, "Restart" );
			return restart && restart->m_action.m_place.m_where == settings::only_in::challenge_mode &&
			       restart->m_action.m_mode == custom_actions::mode_t::press &&
			       restart->m_action.m_steps.size( ) == 1 && restart->m_action.m_steps[ 0 ].m_row == "p2sr_restart" &&
			       restart->m_summary.find( "p2sr_" ) == std::string::npos;
		}

		// every way runners bind a restart is the client's Restart, once on a key; what only looks like one stays.
		bool test_restart_binds( ) {
			auto bench = make_bench( );
			if( !bench )
				return false;

			const plan_t plan = bench->plan( "restart" );

			// the command by itself, and beside others.
			const bool commands = bound( plan, "A", "p2sr_restart" ) && bound( plan, "B", "p2sr_restart" ) &&
			                      bind_of( plan, "B" )->m_what == "Restart" &&
			                      bound( plan, "C", "say again; p2sr_restart" ) &&
			                      bind_of( plan, "C" )->m_what == "Restart";

			// inside the player's aliases and functions, their own do_reset among them.
			const bool aliases = bound( plan, "D", "sv_cheats 0; p2sr_restart" ) &&
			                     bound( plan, "E", "sv_cheats 0; p2sr_restart" ) &&
			                     bound( plan, "F", "p2sr_restart" ) && bound( plan, "G", "p2sr_restart" ) &&
			                     bound( plan, "H", "p2sr_restart" );

			// the timescale's own switch, whose speed goes to the client's row.
			const bool timescale = bound( plan, "N", "p2sr_timescale" ) &&
			                       changed( plan, "practice_timescale", "0.25" );

			// in challenge mode only; J asks for it twice.
			const bool places = restarts_in_cm( plan ) && own_key( plan, "I" ) && own_key( plan, "J" ) &&
			                    !skipped( plan, "Key J" );

			const bool others = !bind_of( plan, "K" ) && !bind_of( plan, "L" ) && !bind_of( plan, "M" );

			if( !( commands && aliases && timescale && places && others ) )
				dump( plan );

			return commands && aliases && timescale && places && others;
		}

		// srconfigs' cm_only do_reset restarts in challenge mode only, as its README binds it, also when none of
		// srconfigs' files were read.
		bool test_cm_only_restart( ) {
			for( const char* folder : { "srconfigs", "game" } ) {
				auto bench = make_bench( );
				if( !bench )
					return false;

				bench->m_game.m_binds[ settings::key_named( "R" ) ] = "cm_only do_reset; cat_only amc stopvideos";
				const plan_t plan                                   = bench->plan( folder );

				// the other command stays on the key.
				const bind_change_t* bind = bind_of( plan, "R" );
				const bool           rest = bind && bind->m_own_key && bind_text( *bind, 7 ) == "cat_only amc stopvideos" &&
				                  skipped( plan, "cat_only amc stopvideos" );

				if( !rest || !restarts_in_cm( plan ) ) {
					std::printf( "\n  %s", folder );
					dump( plan );
					return false;
				}
			}

			return true;
		}

		// the game's and SAR's commands the client has its own for.
		bool test_client_commands( ) {
			struct case_t {
				const char* m_bind;
				const char* m_becomes;  // null: it stays
			};

			constexpr case_t cases[]{
			    { "restart", "p2sr_restart" },
			    { "sar_teleport_setpos", "p2sr_mark" },
			    { "sar_teleport", "p2sr_goto" },
			    { "sar_chat", "say" },
			    { "incrementvar in_forceuser 0 1 1", "p2sr_switch_robot" },
			    { "toggle in_forceuser", "p2sr_switch_robot" },
			    { "toggle host_timescale 1 0.25", "p2sr_timescale" },
			    { "toggle cl_fov 90 110", "p2sr_setting_switch cl_fov 90 110" },
			    { "toggle sar_disable_weapon_sway", "p2sr_toggle feature_no_weapon_sway" },
			    { "toggle host_timescale 0.5 0.25", nullptr },
			    { "toggle sv_cheats", nullptr },
			    { "toggle sar_hud_velocity", nullptr },
			    { "sar_teleport noportals", nullptr },
			};

			for( const case_t& each : cases ) {
				auto bench = make_bench( );
				if( !bench )
					return false;

				bench->m_game.m_binds[ settings::key_named( "R" ) ] = each.m_bind;
				const plan_t plan                                   = bench->plan( "game" );

				if( !( each.m_becomes ? bound( plan, "R", each.m_becomes ) : !bind_of( plan, "R" ) ) ) {
					std::printf( "\n  %s", each.m_bind );
					dump( plan );
					return false;
				}
			}

			return true;
		}

		// the import names a command as its row on Keys & mouse does.
		bool test_client_key_labels( ) {
			auto bench = make_bench( );
			if( !bench )
				return false;

			std::map< std::string, std::string > labels;
			for( const auto& row : bench->m_options.key_commands( ) )
				labels[ row.m_command ] = row.m_label;

			for( const auto& key : client_keys ) {
				if( labels[ key.m_command ] != key.m_label ) {
					std::printf( "\n  %s isn't called %s\n", key.m_command, key.m_label );
					return false;
				}
			}

			return true;
		}

		// an alias that asks where you play is left out with why, never imported as if it worked everywhere.
		bool test_places_in_aliases( ) {
			auto bench = make_bench( );
			if( !bench )
				return false;

			const plan_t plan = bench->plan( "places" );

			const bool left_out = !bind_of( plan, "Z" ) && skipped( plan, "+fullgame_duck" ) && !bind_of( plan, "X" ) &&
			                      skipped( plan, "coop_text" ) && !bind_of( plan, "V" ) && skipped( plan, "greet" );

			const bool nested = own_key( plan, "N" ) &&
			                    ducks_only_in( plan, settings::only_in::challenge_mode | settings::only_in::coop );

			if( !( left_out && nested ) )
				dump( plan );

			return left_out && nested;
		}

		// a cfg written by hand: its binds, settings, actions and what is left out.
		bool test_handmade( ) {
			auto bench = make_bench( );
			if( !bench )
				return false;

			const plan_t plan = bench->plan( "handmade" );

			// the binds, and the one custom action.
			const action_plan_t* crouch = action_of( plan, "Duck" );
			const bool           binds  = bound( plan, "F", "p2sr_toggle fullbright" ) &&
			                   bound( plan, "SHIFT", "+p2sr_hold slow_walk" ) &&
			                   bound( plan, "V", "p2sr_setting_switch cl_fov 90 110" ) &&
			                   bound( plan, "MWHEELUP", "+jump" ) && bound( plan, "MWHEELDOWN", "+jump" ) &&
			                   own_key( plan, "C" ) && !bind_of( plan, "E" ) && !bind_of( plan, "Q" ) &&
			                   !bind_of( plan, "H" ) && skipped( plan, "sar_hud_velocity 0" );
			const bool action = plan.m_actions.size( ) == 1 && crouch == &plan.m_actions[ 0 ] &&
			                    crouch->m_action.m_place.m_where == settings::only_in::challenge_mode &&
			                    crouch->m_action.m_steps.size( ) == 1 &&
			                    crouch->m_action.m_steps[ 0 ].m_kind == step_kind_t::game_action;

			// the file re-binds its keys at every start: the review says the client keeps the import's.
			const bool note =
			    bind_of( plan, "F" ) && bind_of( plan, "F" )->m_file == "binds.cfg" && plan.m_notes.size( ) == 1 &&
			    plan.m_notes[ 0 ] ==
			        "binds.cfg sets these keys at every start; the client keeps your imported binds over it.";

			const bool settings = changed( plan, "feature_prevent_ehm", "1" ) &&
			                      changed( plan, "feature_no_viewmodel_shadow", "1" ) &&
			                      changed( plan, "fullbright_brightness", "0.2" ) &&
			                      changed( plan, "slow_walk_speed", "90" ) &&
			                      !setting_of( plan, "feature_no_weapon_sway" ) && !setting_of( plan, "sensitivity" ) &&
			                      !setting_of( plan, "fps_max" ) && plan.m_kept == 2 &&
			                      skipped( plan, "sar_hud_velocity 1" ) && skipped( plan, "sar_ghost_enable" );

			// sar_on_load: the FPS cap on one map (its kept setting), the
			// shadows' value on two maps, weapon sway on only in challenge mode
			// (off elsewhere), the shadows in coop's full game (amc).
			const bool rules =
			    plan.m_places.size( ) == 4 && plan.m_places[ 0 ].m_step.m_row == "game_options.fps_max" &&
			    plan.m_places[ 0 ].m_step.m_value == "60" &&
			    plan.m_places[ 0 ].m_place.m_maps == std::vector< std::string >{ "sp_a2_bts6" } &&
			    !plan.m_places[ 0 ].m_normal_off && plan.m_places[ 1 ].m_step.m_row == "feature_no_viewmodel_shadow" &&
			    plan.m_places[ 1 ].m_step.m_value == "0" &&
			    plan.m_places[ 1 ].m_place.m_where == settings::only_in::anywhere &&
			    plan.m_places[ 1 ].m_place.m_maps == std::vector< std::string >{ "sp_a2_bts6", "sp_a2_bts5" } &&
			    !plan.m_places[ 1 ].m_normal_off && plan.m_places[ 2 ].m_step.m_row == "feature_no_weapon_sway" &&
			    plan.m_places[ 2 ].m_step.m_value == "1" &&
			    plan.m_places[ 2 ].m_place.m_where == settings::only_in::challenge_mode &&
			    plan.m_places[ 2 ].m_place.m_maps.empty( ) && plan.m_places[ 2 ].m_normal_off &&
			    plan.m_places[ 3 ].m_step.m_row == "feature_no_viewmodel_shadow" &&
			    plan.m_places[ 3 ].m_place.m_where == ( settings::only_in::coop | settings::only_in::fullgame ) &&
			    !skipped( plan, "fps_max 60" );

			const bool trigger_sets = plan.m_triggers.size( ) == 1 && plan.m_triggers[ 0 ].m_name == "Container" &&
			                          plan.m_triggers[ 0 ].m_rules.size( ) == 2;
			if( !( binds && action && note && settings && rules && trigger_sets ) )
				dump( plan );

			return binds && action && note && settings && rules && trigger_sets;
		}

		// files that run each other are read once.
		bool test_exec_cycle( ) {
			// every file of a folder that runs itself in a loop.
			auto bench = make_bench( );
			if( !bench )
				return false;

			const plan_t plan = bench->plan( "cycle", true );

			// every file once; the loop and the missing file listed; config.cfg never read.
			bool loop = false;

			for( const skip_t& skip : plan.m_skipped )
				loop = loop || ( skip.m_what == "exec a.cfg" && skip.m_reason.find( "loop" ) != std::string::npos );

			const bool files = plan.m_files.size( ) >= 4 && loop && skipped( plan, "exec gone.cfg" ) &&
			                   !skipped( plan, "missing" );
			const bool settings = changed( plan, "feature_no_focus_sleep", "1" ) &&
			                      skipped( plan, "sar_always_transmit_heavy_ents" ) &&
			                      !setting_of( plan, "feature_prevent_ehm" );

			// practice.cfg, which the player runs by hand, is read once chosen
			// and not by default: only autoexec.cfg starts chosen.
			const bool by_hand = bound( plan, "X", "+duck" ) && !bound( bench->plan( "cycle" ), "X", "+duck" );
			if( !( files && settings && by_hand ) )
				dump( plan );

			return files && settings && by_hand;
		}

		// every SAR cvar the client has a row for, each to its row's value:
		// a setting or a game option, a number kept in its row's range, a
		// choice value by value.
		bool test_every_cvar( ) {
			auto bench = make_bench( );
			if( !bench )
				return false;

			// the client blocks all of a demo's commands by default; a player turned it off.
			bool         passed = bench->m_config.set_text( bench->m_config.find( "demo_commands_block" ), "off" );
			const plan_t plan   = bench->plan( "every" );

			const setting_change_t* fov     = setting_of( plan, "cl_fov" );
			const bool              options = fov && fov->m_step.m_kind == step_kind_t::option && fov->m_step.m_value == "110" &&
			                     changed( plan, "cl_viewmodelfov", "90" );
			const bool rows =
			    changed( plan, "feature_prevent_ehm", "1" ) && changed( plan, "feature_no_focus_sleep", "1" ) &&
			    changed( plan, "feature_keep_steam_logon", "0" ) && changed( plan, "feature_no_weapon_sway", "1" ) &&
			    changed( plan, "feature_no_viewmodel_shadow", "1" ) &&
			    changed( plan, "feature_frametime_uncap", "0" ) && changed( plan, "performance_loading", "0" ) &&
			    changed( plan, "feature_auto_demos", "0" ) && changed( plan, "demo_commands_block", "all" ) &&
			    changed( plan, "feature_no_minor_angle_decay", "0" ) &&
			    changed( plan, "feature_no_small_angle_decay", "0" ) && plan.m_settings.size( ) == 13;
			const bool skips = skipped( plan, "cl_crosshairsize 4" ) && skipped( plan, "cl_crosshairalpha 128" ) &&
			                   skipped( plan, "sar_crosshair_mode 1" ) && skipped( plan, "sar_hud_position 1" ) &&
			                   skipped( plan, "sar_tas_playback_rate 2" ) && skipped( plan, "sar_patch_bhop 1" ) &&
			                   plan.m_kept == 0;

			// the values that set nothing, and the kinds on their own.
			const row_range_t fov_range{ 45.0, 140.0, true };
			std::string       value;
			const bool        kinds =
			    !sar_cvar_value( *find_sar_cvar( "sar_force_fov" ), "0", fov_range, value ) &&
			    sar_cvar_value( *find_sar_cvar( "sar_force_fov" ), "120.4", fov_range, value ) && value == "120" &&
			    sar_cvar_value( *find_sar_cvar( "sar_force_fov" ), "20", fov_range, value ) && value == "45" &&
			    sar_cvar_value( *find_sar_cvar( "sar_demo_blacklist_all" ), "1", { }, value ) && value == "all" &&
			    sar_cvar_value( *find_sar_cvar( "sar_fast_load_preset" ), "none", { }, value ) && value == "0" &&
			    // the load delay is a coop session's own, never saved: the import leaves it.
			    find_sar_cvar( "sar_load_delay" )->m_map == value_map_t::skip &&
			    !sar_cvar_value( *find_sar_cvar( "sar_demo_blacklist_all" ), "0", { }, value );

			if( !( passed && options && rows && skips && kinds ) )
				dump( plan );

			return passed && options && rows && skips && kinds;
		}

		// every SAR row names what SAR says it does, and every skip why.
		bool test_cvar_table( ) {
			for( const sar_cvar_t& row : sar_cvars ) {
				const bool skip = row.m_map == value_map_t::skip;

				const bool valid = row.m_source && row.m_source[ 0 ] &&
				                   ( skip ? row.m_note && !row.m_setting : row.m_setting && !row.m_note ) &&
				                   ( row.m_map == value_map_t::choice ) == ( row.m_values != nullptr );
				if( !valid ) {
					std::printf( "\n  %s\n", row.m_cvar );
					return false;
				}
			}

			return true;
		}

		// which files of a game folder are listed, and who runs which.
		bool test_file_list( ) {
			// autoexec.cfg, the files it runs under it (each once, the loop
			// cut), then the file run by hand.
			const std::vector< cfg_file_t > files = find_cfg_files( fixture_path( "fixtures/sar_import/cycle" ) );

			const bool chain = files.size( ) == 4 && files[ 0 ].m_name == "autoexec.cfg" &&
			                   files[ 0 ].m_parent.empty( ) && files[ 1 ].m_name == "a.cfg" &&
			                   files[ 1 ].m_parent == "autoexec.cfg" && files[ 1 ].m_note == "Run by autoexec.cfg" &&
			                   files[ 2 ].m_name == "b.cfg" && files[ 2 ].m_parent == "autoexec.cfg" &&
			                   files[ 2 ].m_runner == "a.cfg" && files[ 2 ].m_note == "Run by a.cfg" &&
			                   files[ 3 ].m_name == "practice.cfg" && files[ 3 ].m_parent.empty( ) &&
			                   files[ 3 ].m_runner.empty( ) && files[ 0 ].m_chosen && !files[ 3 ].m_chosen;
			if( !chain ) {
				for( const cfg_file_t& file : files )
					std::printf( "\n  file %s (%s)", file.m_name.c_str( ), file.m_parent.c_str( ) );

				std::printf( "\n" );
			}

			return chain && game_file( "config.cfg" ) && game_file( "VALVE.RC" ) && !game_file( "extra.cfg" );
		}

		// ---- apply and undo ---------------------------------------------

		// the sar_on_load rules are the rows' values by place, after the row's own; weapon sway is off outside
		// challenge mode.
		bool places_applied( bench_t& bench, const applied_t& result ) {
			const setting_id_t                         shadow  = bench.m_config.find( "feature_no_viewmodel_shadow" );
			const setting_id_t                         sway    = bench.m_config.find( "feature_no_weapon_sway" );
			const setting_id_t                         fps     = bench.m_config.find( "game_options.fps_max" );
			const std::vector< settings::exception_t > shadows = bench.m_rows.places( shadow );
			const std::vector< settings::exception_t > sways   = bench.m_rows.places( sway );
			const std::vector< settings::exception_t > caps    = bench.m_rows.places( fps );

			if( !( result.m_places == 4 && shadows.size( ) == 2 && shadows[ 0 ].m_value == 0.0 &&
			       shadows[ 0 ].m_place.m_maps.size( ) == 2 &&
			       shadows[ 1 ].m_place.m_where == ( settings::only_in::coop | settings::only_in::fullgame ) &&
			       bench.m_config.saved( shadow ) == 1.0 && sways.size( ) == 1 && sways[ 0 ].m_value == 1.0 &&
			       sways[ 0 ].m_place.m_where == settings::only_in::challenge_mode && bench.m_config.saved( sway ) == 0.0 &&
			       caps.size( ) == 1 && caps[ 0 ].m_value == 60.0 ) )
				return false;

			return true;
		}

		// Apply writes the rows and binds, Undo puts them back.
		bool test_apply_undo( ) {
			// a bench with two binds of the player's, and what it looks like before.
			auto bench = make_bench( );
			if( !bench )
				return false;

			bench->m_game.m_binds[ settings::key_named( "F" ) ]        = "impulse 101";
			bench->m_game.m_binds[ settings::key_named( "E" ) ]        = "+use";
			const std::map< std::int32_t, std::string > binds_before   = bench->m_game.m_binds;
			const std::map< std::string, float >        vars_before    = bench->m_game.m_variables;
			const std::string                           config_before  = settings_text( *bench );
			const std::size_t                           actions_before = bench->m_actions.actions( ).size( );
			const std::string                           trigger_file   = triggers::user_path( bench->m_user_data.c_str( ), "sp_a1_intro1" );

			// apply the hand-made plan.
			const plan_t plan = bench->plan( "handmade" );
			applied_t    result;
			std::string  error;
			bool         passed = apply_plan( plan, bench->targets( ), result, error ) && result.m_failed.empty( ) &&
			              can_undo( bench->m_user_data );

			// applied: the binds, a setting, the action and the trigger file are there.
			std::string text;
			passed = passed && bench->m_game.m_binds[ settings::key_named( "F" ) ] == "p2sr_toggle fullbright" &&
			         bench->m_game.m_binds[ sdk::MOUSE_WHEEL_UP ] == "+jump" &&
			         bench->m_config.saved( bench->m_config.find( "feature_prevent_ehm" ) ) == 1.0 &&
			         bench->m_actions.actions( ).size( ) == actions_before + 1 && read_file( trigger_file, text ) &&
			         result.m_binds == plan.m_binds.size( );

			// the action for a place has its key itself.
			passed = passed && bench->m_game.m_binds[ settings::key_named( "C" ) ].empty( ) &&
			         bench->m_actions.actions( ).back( ).m_keys == std::vector< std::int32_t >{ settings::key_named( "C" ) };

			passed = passed && places_applied( *bench, result );

			if( !passed ) {
				for( const std::string& failed : result.m_failed )
					std::printf( "\n  refused: %s", failed.c_str( ) );

				std::printf( "\n  apply: %s\n", error.c_str( ) );
				dump( plan );

				return false;
			}

			const setting_id_t shadow = bench->m_config.find( "feature_no_viewmodel_shadow" );
			const setting_id_t sway   = bench->m_config.find( "feature_no_weapon_sway" );

			// a second import keeps the first's values for Undo, and adds no place twice.
			passed = apply_plan( plan, bench->targets( ), result, error ) && bench->m_rows.places( sway ).size( ) == 1;

			// nor does a key run the actions of both.
			std::size_t on_c{ };
			for( const custom_actions::action_t& action : bench->m_actions.actions( ) )
				on_c += action.m_keys == std::vector< std::int32_t >{ settings::key_named( "C" ) } ? 1 : 0;

			passed = passed && on_c == 1;
			passed = passed && undo_import( bench->targets( ), error ) && !can_undo( bench->m_user_data );

			const bool same = bench->m_game.m_binds == binds_before && bench->m_game.m_variables == vars_before &&
			                  settings_text( *bench ) == config_before &&
			                  bench->m_actions.actions( ).size( ) == actions_before &&
			                  bench->m_rows.places( sway ).empty( ) && bench->m_rows.places( shadow ).empty( ) &&
			                  bench->m_rows.places( bench->m_config.find( "game_options.fps_max" ) ).empty( ) &&
			                  !read_file( trigger_file, text );
			if( !same ) {
				for( const auto& [ code, bind ] : bench->m_game.m_binds )
					std::printf( "\n  bind %s: %s", settings::engine_key_name( code ), bind.c_str( ) );

				std::printf( "\n" );
			}

			return passed && same;
		}

		// a cfg that binds imported keys again at the next start: the client
		// binds them back, leaves a key the player changed since alone, and
		// stops once the import is undone.
		bool test_kept_binds( ) {
			auto bench = make_bench( );
			if( !bench )
				return false;

			const plan_t plan = bench->plan( "handmade" );
			applied_t    result;
			std::string  error;
			bool         passed = apply_plan( plan, bench->targets( ), result, error );

			// one imported bind undone by the game, another changed by the player.
			const std::int32_t   f     = settings::key_named( "F" );
			const std::int32_t   v     = settings::key_named( "V" );
			const import_state_t state = import_state( bench->m_user_data );
			const std::size_t    filed = static_cast< std::size_t >(
                std::count_if( plan.m_binds.begin( ), plan.m_binds.end( ),
			                      []( const bind_change_t& change ) { return !change.m_file.empty( ); } ) );
			bench->m_game.m_binds[ f ] = bind_of( plan, "F" )->m_before;
			bench->m_game.m_binds[ v ] = "echo mine";
			const bool kept            = passed && state.m_undo && state.m_time > 0 && filed > 1 && state.m_keep.size( ) == filed &&
			                  keep_binds( state.m_keep, bench->targets( ) ) == 1 &&
			                  bench->m_game.m_binds[ f ] == "p2sr_toggle fullbright" && bench->m_game.m_binds[ v ] == "echo mine";

			bench->m_game.m_binds[ f ]  = bind_of( plan, "F" )->m_before;
			const bool           undone = undo_import( bench->targets( ), error );
			const import_state_t after  = import_state( bench->m_user_data );

			if( !kept )
				std::printf( "\n  kept %zu of %zu binds\n", state.m_keep.size( ), filed );

			return kept && undone && !after.m_undo && after.m_keep.empty( );
		}

		// ---- the review ------------------------------------------

		// the review over a fixture folder, planned and applied through a
		// bench (none: nothing to plan). There is no window here; the screen
		// plans and binds its lines all the same.
		struct review_t {
			bench_t*        m_bench{ };
			std::string     m_folder;
			Ui              m_ui;
			SarImportScreen m_screen;

			bool start( bench_t* with, const char* fixture ) {
				return start_in( with, fixture_path( ( std::string{ "fixtures/sar_import/" } + fixture ).c_str( ) ) );
			}

			// over a cfg folder the test made.
			bool start( bench_t* with, const TempFolder& cfg ) {
				return start_in( with, cfg.path( ) );
			}

			bool start_in( bench_t* with, const std::string& cfg ) {
				m_bench  = with;
				m_folder = cfg;
				import_sources_t sources;
				sources.m_ui       = &m_ui;
				sources.m_context  = this;
				sources.m_can_pick = false;
				sources.m_folder   = &folder_of;
				sources.m_find     = &find_files;
				sources.m_plan     = &plan_of;
				sources.m_apply    = &apply_of;

				if( !m_screen.install( sources ) )
					return false;

				m_screen.open( );
				return true;
			}

			static std::string folder_of( void* context ) {
				return static_cast< review_t* >( context )->m_folder;
			}

			static std::vector< cfg_file_t > find_files( void* context ) {
				return find_cfg_files( static_cast< review_t* >( context )->m_folder );
			}

			static plan_t plan_of( void* context, const std::vector< cfg_file_t >& files ) {
				auto& self = *static_cast< review_t* >( context );
				return self.m_bench ? self.m_bench->plan( self.m_folder, files ) : plan_t{ };
			}

			static bool apply_of( void* context, const plan_t& plan, applied_t& result, std::string& error ) {
				auto& self = *static_cast< review_t* >( context );
				return self.m_bench && apply_plan( plan, self.m_bench->targets( ), result, error );
			}

			// the lines of a section that show, and whether each has a mark.
			std::size_t shown( section_t section, bool* marked = nullptr ) const {
				std::size_t count = 0;

				for( std::size_t index = 0; index < m_screen.total( section ); ++index ) {
					const review_line_t* line = m_screen.line( section, index );
					if( !line || !line->m_shown )
						continue;

					++count;

					if( marked )
						*marked = *marked && ( std::strstr( line->m_title, "class=\"hit\"" ) ||
						                       std::strstr( line->m_main, "class=\"hit\"" ) ||
						                       std::strstr( line->m_sub, "class=\"hit\"" ) ||
						                       std::strstr( line->m_where, "class=\"hit\"" ) );
				}

				return count;
			}

			std::string count( section_t section ) const {
				return m_screen.section( section ).m_count;
			}
		};

		// the change is V's.
		bool binds_v( const bind_change_t& change ) {
			return change.m_code == settings::key_named( "V" );
		}

		// V's old bind, fov_flip: found without case, marked where it is.
		bool search_marks_old_bind( review_t& review, const plan_t& plan ) {
			const std::size_t binds = plan.m_binds.size( );

			review.m_screen.search( "FOV" );
			bool              marked = true;
			const std::size_t v      = static_cast< std::size_t >(
                std::find_if( plan.m_binds.begin( ), plan.m_binds.end( ), &binds_v ) - plan.m_binds.begin( ) );
			const bool fov = review.m_screen.matches( section_t::binds ) == 1 &&
			                 review.shown( section_t::binds, &marked ) == 1 && marked &&
			                 review.count( section_t::binds ) == "1 / " + std::to_string( binds ) &&
			                 review.m_screen.section( section_t::binds ).m_matched &&
			                 std::strstr( review.m_screen.line( section_t::binds, v )->m_sub,
			                              "Was: <span class=\"hit\">fov</span>_flip" );

			return fov;
		}

		// a file's name: every key binds.cfg binds, and the file with autoexec.cfg, which runs it, open over it.
		bool search_finds_file( review_t& review, const plan_t& plan ) {
			bool marked = true;
			review.m_screen.search( "binds.cfg" );
			const std::size_t from_binds = static_cast< std::size_t >(
			    std::count_if( plan.m_binds.begin( ), plan.m_binds.end( ),
			                   []( const bind_change_t& change ) { return change.m_file == "binds.cfg"; } ) );
			const bool by_file = from_binds > 1 && review.m_screen.matches( section_t::binds ) == from_binds &&
			                     review.shown( section_t::binds, &marked ) == from_binds && marked &&
			                     review.m_screen.matches( section_t::files ) == 1 &&
			                     review.shown( section_t::files ) == 2 &&
			                     review.m_screen.line( section_t::files, 0 )->m_open;

			return by_file;
		}

		// the values by place read as the row's tag does.
		bool places_read( review_t& review ) {
			const review_line_t* cap  = review.m_screen.line( section_t::places, 0 );
			const review_line_t* maps = review.m_screen.line( section_t::places, 1 );
			const review_line_t* cm   = review.m_screen.line( section_t::places, 2 );
			const review_line_t* amc  = review.m_screen.line( section_t::places, 3 );

			const bool places = review.m_screen.total( section_t::places ) == 4 && cap && maps && cm && amc &&
			                    std::strstr( cap->m_main, ": 60" ) && std::strstr( maps->m_main, "2 maps: Off" ) &&
			                    std::strstr( maps->m_sub, "sp_a2_bts6" ) && std::strstr( cm->m_main, "CM: On" ) &&
			                    std::strstr( cm->m_main, "Off elsewhere" ) && cm->m_switch &&
			                    std::strstr( amc->m_main, "Full game" );

			if( !places && cap && maps && cm && amc )
				std::printf( "\n  places: [%s] [%s] [%s] [%s] [%s]", cap->m_main, maps->m_main, maps->m_sub, cm->m_main,
				             amc->m_main );

			return places;
		}

		// one search filters every section and counts its matches, marked;
		// an empty one shows everything again.
		bool test_review_search( ) {
			// the review of the hand-made plan.
			auto     bench = make_bench( );
			review_t review;
			if( !bench )
				return false;

			bool              passed = review.start( bench.get( ), "handmade" );
			const plan_t      plan   = review.m_screen.plan( );
			const std::size_t binds  = plan.m_binds.size( );
			const bool        all    = passed && binds > 2 && review.shown( section_t::binds ) == binds &&
			                 review.count( section_t::binds ) == std::to_string( binds );

			const bool fov     = search_marks_old_bind( review, plan );
			const bool by_file = search_finds_file( review, plan );

			// nothing found: every section counts none and shows none.
			review.m_screen.search( "no such line" );
			bool none = true;

			for( std::size_t section = 0; section < section_count; ++section ) {
				const section_t at = static_cast< section_t >( section );
				none               = none && review.m_screen.matches( at ) == 0 && review.shown( at ) == 0 &&
				       review.count( at ) == "0 / " + std::to_string( review.m_screen.total( at ) );
			}

			review.m_screen.search( "" );
			const bool back = review.shown( section_t::binds ) == binds &&
			                  review.count( section_t::binds ) == std::to_string( binds ) &&
			                  !review.m_screen.section( section_t::binds ).m_matched;

			const bool places = places_read( review );

			if( !( all && fov && by_file && none && back && places ) ) {
				std::printf( "\n  all %d fov %d file %d none %d back %d places %d\n", all, fov, by_file, none, back,
				             places );
				dump( plan );
			}

			return all && fov && by_file && none && back && places;
		}

		// a file another runs follows that one's switch, and unfolds with it.
		bool files_follow_and_unfold( SarImportScreen& screen, const review_line_t& a, const review_line_t& b ) {
			// a file another runs follows that one's switch.
			const bool follows = a.m_follows && !a.m_switch && a.m_on;
			screen.toggle_file( 0 );
			const bool switched = !a.m_on && !b.m_on;
			screen.toggle_file( 0 );

			screen.fold_line( section_t::files, 1 );
			const bool opened = a.m_open && b.m_shown && a.m_folded[ 0 ] == '\0';
			screen.fold_line( section_t::files, 1 );
			const bool closed = !a.m_open && !b.m_shown;

			if( !( follows && switched && opened && closed ) )
				std::printf( "\n  follows %d switched %d opened %d closed %d\n", follows, switched, opened, closed );

			return follows && switched && opened && closed;
		}

		// the keyboard: the first key shows where it is, then moves, switches and unfolds.
		bool keyboard_moves_and_unfolds( SarImportScreen& screen, const review_line_t& top, const review_line_t& a,
		                                 const review_line_t& b ) {
			// the keyboard: the first key shows where it is (Files' heading),
			// Down moves to autoexec.cfg, Space switches it, Right opens a.cfg.
			screen.key( ui_key::down );
			const bool head = screen.section( section_t::files ).m_focused;
			screen.key( ui_key::down );
			screen.key( ui_key::space );
			const bool keyed = !top.m_on && top.m_focused && !screen.section( section_t::files ).m_focused;
			screen.key( ui_key::space );
			screen.key( ui_key::down );
			screen.key( ui_key::right );
			const bool unfolded = top.m_on && a.m_focused && a.m_open && b.m_shown;

			if( !( head && keyed && unfolded ) )
				std::printf( "\n  head %d keyed %d unfolded %d\n", head, keyed, unfolded );

			return head && keyed && unfolded;
		}

		// sections fold and keep it for the session, Skipped starts folded;
		// files sit under the file that runs them, folded past the first
		// level, and a search opens the ones that hold a match.
		bool test_review_folds( ) {
			// a review with no bench.
			review_t review;

			if( !review.start( nullptr, "cycle" ) )
				return false;

			// autoexec.cfg runs a.cfg, which runs b.cfg; practice.cfg is run by hand.
			SarImportScreen&     screen = review.m_screen;
			const review_line_t* top    = screen.line( section_t::files, 0 );
			const review_line_t* a      = screen.line( section_t::files, 1 );
			const review_line_t* b      = screen.line( section_t::files, 2 );

			const review_line_t* hand = screen.line( section_t::files, 3 );
			if( !top || !a || !b || !hand )
				return false;

			const bool sections = screen.section( section_t::files ).m_open &&
			                      screen.section( section_t::binds ).m_open &&
			                      !screen.section( section_t::skipped ).m_open;
			const bool tree = top->m_branch && top->m_open && top->m_depth == 0 && top->m_switch && a->m_depth == 1 &&
			                  a->m_branch && !a->m_open && a->m_shown && std::string{ a->m_folded } == "1 file" &&
			                  b->m_depth == 2 && !b->m_shown && hand->m_depth == 0 && hand->m_shown && hand->m_switch;

			const bool files = files_follow_and_unfold( screen, *a, *b );

			// kept while the screen is open again; a search opens a.cfg to
			// its match and doesn't change what the player folded.
			screen.fold_section( section_t::binds );
			screen.fold_section( section_t::skipped );
			screen.open( );
			const bool kept = !screen.section( section_t::binds ).m_open &&
			                  screen.section( section_t::skipped ).m_open && !a->m_open;
			screen.search( "b.cfg" );
			const bool searched = a->m_open && b->m_shown && top->m_shown && !hand->m_shown &&
			                      review.count( section_t::files ) == "1 / 4";

			// Escape empties the search first.
			screen.key( ui_key::escape );
			const bool after = !a->m_open && !b->m_shown && hand->m_shown && !screen.section( section_t::binds ).m_open;

			const bool keys = keyboard_moves_and_unfolds( screen, *top, *a, *b );

			if( !( sections && tree && kept && searched && after ) )
				std::printf( "\n  sections %d tree %d kept %d searched %d after %d\n", sections, tree, kept, searched,
				             after );

			return sections && tree && files && kept && searched && after && keys;
		}

		// the index of the first line that is says yes to.
		template < typename T, typename F >
		std::int32_t index_where( const std::vector< T >& lines, F is ) {
			return static_cast< std::int32_t >( std::find_if( lines.begin( ), lines.end( ), is ) - lines.begin( ) );
		}

		// the change is F's.
		bool binds_f( const bind_change_t& change ) {
			return change.m_code == settings::key_named( "F" );
		}

		// the change is Prevent EHM's.
		bool sets_prevent_ehm( const setting_change_t& change ) {
			return change.m_step.m_row == "feature_prevent_ehm";
		}

		// the change is a key that starts a custom action.
		bool starts_action( const bind_change_t& change ) {
			return change.m_action >= 0;
		}

		// lines switched off leave what Apply gets; the key that starts a custom action leaves with it.
		bool lines_leave_apply( review_t& review, const plan_t& plan, std::int32_t f, std::int32_t ehm, std::int32_t started ) {
			// F and the setting out: the footer counts follow.
			review.m_screen.toggle_line( section_t::binds, f );
			review.m_screen.toggle_line( section_t::settings, ehm );
			plan_t     chosen = review.m_screen.chosen( );
			const bool out    = chosen.m_binds.size( ) == plan.m_binds.size( ) - 1 && !bind_of( chosen, "F" ) &&
			                 chosen.m_settings.size( ) == plan.m_settings.size( ) - 1 &&
			                 !setting_of( chosen, "feature_prevent_ehm" ) &&
			                 chosen.m_actions.size( ) == plan.m_actions.size( ) &&
			                 !review.m_screen.line( section_t::binds, static_cast< std::size_t >( f ) )->m_on;

			// the custom action out: the key that starts it follows, and its
			// own switch can't put it back alone.
			const std::int32_t action = plan.m_binds[ static_cast< std::size_t >( started ) ].m_action;
			review.m_screen.toggle_line( section_t::actions, action );
			review.m_screen.toggle_line( section_t::binds, started );
			chosen                       = review.m_screen.chosen( );
			const review_line_t* by      = review.m_screen.line( section_t::binds, static_cast< std::size_t >( started ) );
			const bool           follows = chosen.m_actions.size( ) == plan.m_actions.size( ) - 1 &&
			                     chosen.m_binds.size( ) == plan.m_binds.size( ) - 2 && by->m_follows && !by->m_on;
			review.m_screen.toggle_line( section_t::actions, action );
			chosen          = review.m_screen.chosen( );
			const bool back = chosen.m_actions.size( ) == plan.m_actions.size( ) &&
			                  chosen.m_binds.size( ) == plan.m_binds.size( ) - 1 && by->m_on && !by->m_follows;

			if( !( out && follows && back ) ) {
				std::printf( "\n  out %d follows %d back %d\n", out, follows, back );
				dump( chosen );
			}

			return out && follows && back;
		}

		// a line switched off stays out of Apply, and only it: a key whose
		// custom action is left out goes with it. Undo still puts back all
		// that was applied.
		bool test_review_choices( ) {
			// a bench with binds of the player's, and what it looks like before.
			auto bench = make_bench( );
			if( !bench )
				return false;

			bench->m_game.m_binds[ settings::key_named( "F" ) ]       = "impulse 101";
			bench->m_game.m_binds[ settings::key_named( "E" ) ]       = "+use";
			const std::map< std::int32_t, std::string > binds_before  = bench->m_game.m_binds;
			const std::map< std::string, float >        vars_before   = bench->m_game.m_variables;
			const std::string                           config_before = settings_text( *bench );

			const double ehm_before = bench->m_config.saved( bench->m_config.find( "feature_prevent_ehm" ) );
			review_t     review;
			bool         passed = review.start( bench.get( ), "handmade" );

			const plan_t plan = review.m_screen.plan( );
			// the lines to leave out: F's bind, a setting and the key that starts the action.
			const std::int32_t f       = index_where( plan.m_binds, &binds_f );
			const std::int32_t ehm     = index_where( plan.m_settings, &sets_prevent_ehm );
			const std::int32_t started = index_where( plan.m_binds, &starts_action );

			if( !passed || f >= static_cast< std::int32_t >( plan.m_binds.size( ) ) ||
			    ehm >= static_cast< std::int32_t >( plan.m_settings.size( ) ) ||
			    started >= static_cast< std::int32_t >( plan.m_binds.size( ) ) ) {
				dump( plan );
				return false;
			}

			const bool chosen_lines = lines_leave_apply( review, plan, f, ehm, started );

			// applied without them; Undo puts everything back.
			std::string error;
			const bool  applied = review.m_screen.apply( ) &&
			                     bench->m_game.m_binds[ settings::key_named( "F" ) ] == "impulse 101" &&
			                     bench->m_game.m_binds[ sdk::MOUSE_WHEEL_UP ] == "+jump" &&
			                     bench->m_config.saved( bench->m_config.find( "feature_prevent_ehm" ) ) == ehm_before &&
			                     can_undo( bench->m_user_data );

			const bool undone = undo_import( bench->targets( ), error ) && bench->m_game.m_binds == binds_before &&
			                    bench->m_game.m_variables == vars_before && settings_text( *bench ) == config_before;
			if( !( applied && undone ) ) {
				std::printf( "\n  applied %d undone %d: %s\n", applied, undone, error.c_str( ) );
				dump( review.m_screen.chosen( ) );
			}

			return chosen_lines && applied && undone;
		}

		// -- why nothing changes ------------------------------------------

		// the review's footer, and a file's line under its name.
		bool footer_is( const review_t& review, const char* text ) {
			const bool same = std::strcmp( review.m_screen.summary( ), text ) == 0;
			if( !same )
				std::printf( "\n  footer: %s", review.m_screen.summary( ) );

			return same;
		}

		bool file_says( const review_t& review, const char* name, const char* text ) {
			for( std::size_t index = 0; index < review.m_screen.total( section_t::files ); ++index ) {
				const review_line_t* line = review.m_screen.line( section_t::files, index );
				if( !line || std::strcmp( line->m_title, name ) != 0 )
					continue;

				const bool said = std::strstr( line->m_main, text ) != nullptr;
				if( !said )
					std::printf( "\n  %s: %s", name, line->m_main );

				return said;
			}

			return false;
		}

		// a cfg folder of its own with these lines in autoexec.cfg.
		bool review_lines( review_t& review, bench_t& bench, const TempFolder& folder, const char* lines ) {
			if( !write_file( folder.file( "autoexec.cfg" ), lines ) )
				return false;

			return review.start( &bench, folder );
		}

		// the same setup a second time, one the client can't take over, and both in one.
		bool test_why_nothing( ) {
			auto bench = make_bench( );
			if( !bench )
				return false;

			// taken over once, it is all there.
			const TempFolder once{ "sar_once" };
			review_t         twice;
			const bool       first = review_lines( twice, *bench, once, "sar_prevent_ehm 1\n" ) &&
			                   footer_is( twice, "0 key binds \xC2\xB7 1 setting \xC2\xB7 0 custom actions \xC2\xB7 0 trigger sets" ) &&
			                   file_says( twice, "autoexec.cfg", "Runs at every start" ) && twice.m_screen.apply( );
			const bool again = twice.m_screen.open( ) && twice.m_screen.plan( ).empty( ) &&
			                   footer_is( twice, "Nothing to change: the client has all of it already" ) &&
			                   file_says( twice, "autoexec.cfg", "the client has all of it already" );

			// nothing like it in the client: it is one click away, a search or not.
			const TempFolder lost{ "sar_lost" };
			review_t         none;
			const bool       refused = review_lines( none, *bench, lost, "sar_on_flags \"say gg\"\n" ) &&
			                     footer_is( none, "Nothing to change: none of it can come over" ) &&
			                     file_says( none, "autoexec.cfg", "none of it can come over" ) &&
			                     !none.m_screen.section( section_t::skipped ).m_open;

			none.m_screen.search( "nowhere" );
			none.m_screen.show_skipped( );
			const review_line_t* skipped = none.m_screen.line( section_t::skipped, 0 );
			const bool           shown   = none.m_screen.section( section_t::skipped ).m_open && skipped &&
			                   skipped->m_shown && skipped->m_focused;

			// both, and a file with nothing for the client.
			const TempFolder mixed{ "sar_mixed" };
			review_t         both;
			const bool       counted = review_lines( both, *bench, mixed, "sar_prevent_ehm 1\nsar_on_flags \"say gg\"\n" ) &&
			                     footer_is( both, "Nothing to change: 1 already the same, 1 can't come over" );

			const TempFolder plain{ "sar_plain" };
			review_t         other;
			const bool       nothing = review_lines( other, *bench, plain, "cl_fov 90\n" ) &&
			                     footer_is( other, "Nothing to change: nothing in it for the client" );

			other.m_screen.toggle_file( 0 );
			const bool off = footer_is( other, "No file is switched on" );

			return first && again && refused && shown && counted && nothing && off;
		}

		// srconfigs unpacked next to its own folder too: with every file on, the copies change nothing about the plan.
		bool test_loose_copies( ) {
			// a cfg folder with srconfigs, and one with the same and loose copies, with a player's line ends.
			namespace fs = std::filesystem;
			const TempFolder folder{ "sar_copies" };
			const fs::path   cfg{ fs::u8path( folder.path( ) ) };
			std::error_code  error;
			fs::copy( fs::u8path( fixture_path( "fixtures/sar_import/srconfigs" ) ), cfg, fs::copy_options::recursive, error );

			for( const char* name : { "aliases.cfg", "cm_ghost.cfg", "con_filter.cfg", "mkcats.cfg", "srconfigs.cfg", "viewsnap.cfg" } ) {
				std::string text;
				if( !read_file( ( cfg / "srconfigs" / name ).u8string( ), text ) )
					return false;

				// one line end more is still the same file.
				text.insert( text.find( '\n' ), "\r" );
				if( !write_file( folder.file( name ), text ) )
					return false;
			}

			// the words srconfigs gives a player's keys.
			auto bench = make_bench( );
			if( !bench )
				return false;

			bench->m_game.m_binds[ sdk::MOUSE_WHEEL_UP ]        = "+scrollup";
			bench->m_game.m_binds[ settings::key_named( "F" ) ] = "fullbright_toggle";
			bench->m_game.m_binds[ settings::key_named( "G" ) ] = "useswap_toggle";
			bench->m_game.m_binds[ settings::key_named( "V" ) ] = "viewsnap_next";
			const plan_t alone                                  = bench->plan( "srconfigs" );

			// every file on.
			review_t review;
			if( !review.start( bench.get( ), folder ) )
				return false;

			for( std::size_t index = 0; index < review.m_screen.total( section_t::files ); ++index ) {
				const review_line_t* line = review.m_screen.line( section_t::files, index );
				if( line->m_switch && !line->m_on )
					review.m_screen.toggle_file( static_cast< std::int32_t >( index ) );
			}

			const plan_t& plan = review.m_screen.plan( );
			const bool    same = plan.m_binds.size( ) == alone.m_binds.size( ) && bound( plan, "MWHEELUP", "+jump" ) &&
			                  bound( plan, "F", "p2sr_toggle fullbright" ) && bound( plan, "V", "p2sr_snap next" ) &&
			                  action_of( plan, "Use-swap" ) && plan.m_settings.size( ) == alone.m_settings.size( ) &&
			                  plan.m_actions.size( ) == alone.m_actions.size( ) &&
			                  plan.m_skipped.size( ) == alone.m_skipped.size( );
			if( !same ) {
				dump( alone );
				dump( plan );
			}

			const char* own  = "srconfigs' own setup, which the client does itself";
			const bool  told = file_says( review, "aliases.cfg", own ) && file_says( review, "mkcats.cfg", own );

			// taken over, only srconfigs' own part is left.
			const bool done = review.m_screen.apply( ) && review.m_screen.open( ) && review.m_screen.plan( ).empty( ) &&
			                  std::strstr( review.m_screen.summary( ), "Nothing to change: " ) &&
			                  std::strstr( review.m_screen.summary( ), "already the same" ) &&
			                  std::strstr( review.m_screen.summary( ), "the rest is srconfigs' own setup" );
			if( !done )
				std::printf( "\n  footer: %s", review.m_screen.summary( ) );

			return same && told && done;
		}

		constexpr test_t tests[]{
		    { "sar import function expansion", &test_function_expansion },
		    { "sar import conditions", &test_conditions },
		    { "sar import srconfigs", &test_srconfigs },
		    { "sar import cm_only bind", &test_cm_only_bind },
		    { "sar import only in game actions", &test_only_in_game_actions },
		    { "sar import only in left out", &test_only_in_left_out },
		    { "sar import restart binds", &test_restart_binds },
		    { "sar import cm_only restart", &test_cm_only_restart },
		    { "sar import client commands", &test_client_commands },
		    { "sar import client key labels", &test_client_key_labels },
		    { "sar import places in aliases", &test_places_in_aliases },
		    { "sar import hand-made autoexec", &test_handmade },
		    { "sar import rebinding aliases", &test_rebind_aliases },
		    { "sar import slow walk key", &test_slow_walk_import },
		    { "sar import exec cycle", &test_exec_cycle },
		    { "sar import every cvar", &test_every_cvar },
		    { "sar import cvar table", &test_cvar_table },
		    { "sar import file list", &test_file_list },
		    { "sar import apply undo", &test_apply_undo },
		    { "sar import kept binds", &test_kept_binds },
		    { "sar import review search", &test_review_search },
		    { "sar import review folds", &test_review_folds },
		    { "sar import review line choices", &test_review_choices },
		    { "sar import why nothing changes", &test_why_nothing },
		    { "sar import loose srconfigs copies", &test_loose_copies },
		};
	}

	test_table_t sar_import_tests( ) noexcept {
		return make_table( tests );
	}
}
