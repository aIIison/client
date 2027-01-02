#include "bridge/engine_bridge.h"
#include "client_callbacks.h"
#include "config.h"
#include "config_file.h"
#include "fake_game/test_client.h"
#include "files.h"
#include "game_options/game_options_model.h"
#include "game_options/held_keys.h"
#include "game_options/old_keys.h"
#include "game_options_test_support.h"
#include "report.h"
#include "screen_input.h"
#include "settings/ready_binds.h"
#include "settings/settings_keys.h"
#include "settings/settings_model.h"
#include "settings/settings_screen.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		using game_options::bind_table_t;

		using game_options::bound_key_t;

		using game_options::game_restart_bound;

		using game_options::key_commands;

		using game_options::key_source_t;

		using game_options::key_text_t;

		using game_options::max_bind_length;

		using game_options::missing_releases;

		using game_options::move_old_keys;

		using game_options::old_key_t;

		using game_options::old_keys;

		using game_options::old_keys_moved_setting;

		using game_options::owned;

		using game_options::release_key;

		// every key a player binds is a game bind with a row on Keys & mouse, the client's actions too.
		bool test_key_rows( ) {
			options_bench_t   bench;
			FakeGame&         game  = bench.m_game;
			GameOptionsModel& model = bench.m_model;

			game.m_keys[ settings::key_named( "r" ) ] = "p2sr_restart";
			model.refresh( );

			// the client's commands.
			const char* const client[]{ "p2sr_restart", "p2sr_mark",
			                            "p2sr_goto", "p2sr_save",
			                            "p2sr_load", "noclip",
			                            "p2sr_timescale", "p2sr_practice slot_serial",
			                            "p2sr_trigger edit", "p2sr_trigger zone",
			                            "toggleconsole" };
			bool              all = true;

			// each has its row.
			for( const char* command : client )
				all = all && row_with( model, static_cast< std::int32_t >( model.find( command ) ) );

			// every old key setting's command has its row there.
			for( const old_key_t& old : old_keys )
				all = all && row_with( model, static_cast< std::int32_t >( model.find( old.m_command ) ) );

			// a bound one shows its key, with no conflict.
			const bool restart = model.keys_of( "p2sr_restart" ) == "r" && row_of( model, "Restart" ) &&
			                     !row_of( model, "Restart" )->m_conflict;

			return all && restart;
		}

		// Your keys is listed even while no key is bound, its heading's note saying so.
		bool test_keys_section( ) {
			options_bench_t   bench;
			FakeGame&         game  = bench.m_game;
			GameOptionsModel& model = bench.m_model;

			game.m_keys.clear( );
			model.refresh( );
			const option_row_t* heading{ };

			// find the section's heading.
			for( std::size_t index = 0; index < *model.row_count( ); ++index ) {
				const option_row_t& row = model.rows( )[ index ];
				if( row.m_heading && std::strcmp( row.m_label, GameOptionsModel::keys_section ) == 0 )
					heading = &row;
			}

			// an empty section says so.
			const bool empty = heading && std::strcmp( heading->m_note, GameOptionsModel::no_keys ) == 0;

			// a bind picked from a row's menu waits there for its key.
			const std::size_t   added   = model.add_setting_bind( "+p2sr_hold feature_hud" );
			const option_row_t* waiting = row_with( model, static_cast< std::int32_t >( added ) );

			// it is listed as Not bound, and takes the key pressed.
			const bool listed =
			    added != GameOptionsModel::no_option && waiting && std::strcmp( waiting->m_label, "Not bound" ) == 0 &&
			    waiting->m_kind == static_cast< std::int32_t >( option_kind_t::bound ) &&
			    model.begin_capture( added ) && row_with( model, static_cast< std::int32_t >( added ) )->m_capturing &&
			    model.capture_key( settings::key_named( "k" ) ) &&
			    !row_with( model, static_cast< std::int32_t >( added ) ) && row_of( model, "K" ) &&
			    std::strcmp( row_of( model, "K" )->m_description, "feature_hud: on while held \xC2\xB7 HUD" ) == 0;
			if( !( empty && listed ) )
				std::printf( "\n  empty=%d listed=%d\n", empty, listed );

			return empty && listed;
		}

		void bind_key( bind_table_t& binds, const char* key, const char* command ) {
			copy_text( binds.m_commands[ static_cast< std::size_t >( settings::key_named( key ) ) ].data( ),
			           max_bind_length, command );
		}

		// binds of every sort.
		void bind_every_sort( bind_table_t& binds ) {
			bind_key( binds, "SPACE", "+jump" );
			bind_key( binds, "w", "+forward; +remote_view" );
			bind_key( binds, "g", "p2sr_toggle fullbright" );
			bind_key( binds, "h", "+p2sr_setting_second cl_fov 90 110" );
			bind_key( binds, "c", "+p2sr_action 2" );
			bind_key( binds, "MWHEELUP", "+jump" );
			bind_key( binds, "F5", "jpeg" );
			bind_key( binds, "ALT", "+p2sr_hold slow_walk" );
			bind_key( binds, "1", "+jump; p2sr_toggle fullbright; +p2sr_action 2" );
			bind_key( binds, "`", "toggleconsole" );
			bind_key( binds, "PAUSE", "pause" );
		}

		// an action with a "Key does..." step.
		custom_actions::action_t remap_action( std::uint32_t id, const char* name, const char* key,
		                                       const char* command ) {
			custom_actions::action_t action;
			action.m_id    = id;
			action.m_name  = name;
			action.m_steps = { { custom_actions::step_kind_t::key_remap, key, command } };

			return action;
		}

		// remaps on a bound wheel direction and on a free one.
		std::vector< custom_actions::action_t > wheel_remaps( ) {
			return { remap_action( 2, "Scroll", "MWHEELUP", "+duck" ), remap_action( 3, "Other", "MWHEELDOWN", "+use" ),
			         remap_action( 4, "Third", "MWHEELDOWN", "+duck" ) };
		}

		// the plain words for the commands the client or the game names.
		bool job_text( void*, const std::string& command, key_text_t& named ) {
			// clang-format off: a table.
			const std::map< std::string, std::string > rows{
				                          { "+jump", "Jump" },
				                          { "+forward", "Move forward" },
				                          { "+duck", "Duck" },
				                          { "p2sr_toggle fullbright", "Fullbright: toggle" },
				                          { "+p2sr_setting_second cl_fov 90 110", "Field of view: 110 while held, else 90" },
				                          { "+p2sr_action 2", "Crouch" },
				                          { "+p2sr_hold slow_walk", "Slow walk" },
				                          { "toggleconsole", "Console" } };
			// clang-format on
			const auto found = rows.find( command );
			if( found == rows.end( ) )
				return false;

			named.m_label = found->second;
			named.m_own   = command == "+p2sr_hold slow_walk";
			named.m_where = command == "p2sr_toggle fullbright" ? "Practice" : "";

			return true;
		}

		// a key's entry; null and a line when it isn't listed.
		const bound_key_t* bound_key( const std::vector< bound_key_t >& keys, const char* name ) {
			for( const bound_key_t& found : keys ) {
				if( found.m_code == settings::key_named( name ) )
					return &found;
			}

			std::printf( "\n  no key %s\n", name );
			return nullptr;
		}

		// one entry's name, text and note.
		bool entry_is( const std::vector< bound_key_t >& keys, const char* name, const char* what, const char* note ) {
			const bound_key_t* found = bound_key( keys, name );
			if( found && found->m_what == what && found->m_note == note )
				return true;

			std::printf( "\n  %s: '%s' / '%s'\n", name, found ? found->m_what.c_str( ) : "",
			             found ? found->m_note.c_str( ) : "" );

			return false;
		}

		// one entry per key, its jobs together, the remaps as plain text.
		bool entries_in_words( const std::vector< bound_key_t >& keys ) {
			const bool entries =
			    keys.size( ) == 12 && entry_is( keys, "SPACE", "Jump \xC2\xB7 Keys & mouse", "" ) &&
			    entry_is( keys, "w", "Move forward \xC2\xB7 Keys & mouse, +remote_view \xC2\xB7 Console or cfg",
			              "Both run on each press" ) &&
			    entry_is( keys, "g", "Fullbright: toggle \xC2\xB7 Practice", "" ) &&
			    entry_is( keys, "h", "Field of view: 110 while held, else 90 \xC2\xB7 Settings", "" ) &&
			    entry_is( keys, "c", "Crouch \xC2\xB7 Custom action", "" ) &&
			    entry_is( keys, "F5", "jpeg \xC2\xB7 Console or cfg", "" ) &&
			    entry_is( keys, "ALT", "Slow walk \xC2\xB7 Keys & mouse", "" ) &&
			    entry_is(
			        keys, "1",
			        "Jump \xC2\xB7 Keys & mouse, Fullbright: toggle \xC2\xB7 Practice, Crouch \xC2\xB7 Custom action",
			        "All 3 run on each press" ) &&
			    entry_is( keys, "MWHEELUP", "Jump \xC2\xB7 Keys & mouse; Scroll makes it Duck while on", "" ) &&
			    entry_is( keys, "MWHEELDOWN", "Other makes it +use while on; Third makes it Duck while on",
			              "2 custom actions remap it: the one turned on last wins" );

			return entries;
		}

		// what Go to opens, job by job.
		bool jobs_have_targets( const std::vector< bound_key_t >& keys ) {
			const bound_key_t* fov    = bound_key( keys, "h" );
			const bound_key_t* crouch = bound_key( keys, "c" );
			const bound_key_t* slow   = bound_key( keys, "ALT" );
			const bound_key_t* jpeg   = bound_key( keys, "F5" );
			const bound_key_t* wheel  = bound_key( keys, "MWHEELUP" );
			const bool         jobs   = fov && fov->m_jobs[ 0 ].m_source == key_source_t::setting &&
			                  fov->m_jobs[ 0 ].m_target == "cl_fov" && crouch && crouch->m_jobs[ 0 ].m_action == 2 &&
			                  slow && slow->m_jobs[ 0 ].m_source == key_source_t::game &&
			                  slow->m_jobs[ 0 ].m_target == "+p2sr_hold slow_walk" && jpeg &&
			                  !owned( jpeg->m_jobs[ 0 ] ) && wheel && wheel->m_jobs.size( ) == 2 &&
			                  wheel->m_jobs[ 1 ].m_source == key_source_t::remap && wheel->m_jobs[ 1 ].m_action == 2 &&
			                  owned( wheel->m_jobs[ 1 ] );

			return jobs;
		}

		// letters, digits, named keys (` and Pause among them), the mouse last.
		bool keys_in_order( const std::vector< bound_key_t >& keys ) {
			std::string order;

			// their names in the order listed.
			for( const bound_key_t& found : keys )
				order += std::string{ settings::engine_key_name( found.m_code ) } + " ";

			const bool ordered = order == "c g h w 1 ` SPACE PAUSE ALT F5 MWHEELUP MWHEELDOWN " ||
			                     ( std::printf( "\n  order %s\n", order.c_str( ) ), false );

			return ordered;
		}

		// Your keys lists each bound key once, its jobs in plain words and where each was set up, in the
		// order a player scans the keys. several jobs on one press are a conflict, a remap of it isn't.
		bool test_key_jobs( ) {
			bind_table_t binds;
			bind_every_sort( binds );
			const std::vector< custom_actions::action_t > remaps = wheel_remaps( );

			// the keys as listed.
			const std::vector< bound_key_t > keys = bound_keys( binds, remaps, job_text, nullptr );

			const bool entries = entries_in_words( keys );
			const bool jobs    = jobs_have_targets( keys );
			const bool ordered = keys_in_order( keys );

			return entries && jobs && ordered;
		}

		// a Your keys entry's option by its key.
		std::size_t key_option( const GameOptionsModel& model, const char* key ) {
			for( std::size_t option = GameOptionsModel::key_base; model.bound_key( option ); ++option ) {
				if( model.bound_key( option )->m_code == settings::key_named( key ) )
					return option;
			}

			return GameOptionsModel::no_option;
		}

		// a Your keys entry's Change key moves all its jobs to the key pressed (one undoable edit), Clear takes them
		// all off, a custom action's step with them.
		bool test_key_job_actions( ) {
			options_bench_t                bench;
			FakeGame&                      game    = bench.m_game;
			GameOptionsModel&              model   = bench.m_model;
			custom_actions::CustomActions& actions = bench.m_client.get< custom_actions::CustomActions >( );
			const std::uint32_t            scroll  = actions.add( "Scroll" );
			actions.add_step( scroll, { custom_actions::step_kind_t::key_remap, "MWHEELUP", "+duck" } );

			game.m_keys = { { settings::key_named( "SPACE" ), "+jump" },
			                { settings::key_named( "w" ), "+forward; +use" },
			                { settings::key_named( "e" ), "+attack" },
			                { settings::key_named( "MWHEELUP" ), "+jump" } };
			model.refresh( );

			// the rows: the key, its jobs, the conflict flagged, a remap not.
			const option_row_t* both  = row_of( model, "W" );
			const option_row_t* space = row_of( model, "Space" );
			const option_row_t* wheel = row_of( model, "Wheel Up" );
			const bool          rows =
			    both && both->m_conflict &&
			    std::strcmp( both->m_description, "Move forward, Use \xC2\xB7 Keys & mouse" ) == 0 && both->m_owned &&
			    space && std::strcmp( space->m_description, "Jump \xC2\xB7 Keys & mouse" ) == 0 && !space->m_conflict &&
			    space->m_kind == static_cast< std::int32_t >( option_kind_t::bound ) &&
			    std::strcmp( model.name_of( static_cast< std::size_t >( space->m_id ) ), "SPACE" ) == 0 && wheel &&
			    !wheel->m_conflict &&
			    std::strcmp( wheel->m_description, "Jump \xC2\xB7 Keys & mouse; Scroll makes it Duck while on" ) == 0;

			// Change key moves the key's jobs, keeping what the new key did; Undo moves them back.
			game.m_commands.clear( );
			const bool moved =
			    model.begin_capture( key_option( model, "w" ) ) && model.capture_key( settings::key_named( "e" ) ) &&
			    sent( game ) == "bind \"e\" \"+attack; +forward\";bind \"e\" \"+attack; +forward; +use\";unbind \"w\";" &&
			    game.m_keys[ settings::key_named( "w" ) ].empty( ) && model.can_undo( ) && model.undo( ) &&
			    game.m_keys[ settings::key_named( "w" ) ] == "+forward; +use" &&
			    game.m_keys[ settings::key_named( "e" ) ] == "+attack";

			// clearing Space leaves Jump on Wheel Up; Change key and Clear move and clear the remap too.
			const bool cleared = model.clear_key( key_option( model, "SPACE" ) ) &&
			                     game.m_keys[ settings::key_named( "SPACE" ) ].empty( ) &&
			                     keys_are( model, "+jump", "Wheel Up" ) &&
			                     model.begin_capture( key_option( model, "MWHEELUP" ) ) &&
			                     model.capture_key( settings::key_named( "MWHEELDOWN" ) ) &&
			                     game.m_keys[ settings::key_named( "MWHEELDOWN" ) ] == "+jump" &&
			                     actions.find( scroll )->m_steps[ 0 ].m_row == "MWHEELDOWN" &&
			                     model.clear_key( key_option( model, "MWHEELDOWN" ) ) &&
			                     game.m_keys[ settings::key_named( "MWHEELDOWN" ) ].empty( ) &&
			                     actions.find( scroll )->m_steps.empty( );
			if( !( rows && moved && cleared ) )
				std::printf( "\n  rows=%d moved=%d cleared=%d (%s)\n", rows, moved, cleared, sent( game ).c_str( ) );

			return rows && moved && cleared;
		}

		// adds the HUD's "off while held" bind from its row, and binds it to L.
		bool bind_hud_off_to_l( GameOptionsModel& model ) {
			return model.begin_capture( model.add_setting_bind( "+p2sr_setting_off feature_hud" ) ) &&
			       model.capture_key( settings::key_named( "l" ) ) &&
			       keys_are( model, "+p2sr_setting_off feature_hud", "L" );
		}

		// both binds are listed; the one whose row has a name says it.
		bool setting_binds_listed( const GameOptionsModel& model ) {
			const std::size_t held  = model.find( "+p2sr_hold feature_hud" );
			const bool        shown = model.*g_setting_bind_count == 2 && held >= GameOptionsModel::setting_bind_base &&
			                   keys_are( model, "+p2sr_hold feature_hud", "K" ) &&
			                   keys_are( model, "p2sr_toggle mystery_row", "J" ) && row_of( model, "K" ) &&
			                   std::strcmp( row_of( model, "K" )->m_description, "HUD: on while held \xC2\xB7 HUD" ) ==
			                       0 &&
			                   keys_are( model, "+jump", "J" );

			return shown;
		}

		// one from a row's menu: listed without a key, then bound.
		bool setting_bind_added( FakeGame& game, GameOptionsModel& model ) {
			const std::size_t off   = model.add_setting_bind( "+p2sr_setting_off feature_hud" );
			const bool        added = off != GameOptionsModel::no_option && model.*g_setting_bind_count == 3 &&
			                   keys_are( model, "+p2sr_setting_off feature_hud", "" ) && model.begin_capture( off ) &&
			                   model.capture_key( settings::key_named( "l" ) ) &&
			                   sent( game ) == "bind \"l\" \"+p2sr_setting_off feature_hud\";" &&
			                   keys_are( model, "+p2sr_setting_off feature_hud", "L" ) &&
			                   model.add_setting_bind( "+p2sr_setting_off feature_hud" ) ==
			                       model.find( "+p2sr_setting_off feature_hud" ) &&
			                   model.add_setting_bind( "+jump" ) == GameOptionsModel::no_option;

			return added;
		}

		// clearing a row's last key, or the menu's Remove, takes the row away.
		bool cleared_rows_go( FakeGame& game, GameOptionsModel& model ) {
			game.m_commands.clear( );

			// clearing a row's last key takes the row away at once, and only
			// that kind's; binding it again brings it back.
			const bool cleared = model.clear_key( model.find( "+p2sr_hold feature_hud" ) ) &&
			                     sent( game ) == "unbind \"k\";" && model.*g_setting_bind_count == 2 &&
			                     !row_of( model, "K" ) &&
			                     model.find( "+p2sr_hold feature_hud" ) == GameOptionsModel::option_count( ) &&
			                     keys_are( model, "+p2sr_setting_off feature_hud", "L" );
			const bool by_key = model.remove_key( model.find( "+p2sr_setting_off feature_hud" ),
			                                      settings::key_named( "l" ) ) &&
			                    model.*g_setting_bind_count == 1;

			// so does the Settings row menu's Remove.
			const bool by_menu = bind_hud_off_to_l( model ) && model.clear_command( "+p2sr_setting_off feature_hud" ) &&
			                     model.*g_setting_bind_count == 1 && !row_of( model, "L" );

			return cleared && by_key && by_menu;
		}

		// a capture that waits keeps its row when one above it goes.
		bool waiting_capture_stays( GameOptionsModel& model ) {
			const std::size_t first   = model.add_setting_bind( "+p2sr_hold feature_hud" );
			const std::size_t waiting = model.add_setting_bind( "p2sr_toggle other_row" );
			const bool        kept    = first < waiting && model.begin_capture( waiting ) && model.clear_key( first ) &&
			                  model.capturing( ) && model.capture_key( settings::key_named( "k" ) ) &&
			                  keys_are( model, "p2sr_toggle other_row", "K" ) &&
			                  model.clear_key( model.find( "p2sr_toggle other_row" ) );

			return kept;
		}

		// Settings rows' binds are listed in Your keys, named
		// after their row, and bound and cleared as any other key row; one
		// picked from a row's menu waits there without a key.
		bool test_setting_binds( ) {
			options_bench_t   bench;
			FakeGame&         game  = bench.m_game;
			GameOptionsModel& model = bench.m_model;

			game.m_keys[ settings::key_named( "k" ) ] = "+p2sr_hold feature_hud";
			game.m_keys[ settings::key_named( "j" ) ] = "+jump; p2sr_toggle mystery_row";

			// Settings has the row of one of them.
			bench.m_client.config( ).add( { "feature_hud", "client", "HUD", "HUD", "Draw the in-run HUD.",
			                                setting_type_t::toggle, 1.0, 0.0, 1.0, nullptr } );
			model.refresh( );

			const bool shown   = setting_binds_listed( model );
			const bool added   = setting_bind_added( game, model );
			const bool cleared = cleared_rows_go( game, model );
			const bool kept    = waiting_capture_stays( model );
			const bool back    = bind_hud_off_to_l( model );

			return shown && added && cleared && kept && back;
		}

		// an old key setting becomes a game bind once, over what the game bound to the key, unless it
		// runs the command already; the old setting goes back to its default and a mark is set.
		bool test_old_keys( ) {
			TestClient client;
			FakeGame&  game                            = client.game( );
			Config&    config                          = client.config( );
			game.m_keys[ settings::key_named( "g" ) ]  = "+mouse_menu";
			game.m_keys[ settings::key_named( "F7" ) ] = "load quick";
			game.m_keys[ settings::key_named( "F8" ) ] = "say hi; p2sr_trigger zone";
			game.m_runs_at_once                        = true;

			config.add( { "noclip_key", "client", "Practice", "Noclip", "An old key.", setting_type_t::key, 0.0, 0.0,
			              0.0, nullptr } );
			config.add( { "timescale_key", "client", "Practice", "Timescale", "An old key.", setting_type_t::key, 0.0,
			              0.0, 0.0, nullptr } );
			config.add( { "trigger_zone_key", "client", "Practice", "Zone", "An old key.", setting_type_t::key, 0.0,
			              0.0, 0.0, nullptr } );
			config.set_key( config.find( "noclip_key" ), settings::key_named( "v" ) );
			config.set_key( config.find( "timescale_key" ), settings::key_named( "g" ) );
			config.set_key( config.find( "trigger_zone_key" ), settings::key_named( "F8" ) );

			// move the old keys.
			EngineBridge&     engine = client.client( ).game( );
			const std::size_t made   = move_old_keys( config, engine );

			// noclip on V, the timescale over G's +mouse_menu, restart on the
			// free R; F8 runs its command already, and nobody picked a key for the editor.
			const bool bound = made == 3 && game.m_keys[ settings::key_named( "v" ) ] == "noclip" &&
			                   game.m_keys[ settings::key_named( "r" ) ] == "p2sr_restart" &&
			                   game.m_keys[ settings::key_named( "F7" ) ] == "load quick" &&
			                   game.m_keys[ settings::key_named( "F8" ) ] == "say hi; p2sr_trigger zone" &&
			                   game.m_keys[ settings::key_named( "g" ) ] == "p2sr_timescale";
			bool cleared = true;

			// each old setting is back at its default.
			for( const old_key_t& old : old_keys )
				cleared = cleared && config.find( old.m_setting ) != invalid_setting &&
				          config.key( config.find( old.m_setting ) ) ==
				              config.info( config.find( old.m_setting ) )->m_default;

			// and it is marked done.
			cleared = cleared && config.toggle( config.find( old_keys_moved_setting ) );

			// the player moved R to something else since: nothing comes back.
			game.m_keys[ settings::key_named( "r" ) ] = "";
			const bool once                           = move_old_keys( config, engine ) == 0 &&
			                  game.m_keys[ settings::key_named( "r" ) ].empty( );

			// never listed in Settings.
			bool hidden = true;

			for( const old_key_t& old : old_keys )
				hidden = hidden && !settings::SettingsModel::listed( *config.info( config.find( old.m_setting ) ) );

			return bound && cleared && once && hidden;
		}

		// an older file's key settings move once; then they leave the
		// files, only the mark stays, and the next start doesn't add them.
		bool test_old_keys_retired( ) {
			TempFolder folder{ "old_keys_retired" };
			write_file( folder.file( config_file_name ),
			            "version = 2\nrestart_key = 0\nnoclip_key = " + std::to_string( settings::key_named( "v" ) ) +
			                "\ntrigger_editor_key = 98\ntrigger_zone_key = 0\n" );
			TestClient    client;
			FakeGame&     game   = client.game( );
			EngineBridge& engine = client.client( ).game( );

			game.m_keys[ settings::key_named( "F7" ) ] = "load quick";
			game.m_runs_at_once                        = true;

			std::size_t made{ };
			{
				Config config;
				made = config.load( folder.path( ) ) ? move_old_keys( config, engine ) : 99;
				config.save( );
			}

			// what was written.
			const std::string written = read_text( folder.file( "settings.ini" ) ) +
			                            read_text( folder.file( "state.ini" ) );
			const bool moved = made == 2 && game.m_keys[ settings::key_named( "v" ) ] == "noclip" &&
			                   game.m_keys[ settings::key_named( "F7" ) ] == "p2sr_trigger edit" &&
			                   game.m_keys[ settings::key_named( "r" ) ].empty( ) &&
			                   written.find( "_key =" ) == std::string::npos &&
			                   written.find( "old_keys_moved = on" ) != std::string::npos;

			// a second start: nothing moves, nothing old is added, nothing to save.
			Config     config;
			const bool again = config.load( folder.path( ) ) && move_old_keys( config, engine ) == 0 &&
			                   game.m_keys[ settings::key_named( "r" ) ].empty( ) && !config.save( );
			bool gone = true;

			// the old settings are gone.
			for( const old_key_t& old : old_keys )
				gone = gone && config.find( old.m_setting ) == invalid_setting;

			return moved && again && gone;
		}

		// binds by the engine's names of their keys; a key that isn't there has none.
		using binds_t = std::map< std::string, std::string >;

		// what a first start with these binds leaves. a console that waits runs what it is sent a frame later.
		binds_t first_start( const binds_t& before, bool waits ) {
			TestClient client;
			FakeGame&  game     = client.game( );
			game.m_runs_at_once = !waits;

			for( const auto& [ key, bind ] : before )
				game.m_keys[ settings::key_named( key.c_str( ) ) ] = bind;

			move_old_keys( client.config( ), client.client( ).game( ) );

			if( waits )
				game.run_commands( );

			binds_t after;
			for( const auto& [ code, bind ] : game.m_keys ) {
				if( !bind.empty( ) )
					after[ settings::engine_key_name( code ) ] = bind;
			}

			return after;
		}

		// a first start gives Restart a key, and no key that the player uses for something else.
		bool test_first_start( ) {
			const struct {
				binds_t m_before;
				binds_t m_after;
			} starts[]{
			    // R, when it is empty or does what the game gives it.
			    { { }, { { "r", "p2sr_restart" } } },
			    { { { "r", "swap_ss_input" }, { "F6", "save quick" }, { "F7", "load quick" } },
			      { { "r", "p2sr_restart" }, { "F6", "save quick" }, { "F7", "load quick" } } },

			    // the player's own R.
			    { { { "r", "+use" } }, { { "r", "+use" } } },
			    { { { "r", "swap_ss_input; +use" } }, { { "r", "swap_ss_input; +use" } } },

			    // the keys that restarted so far, with what else they do. R isn't needed then.
			    { { { "r", "swap_ss_input" }, { "t", "restart_level" } },
			      { { "r", "swap_ss_input" }, { "t", "p2sr_restart" } } },
			    { { { "r", "swap_ss_input" }, { "t", "Restart_Level" } },
			      { { "r", "swap_ss_input" }, { "t", "p2sr_restart" } } },
			    { { { "t", "say hi; restart_level; +jump" } }, { { "t", "say hi; p2sr_restart; +jump" } } },
			    { { { "t", "restart_level" }, { "MOUSE4", "+use; restart_level" } },
			      { { "t", "p2sr_restart" }, { "MOUSE4", "+use; p2sr_restart" } } },
			    { { { "r", "restart_level" } }, { { "r", "p2sr_restart" } } },
			    { { { "t", "p2sr_restart" } }, { { "t", "p2sr_restart" } } },

			    // other commands.
			    { { { "t", "restart_level 1" }, { "g", "mp_restart_level" } },
			      { { "r", "p2sr_restart" }, { "t", "restart_level 1" }, { "g", "mp_restart_level" } } },
			};

			for( const auto& start : starts ) {
				for( const bool waits : { false, true } ) {
					const binds_t after = first_start( start.m_before, waits );
					if( after == start.m_after )
						continue;

					// say which part failed.
					std::printf( "\n  start %d, waits=%d:", static_cast< int >( &start - starts ), waits );
					for( const auto& [ key, bind ] : after )
						std::printf( " %s='%s'", key.c_str( ), bind.c_str( ) );

					std::printf( "\n" );
					return false;
				}
			}

			return true;
		}

		// R that an old file names for Restart is the choice of the player, whatever else the game has on it.
		bool test_restart_key_named( ) {
			TempFolder folder{ "restart_key_named" };
			write_file( folder.file( config_file_name ), "version = 2\nrestart_key = 28\n" );

			const std::int32_t key = settings::key_named( "r" );
			TestClient         client;
			FakeGame&          game   = client.game( );
			Config&            config = client.config( );
			game.m_keys[ key ]        = "+use";
			game.m_runs_at_once       = true;

			return config.load( folder.path( ) ) && move_old_keys( config, client.client( ).game( ) ) == 1 &&
			       game.m_keys[ key ] == "p2sr_restart";
		}

		// a player who binds restart_level again after the first start means the game's own command.
		bool test_restart_level_later( ) {
			const std::int32_t key = settings::key_named( "t" );
			TestClient         client;
			FakeGame&          game   = client.game( );
			EngineBridge&      engine = client.client( ).game( );
			Config&            config = client.config( );
			game.m_keys[ key ]        = "restart_level";
			game.m_runs_at_once       = true;

			const bool first = move_old_keys( config, engine ) == 1 && game.m_keys[ key ] == "p2sr_restart";

			// every later start.
			game.m_keys[ key ] = "restart_level";

			return first && move_old_commands( engine ) == 0 && move_old_keys( config, engine ) == 0 &&
			       game.m_keys[ key ] == "restart_level";
		}

		// a key with the game's own restart is found in any case and beside other commands. with an argument it isn't one.
		bool test_game_restart_bound( ) {
			TestClient    client;
			EngineBridge& engine = client.client( ).game( );
			std::string&  bind   = client.game( ).m_keys[ settings::key_named( "t" ) ];

			bind             = "say hi; Restart_Level";
			const bool found = game_restart_bound( engine );

			bind = "restart_level 1; mp_restart_level";

			return found && !game_restart_bound( engine );
		}

		// the shortened commands: a bind's old one becomes the new one, its slot or setting kept.
		bool test_renamed_commands( ) {
			constexpr const char* renamed[][ 2 ]{
			    { "p2sr_practice save_savestate", "p2sr_save" },
			    { "p2sr_savestate load 2", "p2sr_load 2" },
			    { "p2sr_savestate save", "p2sr_save 1" },
			    { "p2sr_bookmark save 3", "p2sr_mark 3" },
			    { "p2sr_practice load_bookmark", "p2sr_goto" },
			    { "p2sr_practice noclip", "noclip" },
			    { "p2sr_noclip 1", "noclip 1" },
			    { "p2sr_viewsnap next", "p2sr_snap next" },
			    { "p2sr_setting_toggle fullbright", "p2sr_toggle fullbright" },
			    { "p2sr_setting_toggle slow_walk", "+p2sr_hold slow_walk" },
			    { "+p2sr_setting_on feature_hud", "+p2sr_hold feature_hud" },
			    { "p2sr_toggle feature_custom_crosshair", "p2sr_toggle feature_crosshair" },
			    { "p2sr_setting_toggle feature_custom_quickhud", "p2sr_toggle feature_portal_indicator" },
			    { "+p2sr_setting_off feature_custom_crosshair", "+p2sr_setting_off feature_custom_crosshair" },
			    { "r_intensity", "p2sr_intensity" },
			    { "r_intensity 1.5", "p2sr_intensity 1.5" },

			    // these have no other name.
			    { "p2sr_practice slot_serial", "p2sr_practice slot_serial" },
			    { "p2sr_savestates", "p2sr_savestates" },
			};

			for( const auto& [ old, current ] : renamed ) {
				if( game_options::current_command( old ) != current )
					return false;
			}

			// in a bind, beside what else the key runs.
			const std::int32_t key = settings::key_named( "F9" );
			TestClient         client;
			FakeGame&          game = client.game( );
			game.m_keys[ key ]      = "+jump; p2sr_viewsnap next";
			game.m_runs_at_once     = true;

			return move_old_commands( client.client( ).game( ) ) == 1 && game.m_keys[ key ] == "+jump; p2sr_snap next";
		}

		// the keys page's old quick save and load become the game's own
		// commands; whatever else a key runs stays.
		bool test_old_commands( ) {
			options_bench_t   bench;
			FakeGame&         game   = bench.m_game;
			GameOptionsModel& model  = bench.m_model;
			EngineBridge&     engine = bench.m_client.client( ).game( );

			game.m_keys[ settings::key_named( "F6" ) ] = "save_quick";
			game.m_keys[ settings::key_named( "F9" ) ] = "say hi; load_quick; +jump";

			const bool moved = move_old_commands( engine ) == 2 &&
			                   game.m_keys[ settings::key_named( "F6" ) ] == "save quick" &&
			                   game.m_keys[ settings::key_named( "F9" ) ] == "say hi; load quick; +jump" &&
			                   move_old_commands( engine ) == 0;

			// the page shows them on Quick save and Quick load.
			model.refresh( );

			return moved && keys_are( model, "save quick", "F6" ) && keys_are( model, "load quick", "F9" ) &&
			       model.find( "save_quick" ) == GameOptionsModel::option_count( ) &&
			       model.find( "load_quick" ) == GameOptionsModel::option_count( );
		}

		// a key runs a game action, a setting bind and a command the page
		// doesn't know; each can go without the others.
		bool test_several_commands( ) {
			options_bench_t   bench;
			FakeGame&         game  = bench.m_game;
			GameOptionsModel& model = bench.m_model;

			game.m_keys[ settings::key_named( "k" ) ] = "+jump; say hi";
			model.refresh( );

			// a command that isn't held goes before one that is: the game runs a
			// bind that starts with "+" again when the key goes up.
			const bool mixed = model.begin_capture( model.add_setting_bind( "p2sr_toggle feature_hud" ) ) &&
			                   model.capture_key( settings::key_named( "k" ) ) &&
			                   game.m_keys[ settings::key_named( "k" ) ] == "p2sr_toggle feature_hud; +jump; say hi" &&
			                   model.*g_setting_bind_count == 1 && keys_are( model, "+jump", "K" ) &&
			                   row_of( model, "Jump" )->m_other_count == 2;

			// the row's own remove buttons: the setting bind, then the text.
			const std::size_t jump = model.find( "+jump" );
			const bool        one  = model.remove_other( jump, 0 ) &&
			                 game.m_keys[ settings::key_named( "k" ) ] == "+jump; say hi" &&
			                 model.*g_setting_bind_count == 0 && !model.remove_other( jump, 1 );
			const bool all = model.remove_other( jump, 0 ) && game.m_keys[ settings::key_named( "k" ) ] == "+jump" &&
			                 !model.remove_other( jump, 0 );

			// more than the game's console takes on one line: nothing is lost.
			const std::string full( 490, 'x' );
			game.m_keys[ settings::key_named( "k" ) ] = full;
			model.refresh( );
			const bool kept = model.begin_capture( jump ) && !model.capture_key( settings::key_named( "k" ) ) &&
			                  game.m_keys[ settings::key_named( "k" ) ] == full && row_of( model, "Jump" )->m_conflict;

			return mixed && one && all && kept;
		}

		// adds a command a key runs to the text, after a "|".
		void append_command( void* context, std::string_view command ) {
			auto& text = *static_cast< std::string* >( context );
			text += ( text.empty( ) ? "" : "|" ) + std::string{ command };
		}

		// what a press or release of a bind runs.
		std::string commands_of( const char* bind, bool pressed ) {
			std::string ran;
			key_commands( bind, pressed, append_command, &ran );

			return ran;
		}

		// the releases the game leaves out when a key runs several
		// commands.
		bool test_held_keys( ) {
			char       line[ 128 ];
			const auto missing = [ &line ]( const char* bind ) {
				return missing_releases( bind, 65, line, sizeof( line ) ) ? line : "";
			};

			// which releases are missing.
			const bool lines = std::strcmp( missing( "+jump; +use" ), "-use 65" ) == 0 &&
			                   std::strcmp( missing( "say hi; +jump" ), "-jump" ) == 0 &&
			                   std::strcmp( missing( "+jump; +use; +duck" ), "-use;-duck 65" ) == 0 &&
			                   !missing( "+jump" )[ 0 ] && !missing( "say hi; say +1" )[ 0 ] && !missing( "" )[ 0 ] &&
			                   !missing( nullptr )[ 0 ];

			// releasing keys sends what the game leaves out.
			TestClient client;
			client.game( ).m_keys = { { 20, "+jump; +use" }, { 21, "+duck" } };

			for( std::int32_t code = 19; code < 23; ++code )
				release_key( client.client( ).game( ), code );

			// what a press and a release run, the client's releases
			// last; the game's release of "+jump; +use" presses use again.
			const bool ran = commands_of( "+jump; +use", true ) == "+jump|+use" &&
			                 commands_of( "+jump; +use", false ) == "-jump|+use|-use" &&
			                 commands_of( "+forward; +remote_view", false ) == "-forward|+remote_view|-remote_view" &&
			                 commands_of( "say hi; +jump", true ) == "say hi|+jump" &&
			                 commands_of( "say hi; +jump", false ) == "-jump" &&
			                 commands_of( "+duck", false ) == "-duck" && commands_of( nullptr, true ).empty( ) &&
			                 commands_of( "", false ).empty( );

			return lines && sent( client.game( ) ) == "-use 20;" && ran;
		}

		// Reset sets the game's value; a row the game picks for the hardware has none.
		bool test_defaults( ) {
			options_bench_t   bench;
			FakeGame&         game  = bench.m_game;
			GameOptionsModel& model = bench.m_model;

			game.m_variables[ "m_pitch" ] = "-0.03";
			model.refresh( );

			// Reset shows on a row that has a default and isn't at it.
			const bool rows = value_row( model, "Master volume" ).m_changed &&
			                  !value_row( model, "Voice volume" ).m_changed &&
			                  !value_row( model, "Anti-aliasing" ).m_changed &&
			                  !value_row( model, "Resolution" ).m_changed;

			// a slider's ends, as its row shows them.
			const settings::row_t volume_row = value_row( model, "Master volume" );
			const bool            ends       = volume_row.m_minimum == 0.0f && volume_row.m_maximum == 100.0f;

			const bool reset = model.reset( model.find( "volume" ) ) && value_of( game, "volume" ) == 1.0f &&
			                   !value_row( model, "Master volume" ).m_changed && !model.can_undo( ) &&
			                   !model.reset( model.find( "mat_antialias" ) );

			// Invert mouse goes back to not inverted at the same sensitivity.
			const bool invert = model.reset( model.find( "m_pitch" ) ) &&
			                    std::fabs( value_of( game, "m_pitch" ) - 0.03f ) < 1e-6f;

			// say which part failed.
			if( !( rows && ends && reset && invert ) )
				std::printf( "\n  rows=%d ends=%d reset=%d invert=%d\n", rows, ends, reset, invert );

			return rows && ends && reset && invert;
		}

		// Clear and Reset on key rows can be taken back, but never over
		// a key that changed since; Restore default binds keeps the client's.
		bool test_bind_undo( ) {
			options_bench_t   bench;
			FakeGame&         game  = bench.m_game;
			GameOptionsModel& model = bench.m_model;

			game.m_keys[ settings::key_named( "w" ) ]          = "+forward; +remote_view";
			game.m_keys[ settings::key_named( "SPACE" ) ]      = "+jump";
			game.m_keys[ settings::key_named( "MWHEELDOWN" ) ] = "+jump";
			game.m_keys[ settings::key_named( "r" ) ]          = "p2sr_restart";
			model.refresh( );

			// clear and reset key rows.
			const std::size_t jump = model.find( "+jump" );

			const bool cleared = model.clear_key( jump ) && game.m_keys[ settings::key_named( "SPACE" ) ].empty( ) &&
			                     model.can_undo( ) &&
			                     std::strcmp( model.undo_text( ), "Cleared the keys of Jump" ) == 0;
			const std::uint32_t serial = model.undo_serial( );
			const bool          undone = model.undo( ) && game.m_keys[ settings::key_named( "SPACE" ) ] == "+jump" &&
			                    game.m_keys[ settings::key_named( "MWHEELDOWN" ) ] == "+jump" && !model.can_undo( ) &&
			                    keys_are( model, "+jump", "Space, Wheel Down" );

			// a key bound again after the clear keeps its new bind.
			model.clear_key( jump );
			model.begin_capture( model.find( "+use" ) );
			model.capture_key( settings::key_named( "SPACE" ) );
			const bool added = model.undo_serial( ) == serial + 2 && model.undo( ) &&
			                   game.m_keys[ settings::key_named( "SPACE" ) ].empty( );
			game.m_keys[ settings::key_named( "SPACE" ) ] = "+use";
			model.refresh( );
			const bool kept = added && model.undo( ) && game.m_keys[ settings::key_named( "SPACE" ) ] == "+use" &&
			                  game.m_keys[ settings::key_named( "MWHEELDOWN" ) ] == "+jump";

			// one key off its row goes back too.
			const bool removed = model.remove_key( jump, settings::key_named( "MWHEELDOWN" ) ) &&
			                     std::strcmp( model.undo_text( ), "Jump taken off Wheel Down" ) == 0 && model.undo( ) &&
			                     game.m_keys[ settings::key_named( "MWHEELDOWN" ) ] == "+jump";

			// Reset: the game's keys only, after what they do already.
			game.m_keys[ settings::key_named( "SPACE" ) ] = "";
			model.refresh( );
			const bool reset = !row_of( model, "Jump" )->m_at_default && model.reset( jump ) &&
			                   game.m_keys[ settings::key_named( "SPACE" ) ] == "+jump" &&
			                   game.m_keys[ settings::key_named( "MWHEELDOWN" ) ].empty( ) &&
			                   row_of( model, "Jump" )->m_at_default && !row_of( model, "Restart" )->m_resettable;

			// every action the game binds, and the client's Restart stays.
			const bool restored = model.restore_keys( ) && game.m_keys[ settings::key_named( "w" ) ] == "+forward" &&
			                      game.m_keys[ settings::key_named( "TAB" ) ] == "+remote_view" &&
			                      game.m_keys[ settings::key_named( "CTRL" ) ] == "+duck" &&
			                      game.m_keys[ settings::key_named( "r" ) ] == "p2sr_restart" &&
			                      std::strcmp( model.undo_text( ), "Restored the defaults" ) == 0;
			const bool back = model.undo( ) && game.m_keys[ settings::key_named( "w" ) ] == "+forward; +remote_view" &&
			                  game.m_keys[ settings::key_named( "TAB" ) ].empty( );

			// say which part failed.
			if( !( cleared && undone && kept && removed && reset && restored && back ) )
				std::printf( "\n  cleared=%d undone=%d kept=%d reset=%d restored=%d back=%d\n", cleared, undone, kept,
				             reset, restored, back );

			return cleared && undone && kept && reset && restored && back;
		}

		// -- what a demo says that a key could change --

		// "none", or "ready" and the binds. empty while they are what the pass before told.
		std::string told_binds( TestClient& client, settings::ReadyBinds& ready, Report& report ) {
			std::string told;

			report.start( []( void* context, const char*, const char* text ) { *static_cast< std::string* >( context ) = text; },
			              &told );
			ready.report( client.client( ).game( ), report );
			report.finish( );

			return told;
		}

		// with the same value now, a demo tells no key, one that switches and one that holds apart before any is pressed.
		bool test_ready_binds( ) {
			TestClient           client;
			FakeGame&            game = client.game( );
			Report               report;
			settings::ReadyBinds ready;

			std::string& k = game.m_keys[ settings::key_named( "k" ) ];
			std::string& l = game.m_keys[ settings::key_named( "l" ) ];

			// the last one is what follows with nothing changed.
			const bool none = told_binds( client, ready, report ) == "none" && told_binds( client, ready, report ).empty( );

			k                   = "+jump; p2sr_setting_switch fps_max 60 300";
			const bool switches = told_binds( client, ready, report ) == "ready switch=fps_max:60:300";

			// the key now holds, and lets go of a row on another one. a second key for the same is the same.
			k                = "+p2sr_setting_second fps_max 60 300";
			l                = "+p2sr_setting_second fps_max 60 300;+p2sr_setting_off feature_pb_ghost";
			const bool holds = told_binds( client, ready, report ) ==
			                   "ready hold_second=fps_max:60:300 hold_off=feature_pb_ghost";

			// how slow and how bright: between what, and only as long as a key has it.
			k                  = "+p2sr_setting_second slow_walk_speed 84 30";
			l                  = "p2sr_setting_switch fullbright_brightness 0.05 1; p2sr_setting_switch volume 0 1";
			const bool amounts = told_binds( client, ready, report ) ==
			                     "ready hold_second=slow_walk_speed:84:30 switch=fullbright_brightness:0.05:1";

			k                  = "+jump";
			const bool removed = told_binds( client, ready, report ) == "ready switch=fullbright_brightness:0.05:1";

			// nothing private, no option that isn't gameplay, no other command.
			k                = "say p2sr_toggle feature_pb_ghost";
			l                = "p2sr_toggle my_own_words; p2sr_setting_switch volume 0 1; +p2sr_action 3";
			const bool other = told_binds( client, ready, report ) == "none";

			// each new file has it, changed or not.
			report.forget( );
			const bool again = told_binds( client, ready, report ) == "none";

			return none && switches && holds && amounts && removed && other && again;
		}

		constexpr test_t tests[]{
		    { "ready binds", test_ready_binds },
		    { "game options defaults", test_defaults },
		    { "game options bind undo", test_bind_undo },
		    { "game options several commands", test_several_commands },
		    { "game options held keys", test_held_keys },
		    { "game options old commands", test_old_commands },
		    { "game options renamed commands", test_renamed_commands },
		    { "game options key rows", test_key_rows },
		    { "game options setting binds", test_setting_binds },
		    { "game options your keys", test_key_jobs },
		    { "game options your keys actions", test_key_job_actions },
		    { "game options your keys section", test_keys_section },
		    { "game options old keys to game binds", test_old_keys },
		    { "game options old keys leave the files", test_old_keys_retired },
		    { "game options first start", test_first_start },
		    { "game options restart_level after the first start", test_restart_level_later },
		    { "game options the game's own restart is bound", test_game_restart_bound },
		    { "game options R named for Restart", test_restart_key_named },
		};
	}

	const add_tests_t add{ tests };
}
