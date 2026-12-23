#include "settings_part.h"

#include "boards/demo_watch.h"
#include "boards/playback.h"
#include "clock.h"
#include "config.h"
#include "console.h"
#include "coop_part.h"
#include "demos/demo_commands.h"
#include "demos/demos.h"
#include "demos/demos_screen.h"
#include "demos/engine_demo_recorder.h"
#include "events.h"
#include "feature_table.h"
#include "fullgame/fullgame_hud.h"
#include "game_part.h"
#include "hud/hud.h"
#include "hud/hud_editor.h"
#include "import/livesplit_import.h"
#include "import/sar_import_screen.h"
#include "leaderboard_guard.h"
#include "loading_part.h"
#include "menus_part.h"
#include "mod_loader.h"
#include "modpacks/modpacks_page.h"
#include "mods_screen.h"
#include "os.h"
#include "run/attempts.h"
#include "run/run_mode.h"
#include "run/timer.h"
#include "screen_input.h"
#include "settings/settings_keys.h"
#include "settings/settings_layout.h"
#include "settings/settings_model.h"
#include "shell.h"
#include "text.h"
#include "tools_part.h"
#include "ui.h"
#include "ui_backend.h"
#include "version.h"
#include "viewsnaps/viewsnap_hud.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <string>

namespace p2sr {

	namespace {
		// the material system's video mode; without it (p2sr_status says
		// why) the screen size, with the display mode unknown.
		bool video_mode( void* context, game_options::video_mode_t& mode ) {
			const EngineBridge& engine = static_cast< Client* >( context )->game( ).m_engine;
			bool                windowed{ };
			bool                borderless{ };
			if( engine.video_mode( mode.m_width, mode.m_height, windowed, borderless ) ) {
				mode.m_display = game_options::display_mode_t::fullscreen;
				if( windowed )
					mode.m_display = borderless ? game_options::display_mode_t::borderless
					                            : game_options::display_mode_t::windowed;
				return true;
			}

			view_matrix_t matrix{ };
			float         width{ };
			float         height{ };
			if( !engine.view( matrix, width, height ) )
				return false;

			mode = { static_cast< std::int32_t >( width ), static_cast< std::int32_t >( height ),
			         game_options::display_mode_t::unknown };
			return true;
		}
	}

	// #1102: the tools that act only when used get Session settings rows
	// that do what their bind does: the same Practice action, so one path,
	// and Run mode refuses them there as it does the bind.
	void SettingsPart::practice_headings( ) {
		const char*       sections[ settings::FeatureSettings::max_practice_sections ]{ };
		const std::size_t count = m_feature_settings.practice_sections( sections, std::size( sections ) );
		const bool        run   = m_client->mode( ) == run_mode_t::run;
		for( std::size_t index = 0; index < count; ++index ) {
			m_settings.set_heading_button( sections[ index ], "Switch to Practice", run ? []( void* context ) {
				static_cast< Client* >( context )->menus( ).m_pause.switch_mode( run_mode_t::practice, false );
				return true;
			}
			                                                                            : nullptr,
			                               m_client );
		}

		// the restart that changes instant savestates, on the
		// savestates' heading in Practice mode: for runs in a game with
		// them, else with them for one game.
		bool switch_listed = false;
		for( std::size_t index = 0; index < count; ++index )
			switch_listed = switch_listed || std::strcmp( sections[ index ], settings::savestate_section ) == 0;
		if( run && switch_listed )
			return;
		const bool restart = !run && m_client->loading( ).can_restart( );

		const char*                         title = m_client->loading( ).m_instant_session ? "Restart for runs"
		                                                                                   : "Restart with instant savestates";
		settings::SettingsScreen::open_fn_t on_click{ };
		if( restart )
			on_click = []( void* context ) {
				auto& client = *static_cast< Client* >( context );
				return client.loading( ).restart_game( !client.loading( ).m_instant_session );
			};
		m_settings.set_heading_button( settings::savestate_section, title, on_click, m_client );
	}

	bool SettingsPart::add_tool_rows( ) {
		using settings::row_tool_t;
		row_tool_t noclip{ practice::noclip_row_setting };
		noclip.m_state = []( void* context ) {
			return static_cast< const Client* >( context )->tools( ).m_practice_tools.noclipping( );
		};
		noclip.m_act = []( void* context, std::int32_t ) {
			static_cast< Client* >( context )->tools( ).m_practice_tools.action( "noclip" );
		};
		row_tool_t timescale{ practice::timescale_row_setting };
		timescale.m_state = []( void* context ) {
			return static_cast< const Client* >( context )->tools( ).m_practice_tools.timescaled( );
		};
		timescale.m_act = []( void* context, std::int32_t ) {
			static_cast< Client* >( context )->tools( ).m_practice_tools.action( "timescale" );
		};

		// a loop action stops a loop that runs; each row shows its own kind.
		row_tool_t loop{ practice::loop_row_setting };
		loop.m_state = []( void* context ) {
			return static_cast< const Client* >( context )->tools( ).m_practice_tools.looping_splits( );
		};
		loop.m_act = []( void* context, std::int32_t ) {
			static_cast< Client* >( context )->tools( ).m_practice_tools.action( "loop_splits" );
		};
		row_tool_t bookmark_loop{ practice::bookmark_loop_row_setting };
		bookmark_loop.m_state = []( void* context ) {
			return static_cast< const Client* >( context )->tools( ).m_practice_tools.looping_bookmarks( );
		};
		bookmark_loop.m_act = []( void* context, std::int32_t ) {
			static_cast< Client* >( context )->tools( ).m_practice_tools.action( "loop_bookmarks" );
		};

		// on starts this coop chamber again with a partner, as the Practice
		// screen does; off stops the one that plays.
		row_tool_t partner{ recorded_partner::row_setting };
		partner.m_state = []( void* context ) {
			const auto& partner = static_cast< const Client* >( context )->coop( ).m_recorded_partner;
			return partner.session( ) || partner.armed( );
		};
		partner.m_act = []( void* context, std::int32_t ) {
			auto& client = *static_cast< Client* >( context );
			if( client.coop( ).m_recorded_partner.session( ) || client.coop( ).m_recorded_partner.armed( ) ) {
				client.coop( ).m_recorded_partner.stop( );
				return;
			}
			if( !cm::coop_map( client.game_state( ).m_map ) ||
			    !client.coop( ).start_partner( client.game_state( ).m_map ) )
				client.ui( ).toast( "A recorded partner plays in a coop chamber with a board run", toast_t::info );
		};

		// Save and Load beside the slot rows; Set beside the EHM serial. a
		// start without instant savestates has no savestates: their
		// heading offers the restart that brings them (practice_headings,
		// #1019, #1218).
		row_tool_t savestates{ practice::savestate_slot_setting,      nullptr, nullptr, nullptr, { "save", "export" },
		                       { "Save savestate", "Load savestate" } };
		savestates.m_act = []( void* context, std::int32_t action ) {
			static_cast< Client* >( context )->tools( ).m_practice_tools.action( action == 0 ? "save_savestate"
			                                                                                 : "load_savestate" );
		};
		row_tool_t bookmarks{ practice::bookmark_slot_setting,     nullptr, nullptr, nullptr, { "save", "export" },
		                      { "Save bookmark", "Load bookmark" } };
		bookmarks.m_act = []( void* context, std::int32_t action ) {
			static_cast< Client* >( context )->tools( ).m_practice_tools.action( action == 0 ? "save_bookmark"
			                                                                                 : "load_bookmark" );
		};
		row_tool_t serial{ practice::ehm_serial_setting, nullptr, nullptr, nullptr, { "check" },
		                   { "Set slot serial" } };
		serial.m_act = []( void* context, std::int32_t ) {
			static_cast< Client* >( context )->tools( ).m_practice_tools.action( "slot_serial" );
		};

		bool ok = true;
		for( row_tool_t* tool :
		     { &noclip, &timescale, &loop, &bookmark_loop, &partner, &savestates, &bookmarks, &serial } ) {
			tool->m_context = m_client;
			ok              = ok && m_settings.set_row_tool( *tool );
		}

		// Restart segment is a button on the Segment loops heading, as its bind is a key.
		return ok && m_settings.set_heading_button(
		                 settings::segment_section, "Restart segment",
		                 []( void* context ) {
			                 static_cast< Client* >( context )->tools( ).m_practice_tools.action( "restart_segment" );
			                 return true;
		                 },
		                 m_client );
	}

	void SettingsPart::install_screen( ) {
		// the settings screen lists every setting the features above added;
		// each edit saves config.ini.
		m_client->require_ui( feature_t::settings_screen, settings::SettingsScreen::document,
		                      []( Client& client ) { return client.settings( ).m_settings.install( ); } );
	}

	void SettingsPart::add_import_button( ) {
		// Leaderboards imports the player's own data from the boards again.
		if( m_client->feature_available( feature_t::leaderboards ) )
			m_settings.set_heading_button(
			    "Leaderboards", "Import my times",
			    member_callback< &Client::menus, &MenusPart::m_boards, &boards::Boards::import_again >, m_client );
	}

	// the menus' sounds: the UI asks for them as it is used, and the
	// game thread plays them through the engine's sound system. Settings >
	// Audio switches them and sets their volume.
	void SettingsPart::install_menu_sounds( ) {
		UiSounds& sounds = UiBackend::instance( ).sounds( );

		m_client->require( m_menu_sounds.install( m_client->config( ), sounds ),
		                   "menu sounds: their settings couldn't be added" );
		sounds.set_player(
		    []( void* context, ui_sound_t sound, const char* file, float volume ) {
			    auto&      client = *static_cast< Client* >( context );
			    const bool played = client.game( ).m_engine.play_ui_sound( file, volume );
			    // a game test reads the sounds from the console log.
			    if( client.test_mode( ) )
				    console_detail( "[p2sr] ui sound %s: %s at %.2f%s\n", ui_sound_name( sound ), file, volume,
				                    !played ? ", not played: no engine sound interface"
				                    : !client.game( ).m_engine.ui_sound_plays_paused( )
				                        ? ", held while paused: no UI sound mark"
				                        : "" );
		    },
		    m_client );
	}

	void SettingsPart::install_game_options( ) {
		// the game's options join the settings screen's navigation, before
		// the Mods page. values are the game's cvars and binds, read when a
		// page opens and changed through console commands, as the stock menu
		// does; the game writes its config itself.
		game_options::sources_t options{ };
		options.m_variable = member_callback< &Client::game, &GamePart::variable_value >;
		options.m_command  = member_callback< &Client::run_command >;

		options.m_video_mode = &video_mode;
		options.m_binding    = member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::key_binding >;
		options.m_changed    = member_callback< &Client::settings, &SettingsPart::option_changed >;

		// a Settings row's binds show its label and description.
		options.m_setting_text = []( void* context, const char* setting, const char*& label,
		                             const char*& description ) {
			const Config&         config = static_cast< Client* >( context )->config( );
			const setting_info_t* info   = config.info( config.find( setting ) );
			if( !info )
				return false;
			label       = info->m_label;
			description = info->m_description;
			return true;
		};

		// and the section that holds the row, for Your keys.
		options.m_setting_section = []( void* context, const char* setting ) -> const char* {
			const Config&         config = static_cast< Client* >( context )->config( );
			const setting_info_t* info   = config.info( config.find( setting ) );
			return info ? settings::shown_section( *info ) : nullptr;
		};

		// the player's custom actions get a key row each.
		options.m_custom_action = []( void* context, std::size_t index, char* command, std::size_t command_size,
		                              char* name, std::size_t name_size ) {
			const auto& actions = static_cast< Client* >( context )->settings( ).m_custom_actions.actions( );
			if( index >= actions.size( ) )
				return false;
			copy_text( command, command_size, custom_actions::action_bind( actions[ index ].m_id ) );
			copy_text( name, name_size, actions[ index ].m_name );
			return true;
		};

		// their "Key does..." steps join Your keys, which can move one.
		options.m_key_remap = []( void* context, std::size_t index, game_options::key_remap_t& remap ) {
			return game_options::remap_at( static_cast< Client* >( context )->settings( ).m_custom_actions.actions( ),
			                               index, remap );
		};
		options.m_remap_key = []( void* context, std::uint32_t action, std::size_t step, std::int32_t code ) {
			custom_actions::CustomActions& actions = static_cast< Client* >( context )->settings( ).m_custom_actions;
			return code == settings::key_none ? actions.remove_step( action, step )
			                                  : actions.set_remap_key( action, step, code );
		};
		options.m_context = m_client;

		m_client->require( m_game_options.install( options, m_client->ui( ), m_settings ),
		                   "the game options pages couldn't start: the UI refused their document or data" );

		// Your keys' Go to opens the Settings row or custom action behind a key.
		game_options::owners_t owners{ };
		owners.m_setting = []( void* context, const char* name ) {
			return static_cast< Client* >( context )->config( ).find( name );
		};
		owners.m_action  = member_callback< &Client::settings, &SettingsPart::m_custom_actions_page,
		                                    &custom_actions::CustomActionsPage::show_action >;
		owners.m_context = m_client;
		m_game_options.set_owners( owners );
	}

	void SettingsPart::install_custom_actions_page( ) {
		// the Custom actions page; its actions are bound on Controls.
		custom_actions::page_sources_t actions{ };
		actions.m_ui       = &m_client->ui( );
		actions.m_settings = &m_settings;
		actions.m_actions  = &m_custom_actions;
		actions.m_context  = m_client;
		actions.m_rows     = []( void* context ) {
            auto& client = *static_cast< Client* >( context );
            client.settings( ).m_game_options.model( ).refresh( );
            return custom_actions::step_rows( client.config( ), client.settings( ).m_game_options.model( ) );
		};
		actions.m_keys = []( void* context, const char* command ) {
			return static_cast< Client* >( context )->settings( ).m_game_options.model( ).key_labels_of( command );
		};
		actions.m_capture = member_callback< &Client::settings, &SettingsPart::m_game_options,
		                                     &game_options::GameOptionsScreen::capture_setting_bind >;
		actions.m_unbind  = member_callback< &Client::settings, &SettingsPart::m_game_options,
		                                     &game_options::GameOptionsScreen::clear_setting_bind >;
		m_client->require( m_custom_actions_page.install( actions ),
		                   "the Custom actions page couldn't start: the UI refused its document or data" );
	}

	// Settings and its pages load ahead once the main menu shows: the
	// first visit to a page would otherwise wait for its document, up to
	// 450 ms in the game. The UI loads them while the menu sits still.
	void SettingsPart::install_preload( ) {
		if( m_client->feature_available( feature_t::settings_screen ) )
			m_client->require( m_client->events( ).add_listener< frame_event_t >( &preload_frame, m_client ),
			                   "Settings' pages load when first opened: no room for their frame listener" );
	}

	void SettingsPart::preload_frame( void* context, const frame_event_t& ) {
		SettingsPart& client = static_cast< Client* >( context )->settings( );
		if( client.m_client->feature_available( feature_t::main_menu ) && !client.m_client->menus( ).m_menu.showing( ) )
			return;

		client.m_client->events( ).remove_listener< frame_event_t >( &preload_frame, context );

		// the game's values are there by now: the game options pages make
		// their rows as they load, not when one first opens.
		client.m_game_options.fill( );
		UiBackend::instance( ).preload( settings::SettingsScreen::screen_id );
		for( std::size_t index = 0; index < client.m_settings.page_count( ); ++index )
			UiBackend::instance( ).preload( client.m_settings.pages( )[ index ].m_screen );
	}

	void SettingsPart::install_about_page( ) {
		if( m_client->feature_available( feature_t::settings_screen ) )
			m_client->require(
			    m_about_page.install( m_client->ui( ), m_settings, version( ), Client::core_folder( ).c_str( ) ),
			    "the About page couldn't start: the UI refused its document or data" );

		// at every start on the leaderboard's worker; the toast and the About line
		// come back on a frame. a development build never checks, only reads
		// what it could install.
		update_check::UpdateCheck::sources_t update{ };
		update.m_leaderboard = &m_client->menus( ).m_leaderboard;
		update.m_events      = &m_client->events( );
		update.m_config      = &m_client->config( );
		update.m_ui          = &m_client->ui( );
		update.m_about       = &m_about_page;

		// a development build offers the newest release on the Updates heading.
		update.m_settings  = m_client->feature_available( feature_t::settings_screen ) ? &m_settings : nullptr;
		update.m_user_data = m_client->user_data( ).c_str( );
		update.m_version   = version( );

		// the client folder p2sr and the core run from, where an update is
		// staged, and the package of the OS the core was built for.
		const std::string client_folder = Client::core_folder( );
		update.m_client_folder          = client_folder.c_str( );
		update.m_package                = &update_check::package_for(
            os::module_path( os::module_containing( reinterpret_cast< const void* >( &Client::core_folder ) ) ) );
		update.m_test_mode = m_client->test_mode( );
		update.m_now       = unix_time( );
		update.m_log       = &console_detail_line;

		m_client->require(
		    m_update_check.install( update ),
		    "the update check couldn't start: the board worker isn't running or its setting couldn't be added" );
	}
}
