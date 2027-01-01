#include "client.h"
#include "config.h"
#include "custom_actions/custom_actions.h"
#include "custom_actions/custom_actions_page.h"
#include "custom_actions/step_rows.h"
#include "feature_table.h"
#include "game_options/game_options_model.h"
#include "game_options/portal_funnel.h"
#include "game_options_test_support.h"
#include "report_test_support.h"
#include "settings/feature_settings.h"
#include "settings/row_steps.h"
#include "settings/settings_keys.h"
#include "settings/settings_model.h"
#include "test_support.h"
#include "tests.h"
#include "ui.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <utility>

namespace p2sr::tests {
	namespace {
		using custom_actions::action_bind;
		using custom_actions::action_t;
		using custom_actions::CustomActions;
		using custom_actions::CustomActionsPage;
		using custom_actions::find_row;
		using custom_actions::game_action_count;
		using custom_actions::mode_t;
		using custom_actions::page_sources_t;
		using custom_actions::parse_action_bind;
		using custom_actions::parse_actions;
		using custom_actions::pressed_t;
		using custom_actions::read_step;
		using custom_actions::step_kind_t;
		using custom_actions::step_row_t;
		using custom_actions::step_rows;
		using custom_actions::step_t;
		using custom_actions::stepped_value;
		using custom_actions::targets_t;
		using custom_actions::value_kind_t;
		using custom_actions::value_label;
		using custom_actions::write_step;

		constexpr setting_choice_t colours[]{ { "red", "Red" }, { "blue", "Blue" } };

		// a client in miniature: its config with a few rows and the feature
		// rows, Settings' model behind them, a made-up game's options and
		// binds, and the actions, each step going in as the client's do.
		struct bench_t {
			TempFolder                     m_folder{ "custom_actions" };
			Config                         m_config;
			settings::FeatureSettings      m_rows;
			settings::SettingsModel        m_model{ m_config };
			game_options::GameOptionsModel m_options;
			settings::HeldValues           m_held;
			CustomActions                  m_actions;
			fake_game_t                    m_game;
			std::string                    m_commands;    // the game actions sent, ';' after each
			std::uint32_t                  m_running{ };  // the action the last one was sent for
			std::vector< std::string >     m_runs;        // each run and end, in words
			std::vector< std::string >     m_ready;       // each action that could run from then on, or not any more

			int                   m_remap_changes{ };  // how often the key hook was told a remap came on or went off
			bool                  m_remapping{ };
			settings::here_t      m_here{ };
			run_mode_t            m_mode{ run_mode_t::run };
			settings::condition_t m_possible{ settings::only_in::single_player | settings::only_in::practice };

			// a value as the engine or the setting has it, not as a row shows it.
			static bool read_held( void* context, settings::held_kind_t kind, const char* name, std::string& text ) {
				if( kind == settings::held_kind_t::row )
					return read_target( context, { step_kind_t::setting, name, "" }, text );

				float value{ };
				if( !fake_game_t::read_variable( &static_cast< bench_t* >( context )->m_game, name, value ) )
					return false;

				char number[ 32 ];
				std::snprintf( number, sizeof( number ), "%.3f", value );
				text = number;

				return true;
			}

			// steps read and write as the client does.
			static bool read_target( void* context, const step_t& step, std::string& value ) {
				auto& self = *static_cast< bench_t* >( context );
				return read_step( self.m_config, self.m_options, step, value );
			}

			static bool write_target( void* context, const step_t& step, const char* value ) {
				auto& self = *static_cast< bench_t* >( context );
				return write_step( self.m_config, self.m_model, self.m_options, step, value );
			}

			static bool sent_target( void* context, const step_t& step, std::string& text ) {
				auto& self = *static_cast< bench_t* >( context );
				return custom_actions::sent_text( self.m_config, self.m_options, step, text );
			}

			static bool send_held( void* context, settings::held_kind_t kind, const char* name, const char* text,
			                       bool ) {
				if( kind == settings::held_kind_t::row )
					return write_target( context, { step_kind_t::setting, name, "" }, text );

				auto& self = *static_cast< bench_t* >( context );
				return fake_game_t::run_command( &self.m_game, ( std::string{ name } + " " + text ).c_str( ) );
			}

			// game actions sent are recorded.
			static bool record_command( void* context, const char* command ) {
				auto& self = *static_cast< bench_t* >( context );
				self.m_commands += std::string{ command } + ";";
				self.m_running = self.m_actions.running( );

				return true;
			}

			static void record_run( void* context, const custom_actions::run_t& run ) {
				static_cast< bench_t* >( context )->m_runs.push_back( custom_actions::run_text( run ) );
			}

			static void record_ready( void* context, const custom_actions::ready_action_t& action ) {
				static_cast< bench_t* >( context )->m_ready.push_back( std::to_string( action.m_id ) + " " + action.m_text );
			}

			static const settings::here_t& here_now( void* context ) {
				bench_t& self          = *static_cast< bench_t* >( context );
				self.m_here.m_possible = self.m_possible;

				return self.m_here;
			}

			static void count_remapping( void* context, bool active ) {
				auto& self       = *static_cast< bench_t* >( context );
				self.m_remapping = active;
				++self.m_remap_changes;
			}

			// the rows, the made-up game and the actions, wired as the client wires them.
			bool start( ) {
				m_game.m_variables = { { "cl_fov", 90.0f }, { "sensitivity", 2.0f }, { "volume", 0.5f } };

				// the feature rows: everything available, the mode the bench's.
				settings::FeatureSettings::sources_t sources{ };
				sources.m_context   = this;
				sources.m_apply     = &apply_nothing;
				sources.m_available = &always_available;
				sources.m_mode      = []( void* context ) { return static_cast< bench_t* >( context )->m_mode; };

				// one switch, one number and one choice row of its own.
				if( !m_rows.install( m_config, sources ) )
					return false;

				if( m_config.add( { "test_switch", "client", "HUD", "Test switch", "A switch.",
				                    setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr } ) == invalid_setting )
					return false;

				if( m_config.add( { "test_size", "client", "HUD", "Test size", "A number.",
				                    setting_type_t::integer, 5.0, 0.0, 10.0, nullptr } ) == invalid_setting )
					return false;

				if( m_config.add( { "test_colour", "client", "HUD", "Test colour", "A choice.", setting_type_t::choice,
				                    0.0, 0.0, 0.0, "red", colours, 2 } ) == invalid_setting )
					return false;

				m_rows.rows_added( );
				m_rows.set_context( m_possible, "sp_a1_intro3" );
				m_model.set_row_state( member_callback< &settings::FeatureSettings::row_state >, &m_rows );

				// the made-up game behind the options.
				game_options::sources_t game{ };
				game.m_context  = &m_game;
				game.m_variable = &fake_game_t::read_variable;
				game.m_command  = &fake_game_t::run_command;
				game.m_binding  = &fake_game_t::read_binding;
				game.m_actions  = &m_actions;

				m_options.set_sources( game );
				m_options.refresh( );

				// what a step reads, writes and sends.
				targets_t targets{ };
				targets.m_context = this;
				targets.m_read    = &read_target;
				targets.m_write   = &write_target;
				targets.m_sent    = &sent_target;
				targets.m_held    = &m_held;
				targets.m_command = &record_command;
				targets.m_filter  = &count_remapping;
				targets.m_here    = &here_now;
				targets.m_ran     = &record_run;
				targets.m_ready   = &record_ready;
				m_actions.set_targets( targets );

				return m_held.install( m_config, { this, &read_held, &send_held } ) &&
				       m_actions.install( m_config, m_folder.path( ) );
			}

			bool on( const char* setting ) const {
				return m_config.saved( m_config.find( setting ) ) != 0.0;
			}

			double number( const char* setting ) const {
				return m_config.saved( m_config.find( setting ) );
			}

			~bench_t( ) {
				m_actions.remove( );
				m_rows.remove( );
			}
		};

		// the bench is too big for a test's stack.
		std::unique_ptr< bench_t > make_bench( ) {
			auto bench = std::make_unique< bench_t >( );

			return bench->start( ) ? std::move( bench ) : nullptr;
		}

		bool test_bind_command( ) {
			std::uint32_t id{ };

			// only "+p2sr_action <id above 0>" is an action's bind.
			return action_bind( 3 ) == "+p2sr_action 3" && parse_action_bind( "+p2sr_action 3", id ) && id == 3 &&
			       parse_action_bind( "+p2sr_action 4096", id ) && id == 4096 &&
			       !parse_action_bind( "+p2sr_action 0", id ) && !parse_action_bind( "+p2sr_action 3x", id ) &&
			       !parse_action_bind( "+p2sr_actions 3", id ) && !parse_action_bind( "+p2sr_action", id ) &&
			       !parse_action_bind( "-p2sr_action 3", id ) && !parse_action_bind( nullptr, id );
		}

		// the list round-trips through custom_actions.json, and a rename or a
		// restart keeps an action's id, which its binds name.
		bool test_storage( ) {
			const auto bench = make_bench( );
			if( !bench )
				return false;

			auto& list = bench->m_actions;

			// two actions; a blank name is refused.
			const std::uint32_t zoom = list.add( "FOV \"zoom\"" );
			const std::uint32_t duck = list.add( list.free_name( "New action" ).c_str( ) );

			bool passed = zoom == 1 && duck == 2 && list.free_name( "New action" ) == "New action 2" &&
			              list.add( "   " ) == 0;

			// give them a mode, a condition and steps.
			passed = passed && list.set_mode( zoom, mode_t::hold ) &&
			         list.set_condition( zoom, settings::only_in::coop | settings::only_in::orange ) &&
			         list.add_step( zoom, { step_kind_t::option, "cl_fov", "60" } ) &&
			         list.add_step( zoom, { step_kind_t::setting, "test_colour", "blue" } ) &&
			         list.add_step( duck, { step_kind_t::game_action, "+duck", "ignored" } ) &&
			         list.set_mode( duck, mode_t::toggle );

			// rename trims and refuses empty; a game action keeps no value.
			passed = passed && list.rename( zoom, "  Zoom  " ) && list.find( zoom )->m_name == "Zoom" &&
			         !list.rename( zoom, "" ) && list.find( duck )->m_steps[ 0 ].m_value.empty( );

			// a copy is a new action with the same steps.
			const std::uint32_t copy = list.duplicate( zoom );
			passed                   = passed && copy == 3 && list.find( copy )->m_name == "Zoom copy" &&
			         list.find( copy )->m_steps.size( ) == 2 && list.find( copy )->m_mode == mode_t::hold;

			// deleting the copy leaves the two.
			passed = passed && list.erase( copy ) && !list.find( copy ) && list.actions( ).size( ) == 2;

			// a restart reads the same list from the config.
			CustomActions again;
			passed                = passed && again.install( bench->m_config, bench->m_folder.path( ) );
			const action_t* found = again.find( zoom );
			passed                = passed && again.actions( ).size( ) == 2 && found && found->m_name == "Zoom" &&
			         found->m_mode == mode_t::hold &&
			         found->m_place.m_where == ( settings::only_in::coop | settings::only_in::orange ) &&
			         found->m_steps.size( ) == 2 && found->m_steps[ 1 ].m_kind == step_kind_t::setting &&
			         found->m_steps[ 1 ].m_value == "blue" && again.find( duck )->m_mode == mode_t::toggle;

			// the next new action never takes an id a bind may still name.
			passed = passed && again.add( "Another" ) == 3;
			again.remove( );

			// broken text is no list; an entry it can't read is skipped.
			std::vector< action_t > parsed;
			passed =
			    passed && !parse_actions( "{", parsed ) && parse_actions( "", parsed ) && parsed.empty( ) &&
			    parse_actions(
			        R"([{ "id": 0, "name": "x", "mode": "press" }, { "id": 4, "name": "ok", "mode": "toggle", "steps": [ { "kind": "game_action", "row": "+duck" }, { "kind": "game_action", "row": "+use" } ] }])",
			        parsed ) &&
			    parsed.size( ) == 1 && parsed[ 0 ].m_id == 4 && parsed[ 0 ].m_steps.size( ) == 1;

			return passed;
		}

		// a change made while another program holds the file, which Windows then refuses to replace, gets into it as the
		// client ends.
		bool test_held_file( ) {
			const auto    bench = make_bench( );
			CustomActions again;
			if( !bench )
				return false;

			bool          passed = bench->m_actions.add( "One" ) == 1;
			std::ifstream held{ std::filesystem::u8path( bench->m_folder.file( CustomActions::file_name ) ) };
			passed = passed && held && bench->m_actions.add( "Two" ) == 2;
			held.close( );

			// the next start has both.
			bench->m_actions.remove( );
			passed = passed && again.install( bench->m_config, bench->m_folder.path( ) ) && again.actions( ).size( ) == 2;
			again.remove( );

			return passed;
		}

		// a stored command from before it was renamed is read by the name it has now.
		bool test_renamed_commands( ) {
			std::vector< action_t > parsed;
			const bool              read = parse_actions(
                R"([{ "id": 4, "name": "x", "mode": "press", "steps": [ { "kind": "game_action", "row": "p2sr_practice noclip" }, { "kind": "key_remap", "row": "MWHEELUP", "value": "+jump" }, { "kind": "option", "row": "r_intensity", "value": "1.5" }, { "kind": "setting", "row": "feature_custom_crosshair", "value": "1" }, { "kind": "setting", "row": "feature_custom_crosshair", "value": "0" } ] }])",
                parsed );

			return read && parsed.size( ) == 1 && parsed[ 0 ].m_steps.size( ) == 5 &&
			       parsed[ 0 ].m_steps[ 0 ].m_row == "noclip" && parsed[ 0 ].m_steps[ 1 ].m_value == "+jump" &&
			       parsed[ 0 ].m_steps[ 2 ].m_row == "p2sr_intensity" &&
			       parsed[ 0 ].m_steps[ 3 ].m_row == "feature_crosshair" &&
			       parsed[ 0 ].m_steps[ 4 ].m_row == "feature_custom_crosshair";
		}

		// a list the old setting held moves to the file once, and the setting
		// goes; the next start reads the file and changes nothing.
		bool test_migration( ) {
			TempFolder        folder{ "custom_actions_migration" };
			const std::string file = folder.file( CustomActions::file_name );
			std::string       old_text, before, after;
			Config            config;
			CustomActions     actions;
			bool              passed = read_file( fixture_path( "fixtures/custom_actions/list_setting.txt" ), old_text ) &&
			              actions.install( config, folder.path( ) ) &&
			              config.set_text( config.find( CustomActions::list_setting ), old_text.c_str( ) );

			// the start moves it to the file and clears the setting.
			actions.remove( );
			passed = passed && actions.install( config, folder.path( ) ) && actions.actions( ).size( ) == 2 &&
			         actions.find( 3 ) && actions.find( 3 )->m_steps.size( ) == 2 &&
			         config.text( config.find( CustomActions::list_setting ) )[ 0 ] == '\0' && read_file( file, before ) &&
			         before.find( "\"version\": 2" ) != std::string::npos &&
			         before.find( "\n    {\n" ) != std::string::npos;

			// a second start changes nothing.
			actions.remove( );
			passed = passed && actions.install( config, folder.path( ) ) && actions.actions( ).size( ) == 2 &&
			         read_file( file, after ) && after == before;
			actions.remove( );

			// a file from a newer client is read but never written.
			passed = passed &&
			         write_file( file, R"({ "version": 3, "actions": [ { "id": 1, "name": "x", "mode": "press" } ] })" ) &&
			         actions.install( config, folder.path( ) ) && actions.actions( ).size( ) == 1 &&
			         actions.add( "y" ) == 2 && read_file( file, after ) && after.find( "\"y\"" ) == std::string::npos;
			actions.remove( );

			return passed;
		}

		// the made-up game and rows as the bench starts them.
		bool at_start( bench_t& bench ) {
			return bench.m_game.m_variables[ "cl_fov" ] == 90.0f && bench.m_game.m_variables[ "sensitivity" ] == 2.0f &&
			       !bench.on( "test_switch" ) &&
			       std::strcmp( bench.m_config.text( bench.m_config.find( "test_colour" ) ), "red" ) == 0;
		}

		// every step of the zoom action is in.
		bool applied( bench_t& bench ) {
			return bench.m_game.m_variables[ "cl_fov" ] == 60.0f && bench.m_game.m_variables[ "sensitivity" ] == 1.5f &&
			       bench.on( "test_switch" ) &&
			       std::strcmp( bench.m_config.text( bench.m_config.find( "test_colour" ) ), "blue" ) == 0;
		}

		// press sets the steps once; toggle sets them and puts them back at the next press;
		// hold keeps them while the key is down. a game action follows.
		bool test_modes( ) {
			const auto bench = make_bench( );
			if( !bench )
				return false;

			auto& list = bench->m_actions;

			// an action with a step of each kind.
			const std::uint32_t id = list.add( "Zoom" );
			if( !( list.add_step( id, { step_kind_t::option, "cl_fov", "60" } ) &&
			       list.add_step( id, { step_kind_t::option, "sensitivity", "1.5" } ) &&
			       list.add_step( id, { step_kind_t::setting, "test_switch", "1" } ) &&
			       list.add_step( id, { step_kind_t::setting, "test_colour", "blue" } ) &&
			       list.add_step( id, { step_kind_t::game_action, "+duck", "" } ) ) )
				return false;

			// press: the steps stay after the key comes up; the duck doesn't.
			if( !( at_start( *bench ) && list.press( id, true ) == pressed_t::applied && applied( *bench ) &&
			       list.press( id, false ) == pressed_t::released && applied( *bench ) &&
			       bench->m_commands == "+duck;-duck;" ) )
				return false;

			// toggle: the next press puts back what was there before.
			bench->m_game.m_variables[ "cl_fov" ]      = 90.0f;
			bench->m_game.m_variables[ "sensitivity" ] = 2.0f;
			if( !( bench->m_model.toggle( bench->m_config.find( "test_switch" ) ) &&
			       bench->m_model.set_value( bench->m_config.find( "test_colour" ), "red" ) && at_start( *bench ) ) )
				return false;

			bench->m_commands.clear( );
			if( !( list.set_mode( id, mode_t::toggle ) && list.press( id, true ) == pressed_t::applied &&
			       applied( *bench ) && list.active( id ) && list.press( id, false ) == pressed_t::nothing &&
			       applied( *bench ) && list.press( id, true ) == pressed_t::restored && at_start( *bench ) &&
			       !list.active( id ) && bench->m_commands == "+duck;-duck;" ) )
				return false;

			// hold: on while the key is down, a second key changes nothing.
			bench->m_commands.clear( );
			if( !( list.set_mode( id, mode_t::hold ) && list.press( id, true ) == pressed_t::applied &&
			       applied( *bench ) && list.press( id, true ) == pressed_t::nothing &&
			       list.press( id, false ) == pressed_t::restored && at_start( *bench ) &&
			       list.press( id, false ) == pressed_t::nothing && bench->m_commands == "+duck;-duck;" ) )
				return false;

			// an edit while it is on puts the values back first.
			if( !( list.press( id, true ) == pressed_t::applied && list.remove_step( id, 0 ) &&
			       at_start( *bench ) && !list.active( id ) ) )
				return false;

			// an unknown action does nothing.
			if( list.press( 99, true ) != pressed_t::unknown )
				return false;

			return true;
		}

		bool test_one_game_action( ) {
			const auto bench = make_bench( );
			if( !bench )
				return false;

			auto& list = bench->m_actions;

			// one game action per action, and a row once.
			const std::uint32_t id  = list.add( "Crouch toggle" );
			const char*         why = nullptr;
			if( !( list.add_step( id, { step_kind_t::game_action, "+duck", "" } ) &&
			       !list.add_step( id, { step_kind_t::game_action, "+use", "" }, &why ) &&
			       why == CustomActions::one_game_action && game_action_count( *list.find( id ) ) == 1 ) )
				return false;

			why = nullptr;
			if( !( list.add_step( id, { step_kind_t::option, "cl_fov", "60" } ) &&
			       !list.add_step( id, { step_kind_t::option, "cl_fov", "70" }, &why ) && why == CustomActions::same_row ) )
				return false;

			// with the duck gone, another one fits.
			if( !( list.remove_step( id, 0 ) && list.add_step( id, { step_kind_t::game_action, "+use", "" } ) ) )
				return false;

			// the step picker lists the game's actions, and none of the client's commands.
			const std::vector< step_row_t > rows = step_rows( bench->m_config, bench->m_options );
			const step_row_t*               duck = find_row( rows, step_kind_t::game_action, "+duck" );

			if( !( duck && duck->m_label == "Duck" && !find_row( rows, step_kind_t::game_action, "p2sr_restart" ) &&
			       find_row( rows, step_kind_t::option, "cl_fov" ) &&
			       find_row( rows, step_kind_t::setting, "test_size" ) &&
			       !find_row( rows, step_kind_t::setting, CustomActions::list_setting ) ) )
				return false;

			return true;
		}

		// a step's value stays in its row's range.
		bool steps_stay_in_range( bench_t& bench ) {
			auto& list = bench.m_actions;

			// each value is cut to its row's range.
			const std::uint32_t wide = list.add( "Too wide" );
			if( !( list.add_step( wide, { step_kind_t::option, "cl_fov", "200" } ) &&
			       list.add_step( wide, { step_kind_t::setting, "test_size", "50" } ) &&
			       list.add_step( wide, { step_kind_t::option, "volume", "250" } ) &&
			       list.press( wide, true ) == pressed_t::applied && bench.m_game.m_variables[ "cl_fov" ] == 140.0f &&
			       bench.number( "test_size" ) == 10.0 && bench.m_game.m_variables[ "volume" ] == 1.0f ) )
				return false;

			return true;
		}

		// a practice_only row refuses the step in Run mode.
		bool practice_rows_refuse_in_run_mode( bench_t& bench ) {
			auto& list = bench.m_actions;

			// practice_only: funnel's row refuses in Run mode, and nothing is put back.
			const std::uint32_t funnel = list.add( "Funnel" );

			if( !( feature_info( game_options::PortalFunnel::which( ) ).m_run_status == run_status_t::practice_only &&
			       list.set_mode( funnel, mode_t::toggle ) &&
			       list.add_step( funnel, { step_kind_t::setting, "feature_funnel_into_portals", "0" } ) ) )
				return false;

			const bool funnel_before = bench.on( "feature_funnel_into_portals" );
			if( !( list.press( funnel, true ) == pressed_t::applied &&
			       bench.on( "feature_funnel_into_portals" ) == funnel_before &&
			       list.press( funnel, true ) == pressed_t::restored &&
			       bench.on( "feature_funnel_into_portals" ) == funnel_before ) )
				return false;

			// in Practice mode the same step sets it, and the toggle puts it back.
			bench.m_mode = run_mode_t::practice;

			if( !( list.press( funnel, true ) == pressed_t::applied && !bench.on( "feature_funnel_into_portals" ) &&
			       list.press( funnel, true ) == pressed_t::restored &&
			       bench.on( "feature_funnel_into_portals" ) == funnel_before ) )
				return false;

			bench.m_mode = run_mode_t::run;

			return true;
		}

		// a row off by place still takes the player's own value.
		bool places_stand_in_for_the_step( bench_t& bench ) {
			auto& list = bench.m_actions;

			// a row off by place here (single player): the step sets the
			// player's own value, which the place still stands in for, as by hand.
			const setting_id_t  limited = bench.m_config.find( "test_switch" );
			const std::uint32_t lights  = list.add( "Switch" );
			if( !( bench.m_rows.set_places( limited,
			                                { settings::exception_t{ { settings::only_in::single_player, {} }, 0.0 } } ) &&
			       list.add_step( lights, { step_kind_t::setting, "test_switch", "1" } ) &&
			       list.press( lights, true ) == pressed_t::applied && bench.on( "test_switch" ) &&
			       !bench.m_config.toggle( limited ) ) )
				return false;

			return true;
		}

		// the action's condition decides whether a press acts.
		bool condition_gates_the_press( bench_t& bench ) {
			auto& list = bench.m_actions;

			// the action's own condition: a press outside it does nothing.
			const std::uint32_t coop             = list.add( "Coop zoom" );
			bench.m_game.m_variables[ "cl_fov" ] = 90.0f;
			if( !( list.set_condition( coop, settings::only_in::coop ) &&
			       list.add_step( coop, { step_kind_t::option, "cl_fov", "60" } ) &&
			       list.press( coop, true ) == pressed_t::elsewhere && bench.m_game.m_variables[ "cl_fov" ] == 90.0f ) )
				return false;

			bench.m_possible = settings::only_in::coop | settings::only_in::blue | settings::only_in::practice;
			if( !( list.press( coop, true ) == pressed_t::applied && bench.m_game.m_variables[ "cl_fov" ] == 60.0f ) )
				return false;

			// a hold that came on in coop still ends after the condition stops holding.
			bench.m_game.m_variables[ "cl_fov" ] = 90.0f;

			if( !( list.set_mode( coop, mode_t::hold ) && list.press( coop, true ) == pressed_t::applied &&
			       bench.m_game.m_variables[ "cl_fov" ] == 60.0f ) )
				return false;

			bench.m_possible = settings::only_in::single_player;
			if( !( list.press( coop, false ) == pressed_t::restored && bench.m_game.m_variables[ "cl_fov" ] == 90.0f ) )
				return false;

			return true;
		}

		// a step goes in as the player's own edit: kept in its range, refused
		// by a practice_only row in Run mode, and still under its row's
		// condition; the action's condition decides whether a press acts.
		bool test_rows_rules( ) {
			const auto bench = make_bench( );
			if( !bench )
				return false;

			return steps_stay_in_range( *bench ) && practice_rows_refuse_in_run_mode( *bench ) &&
			       places_stand_in_for_the_step( *bench ) && condition_gates_the_press( *bench );
		}

		// the row of a key in Your keys, or of the option waiting: its label and description.
		std::string row_text( bench_t& bench, const char* label, std::int32_t id_wanted ) {
			for( std::size_t index = 0; index < *bench.m_options.row_count( ); ++index ) {
				const game_options::option_row_t& row = bench.m_options.rows( )[ index ];

				if( !row.m_heading && ( std::strcmp( row.m_label, label ) == 0 || row.m_id == id_wanted ) )
					return std::string{ row.m_label } + "|" + row.m_description;
			}

			return { };
		}

		// Keys & mouse lists each action's keys in Your keys; a key bound
		// there stays on the action through a rename, and an action waiting
		// for its key shows there until it has one.
		bool test_your_keys( ) {
			const auto bench = make_bench( );
			if( !bench )
				return false;

			auto& list = bench->m_actions;

			// one action, not yet bound.
			const std::uint32_t id = list.add( "Zoom" );
			bench->m_options.refresh( );

			// it has an option.
			const std::string command = action_bind( id );
			const std::size_t option  = bench->m_options.find( command.c_str( ) );
			if( option != game_options::GameOptionsModel::custom_action_base )
				return false;

			// waiting for a key shows "Not bound"; the key pressed is bound to the action.
			if( !( row_text( *bench, "F", -2 ).empty( ) && bench->m_options.begin_capture( option ) &&
			       row_text( *bench, "", static_cast< std::int32_t >( option ) ) ==
			           "Not bound|Zoom \xC2\xB7 Custom action" &&
			       bench->m_options.capture_key( settings::key_named( "f" ) ) &&
			       bench->m_game.m_binds[ settings::key_named( "f" ) ] == command &&
			       row_text( *bench, "F", -2 ) == "F|Zoom \xC2\xB7 Custom action" &&
			       bench->m_options.key_labels_of( command.c_str( ) ) == "F" &&
			       bench->m_options.keys_of( command.c_str( ) ) == "f" ) )
				return false;

			// a rename keeps the option and the key.
			if( !list.rename( id, "FOV zoom" ) )
				return false;

			bench->m_options.refresh( );
			if( !( bench->m_options.find( command.c_str( ) ) == option &&
			       row_text( *bench, "F", -2 ) == "F|FOV zoom \xC2\xB7 Custom action" ) )
				return false;

			return true;
		}

		// a percent row's value reads as its row shows it.
		bool percent_label( ) {
			step_row_t volume;
			volume.m_value_kind = value_kind_t::number;
			volume.m_unit       = "%";

			return value_label( volume, "20" ) == "20%";
		}

		bool test_step_values( ) {
			// a number, a choice and a toggle row.
			step_row_t number;
			number.m_value_kind = value_kind_t::number;
			number.m_minimum    = 45.0;
			number.m_maximum    = 140.0;
			number.m_steps      = fixed_steps( 5.0 );
			number.m_whole      = true;
			step_row_t choice;
			choice.m_value_kind = value_kind_t::choice;
			choice.m_choices    = { { "red", "Red" }, { "blue", "Blue" } };
			step_row_t toggle;
			toggle.m_value_kind = value_kind_t::toggle;

			// a row steps by its row's policy (settings/row_steps.h).
			step_row_t sensitivity;
			sensitivity.m_value_kind = value_kind_t::number;
			sensitivity.m_minimum    = 0.01;
			sensitivity.m_maximum    = 20.0;
			sensitivity.m_steps      = settings::row_steps( "sensitivity" );

			// each steps and labels by its kind.
			return stepped_value( number, "90", 1 ) == "95" && stepped_value( number, "140", 1 ) == "140" &&
			       stepped_value( number, "47", -1 ) == "45" && stepped_value( sensitivity, "1", -1 ) == "0.99" &&
			       stepped_value( sensitivity, "2.5", 1 ) == "2.6" && stepped_value( choice, "red", 1 ) == "blue" &&
			       stepped_value( choice, "red", -1 ) == "blue" && stepped_value( toggle, "0", 1 ) == "1" &&
			       value_label( choice, "blue" ) == "Blue" && value_label( toggle, "1" ) == "On" &&
			       value_label( number, "60" ) == "60" && percent_label( );
		}

		// whether exactly these commands were sent; forgets them.
		bool sent( bench_t& bench, const char* expected ) {
			const bool same = bench.m_commands == expected;
			bench.m_commands.clear( );

			return same;
		}

		// one of the player's keys going down or up: whether the actions keep it from the game.
		bool key( bench_t& bench, std::int32_t code, bool pressed ) {
			std::vector< std::uint32_t > ran;
			return bench.m_actions.key_event( code, pressed, ran );
		}

		// off the key is the game's; on, it does the action.
		void remap_takes_the_key( checks_t& expect, bench_t& bench, std::uint32_t id ) {
			auto&              list  = bench.m_actions;
			const std::int32_t wheel = sdk::MOUSE_WHEEL_UP;

			// off: the key is the game's.
			expect( !key( bench, wheel, true ) );
			expect( !key( bench, wheel, false ) );
			expect( !bench.m_remapping );
			expect( sent( bench, "" ) );

			// on: the key does the action, its release lets go of it.
			expect( list.press( id, true ) == pressed_t::applied );
			expect( bench.m_remapping );
			expect( key( bench, wheel, true ) );
			expect( sent( bench, "+jump 112;" ) );
			expect( key( bench, wheel, true ) );
			expect( sent( bench, "" ) );
			expect( key( bench, wheel, false ) );
			expect( sent( bench, "-jump 112;" ) );
			expect( !key( bench, settings::key_named( "k" ), true ) );
			expect( sent( bench, "" ) );
		}

		// the action or the key let go first, each ends what it started.
		void remap_releases_in_any_order( checks_t& expect, bench_t& bench, std::uint32_t id ) {
			auto&              list  = bench.m_actions;
			const std::int32_t wheel = sdk::MOUSE_WHEEL_UP;

			// let go of the action mid-press: the action lets go of its key at once, the key's own release is the
			// game's.
			expect( key( bench, wheel, true ) );
			expect( sent( bench, "+jump 112;" ) );
			expect( list.press( id, false ) == pressed_t::restored );
			expect( sent( bench, "-jump 112;" ) );
			expect( !bench.m_remapping );
			expect( !key( bench, wheel, false ) );
			expect( !key( bench, wheel, true ) );
			expect( sent( bench, "" ) );

			// a key already down when the remap starts still ends its own bind.
			expect( list.press( id, true ) == pressed_t::applied );
			expect( !key( bench, wheel, false ) );
			expect( list.press( id, false ) == pressed_t::restored );
			expect( sent( bench, "" ) );
		}

		// toggle and press mode: how long the remap lasts.
		void remap_lasts_as_its_mode_says( checks_t& expect, bench_t& bench, std::uint32_t id ) {
			auto&              list  = bench.m_actions;
			const std::int32_t wheel = sdk::MOUSE_WHEEL_UP;

			// toggle: on at one press, off at the next.
			expect( list.set_mode( id, mode_t::toggle ) );
			expect( list.press( id, true ) == pressed_t::applied );
			expect( list.press( id, false ) == pressed_t::nothing );
			expect( key( bench, wheel, true ) );
			expect( sent( bench, "+jump 112;" ) );
			expect( list.press( id, true ) == pressed_t::restored );
			expect( sent( bench, "-jump 112;" ) );
			expect( !bench.m_remapping );
			expect( !key( bench, wheel, true ) );

			// each press: the remap lasts as long as the key is down.
			expect( list.set_mode( id, mode_t::press ) );
			expect( list.press( id, true ) == pressed_t::applied );
			expect( key( bench, wheel, true ) );
			expect( sent( bench, "+jump 112;" ) );
			expect( list.press( id, false ) == pressed_t::released );
			expect( sent( bench, "-jump 112;" ) );
			expect( !bench.m_remapping );
		}

		// "Key does...": while the action is on, the key runs the game action
		// and its release lets go, in each mode; a release mid-press lets go.
		bool test_key_remap( ) {
			const auto bench = make_bench( );
			if( !bench )
				return false;

			auto&    list = bench->m_actions;
			checks_t expect;

			// an action that makes the wheel jump.
			const std::uint32_t id = list.add( "Scroll jump" );
			expect( list.set_mode( id, mode_t::hold ) );
			expect( list.add_step( id, { step_kind_t::key_remap, "MWHEELUP", "+jump" } ) );

			// each part goes on from where the one before left the action.
			remap_takes_the_key( expect, *bench, id );
			remap_releases_in_any_order( expect, *bench, id );
			remap_lasts_as_its_mode_says( expect, *bench, id );

			// the hook was told on and off in pairs, and nothing is ever bound.
			expect( bench->m_remap_changes % 2 == 0 );
			expect( !bench->m_remapping );
			expect( bench->m_game.m_binds.empty( ) );

			return expect.m_passed;
		}

		// adds the two remaps and the game action; what is refused and why.
		void remap_steps_are_added( checks_t& expect, bench_t& bench, std::uint32_t id ) {
			auto& list = bench.m_actions;

			const char* why = nullptr;
			expect( list.set_mode( id, mode_t::hold ) );
			expect( list.add_step( id, { step_kind_t::key_remap, "MWHEELUP", "+jump" } ) );
			expect( list.add_step( id, { step_kind_t::key_remap, "MWHEELDOWN", "+duck" } ) );
			expect( list.add_step( id, { step_kind_t::game_action, "+use", "" } ) );
			expect( game_action_count( *list.find( id ) ) == 1 );
			expect( !list.add_step( id, { step_kind_t::game_action, "+duck", "" }, &why ) );
			expect( why == CustomActions::one_game_action );
			expect( !list.add_step( id, { step_kind_t::key_remap, "mwheelup", "+use" }, &why ) );
			expect( why == CustomActions::same_key );
			expect( !list.add_step( id, { step_kind_t::key_remap, "ESCAPE", "+use" }, &why ) );
			expect( why == CustomActions::no_such_key );
			expect( !list.add_step( id, { step_kind_t::key_remap, "nokey", "+use" } ) );
			expect( !list.add_step( id, { step_kind_t::key_remap, "k", "jump" } ) );
			expect( !list.set_step_value( id, 0, "+use" ) );
		}

		// the remaps run beside the game action, and only where the action acts.
		void remap_steps_run( checks_t& expect, bench_t& bench, std::uint32_t id ) {
			auto& list = bench.m_actions;

			expect( list.press( id, true ) == pressed_t::applied );
			expect( key( bench, sdk::MOUSE_WHEEL_UP, true ) );
			expect( key( bench, sdk::MOUSE_WHEEL_DOWN, true ) );
			expect( bench.m_commands == "+use;+jump 112;+duck 113;" );
			bench.m_commands.clear( );
			expect( list.press( id, false ) == pressed_t::restored );
			expect( bench.m_commands == "-jump 112;-duck 113;-use;" );
			expect( !bench.m_remapping );
			bench.m_commands.clear( );

			// not where it acts: no remap at all.
			expect( list.set_condition( id, settings::only_in::coop ) );
			expect( list.press( id, true ) == pressed_t::elsewhere );
			expect( !bench.m_remapping );
			expect( !key( bench, sdk::MOUSE_WHEEL_UP, true ) );
			expect( list.set_condition( id, settings::only_in::anywhere ) );
		}

		// the steps are kept with the list; a step with a key the game doesn't name isn't.
		void remap_steps_are_kept( checks_t& expect, bench_t& bench, std::uint32_t id ) {
			CustomActions again;
			expect( again.install( bench.m_config, bench.m_folder.path( ) ) );
			const action_t* found = again.find( id );
			expect( found && found->m_steps.size( ) == 3 );
			expect( found && found->m_steps[ 0 ].m_kind == step_kind_t::key_remap &&
			        found->m_steps[ 0 ].m_row == "MWHEELUP" && found->m_steps[ 0 ].m_value == "+jump" );
			again.remove( );
			std::vector< action_t > parsed;
			constexpr const char*   text =
			    R"([{ "id": 1, "name": "x", "mode": "hold", "steps": [ { "kind": "key_remap", "row": "nokey", "value": "+jump" }, )"
			    R"({ "kind": "key_remap", "row": "k", "value": "jump" }, { "kind": "key_remap", "row": "k", "value": "+jump" } ] }])";
			expect( parse_actions( text, parsed ) );
			expect( parsed.size( ) == 1 && parsed[ 0 ].m_steps.size( ) == 1 && parsed[ 0 ].m_steps[ 0 ].m_row == "k" );
		}

		// deleting an action that is on lets go of its keys.
		void deleted_action_lets_go( checks_t& expect, bench_t& bench, std::uint32_t id ) {
			auto& list = bench.m_actions;

			expect( list.press( id, true ) == pressed_t::applied );
			expect( key( bench, sdk::MOUSE_WHEEL_DOWN, true ) );
			bench.m_commands.clear( );
			expect( list.erase( id ) );
			expect( bench.m_commands.find( "-duck 113;" ) != std::string::npos );
			expect( !bench.m_remapping );
		}

		// what a toggle sets is held while it is on, and the player's own values come back: with a snap over the
		// same option too, and not over a change of the player's.
		bool test_held_values_go_back( ) {
			const auto bench = make_bench( );
			if( !bench )
				return false;

			CustomActions& list   = bench->m_actions;
			Config&        config = bench->m_config;
			checks_t       expect;

			// a toggle that sets a client row, a game option, and one whose row shows percents.
			const setting_id_t  row = config.find( "test_size" );
			const std::uint32_t id  = list.add( "Aim" );
			expect( list.set_mode( id, mode_t::toggle ) );
			expect( list.add_step( id, { step_kind_t::setting, "test_size", "4" } ) );
			expect( list.add_step( id, { step_kind_t::option, "sensitivity", "1" } ) );
			expect( list.add_step( id, { step_kind_t::option, "volume", "35" } ) );

			const double before = config.saved( row );
			expect( before != 4.0 );
			expect( list.press( id, true ) == pressed_t::applied );
			expect( config.saved( row ) == 4.0 && bench->m_game.m_variables[ "sensitivity" ] == 1.0f );
			expect( bench->m_game.m_variables[ "volume" ] == 0.35f );

			player_cvars_t held;
			bench->m_held.add_held( held );
			expect( held.size( ) == 2 && held[ 0 ].m_name == "sensitivity" && held[ 0 ].m_text == "2.000" );
			expect( held.size( ) == 2 && held[ 1 ].m_name == "volume" && held[ 1 ].m_text == "0.500" );

			// off again.
			expect( list.press( id, true ) == pressed_t::restored );
			expect( config.saved( row ) == before && bench->m_game.m_variables[ "sensitivity" ] == 2.0f );
			expect( bench->m_game.m_variables[ "volume" ] == 0.5f );
			expect( config.text( config.find( settings::HeldValues::record_setting ) )[ 0 ] == '\0' );

			// a change of the player's while it is on stays.
			expect( list.press( id, true ) == pressed_t::applied );
			bench->m_game.m_variables[ "sensitivity" ] = 3.0f;
			expect( config.set_integer( row, 7 ) );
			expect( list.press( id, true ) == pressed_t::restored );
			expect( config.saved( row ) == 7.0 && bench->m_game.m_variables[ "sensitivity" ] == 3.0f );

			return expect.m_passed;
		}

		// custom_actions.json is there but doesn't open: an edit doesn't write over it.
		bool test_locked_file( ) {
			TempFolder        folder{ "custom_actions_locked" };
			const std::string file = folder.file( CustomActions::file_name );
			std::filesystem::create_directories( std::filesystem::u8path( file ) );

			Config        config;
			CustomActions list;

			return list.install( config, folder.path( ) ) && list.add( "New" ) != 0 &&
			       std::filesystem::is_directory( std::filesystem::u8path( file ) );
		}

		// several remaps in one action, beside the action's one game action;
		// a key twice, Escape and an unknown key are refused; where it acts.
		bool test_key_remap_steps( ) {
			const auto bench = make_bench( );
			checks_t   expect;
			if( !bench )
				return false;

			// each part goes on from where the one before left the action.
			const std::uint32_t id = bench->m_actions.add( "Wheel" );
			remap_steps_are_added( expect, *bench, id );
			remap_steps_run( expect, *bench, id );
			remap_steps_are_kept( expect, *bench, id );
			deleted_action_lets_go( expect, *bench, id );

			return expect.m_passed;
		}

		// the page's "Only in" menu ticks the action's saved condition, not Anywhere.
		bool test_page_condition( ) {
			const auto bench = make_bench( );
			if( !bench )
				return false;

			auto& list = bench->m_actions;

			// an action that only works in coop.
			const std::uint32_t id = list.add( "Zoom" );
			if( !list.set_condition( id, settings::only_in::coop ) )
				return false;

			// its page, with the menu open.
			Ui                ui;
			CustomActionsPage page;
			page_sources_t    sources{ };
			sources.m_ui      = &ui;
			sources.m_actions = &list;
			sources.m_rows    = []( void* ) { return std::vector< step_row_t >{ }; };

			if( !page.install( sources ) || !page.edit( 0 ) || !page.open_conditions( ) )
				return false;

			// the labels of the ticked entries.
			std::string ticked;
			for( std::size_t index = 0; index < page.menu( ).count( ); ++index ) {
				const settings::row_menu_item_t& item = page.menu( ).items( )[ index ];
				if( item.m_checked )
					ticked += std::string{ item.m_label } + ";";
			}

			page.remove( );

			return ticked == "Coop;";
		}

		// whether exactly these runs were told; forgets them.
		bool told( bench_t& bench, const std::vector< std::string >& expected ) {
			const std::vector< std::string > runs = std::exchange( bench.m_runs, { } );

			if( runs == expected )
				return true;

			for( const std::string& run : runs )
				std::printf( "  %s\n", run.c_str( ) );

			return false;
		}

		// a demo gets each run with the action as it is then: by its number without a key, with a key, by the client
		// itself, away from its place, and with a step that its row refuses. never its name.
		bool test_runs_in_words( ) {
			const auto bench = make_bench( );
			if( !bench )
				return false;

			auto&    list = bench->m_actions;
			checks_t expect;

			// a toggle, on without a key and off with one.
			const std::uint32_t id = list.add( "PLACEHOLDER" );
			expect( list.set_mode( id, mode_t::toggle ) );
			expect( list.add_step( id, { step_kind_t::option, "cl_fov", "60" } ) );
			expect( list.add_step( id, { step_kind_t::setting, "test_size", "7" } ) );
			expect( list.add_step( id, { step_kind_t::setting, "feature_funnel_into_portals", "0" } ) );
			expect( list.add_step( id, { step_kind_t::game_action, "+duck", "" } ) );
			expect( list.press( id, true ) == pressed_t::applied );
			expect( bench->m_running == id );
			expect( list.running( ) == 0 );
			expect( told( *bench, { "ran, by a command without a key; toggle, anywhere: cl_fov 60 asked for; "
			                        "test_size 7 asked for, now 7; feature_funnel_into_portals 0 refused, now 1; "
			                        "+duck asked for" } ) );

			expect( list.press( id, true, settings::key_named( "f" ) ) == pressed_t::restored );
			expect( told( *bench, { "ended and put the values back, by key f; toggle, anywhere: cl_fov put back; "
			                        "test_size put back, now 5; -duck asked for" } ) );

			// an edit ends it, and the next run has the edited steps.
			expect( list.press( id, true ) == pressed_t::applied );
			bench->m_runs.clear( );
			expect( list.remove_step( id, 2 ) && list.remove_step( id, 0 ) );
			expect( bench->m_runs.size( ) == 1 && bench->m_runs[ 0 ].find( "by the client itself" ) != std::string::npos );
			bench->m_runs.clear( );

			// a remap that isn't at its place, then is.
			const std::uint32_t remap = list.add( "Remap" );
			expect( list.add_step( remap, { step_kind_t::key_remap, "MWHEELUP", "+jump" } ) );
			expect( list.set_condition( remap, settings::only_in::coop ) );
			expect( list.press( remap, true ) == pressed_t::elsewhere );
			bench->m_possible = settings::only_in::coop;
			expect( list.press( remap, true ) == pressed_t::applied );
			expect( key( *bench, sdk::MOUSE_WHEEL_UP, true ) );
			expect( bench->m_running == remap );
			expect( list.press( remap, false ) == pressed_t::released );
			expect( told( *bench, { "didn't run: this isn't its place, by a command without a key; press, only in coop",
			                        "ran, by a command without a key; press, only in coop: key MWHEELUP does +jump",
			                        "ended, by a command without a key; press, only in coop: key MWHEELUP does its own "
			                        "again" } ) );

			return expect.m_passed;
		}

		// -- what a demo has before any press --

		// what became ready, or not any more, since the last time.
		bool became_ready( bench_t& bench, const std::vector< std::string >& expected ) {
			const std::vector< std::string > found = std::exchange( bench.m_ready, { } );

			if( found == expected )
				return true;

			for( const std::string& each : found )
				std::printf( "  %s\n", each.c_str( ) );

			return false;
		}

		// an action that only a command calls, one that takes a key from its bind in coop, and one that runs beside it. the
		// place changes what each key does without a press, and nothing private or without a part in a run is told.
		bool test_ready_actions( ) {
			const auto bench = make_bench( );
			if( !bench )
				return false;

			auto&              list = bench->m_actions;
			const std::int32_t key  = settings::key_named( "f" );
			checks_t           expect;

			expect( list.ready( ).empty( ) );
			expect( states_of( list )[ "custom_actions" ] == "none count=0 actions=none can_run=0" );

			const std::uint32_t direct = list.add( "PLACEHOLDER" );
			expect( list.add_step( direct, { step_kind_t::game_action, "+duck", "" } ) );
			expect( became_ready( *bench, { "1 can run; press, anywhere: +duck" } ) );

			// only for coop, so not yet.
			const std::uint32_t coop = list.add( "PLACEHOLDER too" );
			expect( list.set_condition( coop, settings::only_in::coop ) );
			expect( list.set_mode( coop, mode_t::hold ) );
			expect( list.add_step( coop, { step_kind_t::key_remap, "MWHEELUP", "+jump" } ) );
			expect( list.add_key( coop, key ) );
			expect( became_ready( *bench, { } ) );

			// beside the key's bind, with a row that is the player's own business.
			const std::uint32_t beside = list.add( "Third" );
			expect( list.add_step( beside, { step_kind_t::setting, "test_size", "7" } ) );
			expect( became_ready( *bench, { } ) );
			expect( list.add_step( beside, { step_kind_t::setting, "feature_funnel_into_portals", "0" } ) );
			expect( list.add_step( beside, { step_kind_t::setting, "slow_walk_speed", "30" } ) );
			expect( list.add_key( beside, key ) && list.set_runs_too( beside, true ) );
			bench->m_ready.clear( );

			// the player joins a coop game.
			bench->m_possible = settings::only_in::coop;
			list.place_changed( );
			expect( became_ready( *bench, { "2 can run, by key f instead of its bind; hold, only in coop: "
			                                "key MWHEELUP does +jump" } ) );
			expect( list.ready( ).back( ).m_text == "can run, by key f beside its other job; press, anywhere: "
			                                        "feature_funnel_into_portals 0; slow_walk_speed 30; 1 other step" );

			// ready isn't on.
			expect( states_of( list )[ "custom_actions" ] == "none count=0 actions=none can_run=3" );
			expect( list.press( coop, true ) == pressed_t::applied );
			expect( states_of( list )[ "custom_actions" ] == "active count=1 actions=2 can_run=3" );

			bench->m_possible = settings::only_in::single_player;
			list.place_changed( );
			expect( became_ready( *bench, { "2 can't run here any more" } ) );

			return expect.m_passed;
		}

		// a player's saved actions could run from the client's start on, which is before the demos are there to be told.
		bool test_ready_at_start( ) {
			const TempFolder folder{ "custom_actions_start" };
			const auto       client = std::make_unique< Client >( );

			action_t duck;
			duck.m_id    = 1;
			duck.m_name  = "PLACEHOLDER";
			duck.m_steps = { { step_kind_t::game_action, "+duck", "" } };

			const std::string file    = folder.file( CustomActions::file_name );
			const bool        written = write_file( file, custom_actions::actions_text( { duck } ) );
			const bool        started = written && client->startup( { folder.path( ), false, false } );
			const bool        ready   = client->get< CustomActions >( ).ready( ).size( ) == 1;

			client->shutdown( );
			return started && ready;
		}

		// the newest remap of a key holds. once it ends, the one below it is what the key does, without a press of it.
		bool test_remaps_in_a_state( ) {
			const auto bench = make_bench( );
			if( !bench )
				return false;

			auto&    list = bench->m_actions;
			checks_t expect;

			const char* const does[]{ "+jump", "+duck" };

			for( const char* const action : does ) {
				const std::uint32_t id = list.add( "Remap" );
				expect( list.set_mode( id, mode_t::hold ) );
				expect( list.add_step( id, { step_kind_t::key_remap, "MWHEELUP", action } ) );
				expect( list.press( id, true ) == pressed_t::applied );
			}

			expect( states_of( list )[ "key_remaps" ] == "replacing key=MWHEELUP_does_+duck_by_2 overridden=1 left_out=0" );
			expect( list.press( 2, false ) == pressed_t::restored );
			expect( states_of( list )[ "key_remaps" ] == "replacing key=MWHEELUP_does_+jump_by_1 overridden=0 left_out=0" );
			expect( list.press( 1, false ) == pressed_t::restored );
			expect( states_of( list )[ "key_remaps" ] == "none overridden=0 left_out=0" );

			// more keys than a state has room for: the newest are there, and how many aren't.
			const char* const keys[]{ "a", "b", "c", "d", "e", "f", "g", "h", "i", "j", "k", "l",
			                          "m", "n", "o", "p", "q", "r", "s", "t", "u", "v", "w", "x" };
			std::uint32_t     id{ };

			for( std::size_t index = 0; index < std::size( keys ); ++index ) {
				if( index % CustomActions::max_steps == 0 ) {
					id = list.add( "Many" );
					expect( list.set_mode( id, mode_t::toggle ) );
				}

				expect( list.add_step( id, { step_kind_t::key_remap, keys[ index ], "+jump" } ) );
			}

			expect( list.press( id - 1, true ) == pressed_t::applied && list.press( id, true ) == pressed_t::applied );
			const std::string many = states_of( list )[ "key_remaps" ];
			expect( many.rfind( "replacing key=x_does_+jump_by_4 ", 0 ) == 0 );
			expect( many.find( " overridden=0 left_out=8" ) != std::string::npos );

			return expect.m_passed;
		}

		constexpr test_t tests[]{
		    { "custom actions runs in words", &test_runs_in_words },
		    { "custom actions ready in a demo", &test_ready_actions },
		    { "custom actions ready at the start", &test_ready_at_start },
		    { "custom actions remaps in a demo", &test_remaps_in_a_state },
		    { "custom actions bind command", &test_bind_command },
		    { "custom actions storage", &test_storage },
		    { "custom actions held file", &test_held_file },
		    { "custom actions migration", &test_migration },
		    { "custom actions renamed commands", test_renamed_commands },
		    { "custom actions press toggle hold", &test_modes },
		    { "custom actions one game action", &test_one_game_action },
		    { "custom actions rows rules", &test_rows_rules },
		    { "custom actions your keys", &test_your_keys },
		    { "custom actions step values", &test_step_values },
		    { "custom actions key remap", &test_key_remap },
		    { "custom actions key remap steps", &test_key_remap_steps },
		    { "custom actions held values go back", &test_held_values_go_back },
		    { "custom actions locked file", &test_locked_file },
		    { "custom actions page condition", &test_page_condition },
		};
	}

	const add_tests_t add{ tests };
}
