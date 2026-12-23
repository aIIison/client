#include "client.h"

#include "client/coop_part.h"
#include "client/demos_part.h"
#include "client/game_part.h"
#include "client/hud_part.h"
#include "client/import_part.h"
#include "client/loading_part.h"
#include "client/menus_part.h"
#include "client/mods_part.h"
#include "client/run_part.h"
#include "client/settings_part.h"
#include "client/tools_part.h"
#include "clock.h"
#include "config.h"
#include "console.h"
#include "core_start.h"
#include "engine_signatures.h"
#include "events.h"
#include "feature_table.h"
#include "os.h"
#include "screen_input.h"
#include "settings/settings_model.h"
#include "store_schema.h"
#include "text.h"
#include "ui.h"
#include "ui_backend.h"
#include "user_data.h"
#include "vulkan_layer.h"
#include "vulkan_layer_env.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <system_error>

namespace p2sr {

	Client g_client;

	Client::Client( )
	    : m_game( new GamePart{ this } ), m_loading( new LoadingPart{ this } ), m_settings( new SettingsPart{ this } ),
	      m_mods( new ModsPart{ this } ), m_run( new RunPart{ this } ), m_tools( new ToolsPart{ this } ),
	      m_hud( new HudPart{ this } ), m_menus( new MenusPart{ this } ), m_demos( new DemosPart{ this } ),
	      m_coop( new CoopPart{ this } ), m_imports( new ImportPart{ this } ) {
	}

	Client::~Client( ) {
		shutdown( );
	}

	bool Client::startup( const startup_t& startup ) {
		if( m_started )
			return true;

		// every file the client writes lives in the user data folder; without
		// one there is nowhere safe to keep anything.
		if( !startup.m_user_data || !startup.m_user_data[ 0 ] )
			return false;

		m_user_data = startup.m_user_data;
		m_safe_mode = startup.m_safe_mode;
		m_test_mode = startup.m_test_mode;
		m_errors.clear( );
		m_available.fill( false );
		run( ).m_start_map[ 0 ] = '\0';

		// every start is in run mode: practice is chosen again each session.
		m_mode = run_mode_t::run;

		// the folder may not exist on first start. if it can't be made, the
		// config and store below fail and say so in p2sr_status.
		std::error_code error;
		std::filesystem::create_directories( std::filesystem::u8path( m_user_data ), error );

		// the logs folder, made here first for every log the client writes.
		// DXVK writes its log next to the game executable unless told
		// otherwise; it reads this when the renderer loads, after start-up.
		const std::string logs = m_user_data + "/logs";
		std::filesystem::create_directories( std::filesystem::u8path( logs ), error );
		os::set_environment_default( "DXVK_LOG_PATH", logs );

		install_features( );
		apply_enabled_state( );
		m_started = true;
		return true;
	}

	// the install order. features need each other in it, and their listeners run in it.
	void Client::install_features( ) {
		install_config( );

		// the rows of Settings, before any feature adds its own.
		settings( ).install_options( );
		settings( ).install_rows( );
		game( ).install_latency_rows( );
		settings( ).install_row_menu( );
		settings( ).install_custom_actions( );
		settings( ).follow_places( );

		// the bundled DXVK reads its saved row, and loads before the engine.
		game( ).install_bundled_dxvk( );

		// these reach into the game, which a test's client runs without.
		if( this == &g_client ) {
			game( ).install_vulkan_layer( );
			game( ).install_plugin_block( );
		}

		install_store( );

		// the UI and the engine bridge, then what follows the game itself.
		install_engine( );

		// the challenge mode run, its triggers, ghost and coop link, and the
		// fullgame timer.
		install_run( );

		// the HUD reads the timers; Settings lists every setting added so far.
		hud( ).install_hud( );
		settings( ).install_screen( );
		hud( ).install_editor( );
		settings( ).add_import_button( );
		settings( ).install_menu_sounds( );

		// the boards, before the screens that ask them.
		menus( ).install_boards( );
		install_menus( );

		// mods start last of the features, so they see every client setting
		// and HUD element already in place.
		mods( ).install_mods( );

		// pages that join Settings' navigation, and the screens over a level.
		install_settings_pages( );
		menus( ).install_pause( );
		coop( ).install_coop_lobby( );
		menus( ).install_console( );
		coop( ).install_chat( );

		// run mode reads the mods and sends its badge to the screens above.
		run( ).install_run_mode( );
		menus( ).install_preflight( );
		imports( ).install_imports( );
		tools( ).install_trigger_tools( );
		hud( ).install_crosshair( );
		settings( ).install_about_page( );
		settings( ).install_preload( );
		settings( ).m_feature_settings.rows_added( );
	}

	void Client::install_config( ) {
		// settings and history come first: features read their settings and
		// write attempts while they install.
		require( m_config.load( m_user_data.c_str( ) ), "config file unreadable; using defaults" );

		// a line the files couldn't read was skipped; the others loaded.
		for( std::size_t index = 0; index < m_config.skipped_count( ); ++index ) {
			early_log( "[p2sr] settings: skipped %s", m_config.skipped( index ) );
			m_errors.emplace_back( std::string{ "settings: skipped " } + m_config.skipped( index ) );
		}
		m_save_wait = 0.0f;

		require( m_events.add_listener< frame_event_t >( &save_settings_frame, this ),
		         "settings are saved only at map loads and shutdown: no room for their frame listener" );

		// the client's own detail lines in the console, before any
		// feature prints one.
		m_console_details = m_config.add( console::details_setting_info( ) );
		set_console_details( m_config.toggle( m_console_details ) );

		require( m_console_details != invalid_setting && m_config.add_listener( &follow_console_details, this ),
		         "Show client details couldn't be added: the client's detail lines stay out of the console" );
	}

	void Client::install_store( ) {
		require( m_store.open( m_user_data.c_str( ) ), "run history unavailable" );

		// one session per client start: the menu's "This session" and the
		// chambers' session attempts and best count from here.
		if( m_store.opened( ) )
			m_store.begin_session( unix_time( ) );

		// a damaged history file was moved aside and a fresh one started.
		std::string moved_to;
		if( last_store_recovery( moved_to ) )
			m_errors.emplace_back( "run history was damaged and moved to " + moved_to + "; a new one was started" );
	}

	void Client::install_engine( ) {
		m_ui_folder = core_folder( ) + "/ui";
		game( ).install_display( );
		game( ).install_bridge( m_game_state );

		// load_delay waits in map_loaded; whether the bridge hooked it is
		// known at the first frame (connect_console).
		require( feature_t::load_delay, true, "" );

		// p2sr_feature goes next to p2sr_status once the bridge reached the
		// console, on every OS and game, with or without the performance fixes.
		require( m_events.add_listener< frame_event_t >( &connect_console, this ),
		         "p2sr_feature is missing: no room for its frame listener" );

		mods( ).install_modpacks( );
		game( ).install_fixes( );
		demos( ).install_stamps( );
		demos( ).install_recording( );

		// the front-end trims, and the loading screens with them.
		game( ).install_stock_menu( );
		loading( ).install_loading_screen( );
		loading( ).install_boot_screen( );
		loading( ).install_load_hooks( );
		game( ).install_front_end( );
	}

	void Client::install_run( ) {
		demos( ).install_start( );
		run( ).install_attempts( );
		demos( ).install_watched_run( );
		run( ).install_guard( );
		run( ).install_restart( );
		coop( ).install_robot_switch( );
		coop( ).install_remote_view( );
		coop( ).install_recorded_partner( );
		tools( ).install_practice( );
		loading( ).install_instant_savestates( );
		tools( ).install_viewsnaps( );
		tools( ).install_triggers( );
		run( ).install_ghost( );
		coop( ).install_link( );

		// they hear a map load and a level start after everything above.
		run( ).follow_maps( );
		tools( ).install_base_sets( );
		run( ).follow_levels( );
		run( ).install_fullgame( );
	}

	// the main menu and the screens it opens.
	void Client::install_menus( ) {
		menus( ).install_menu( );
		if( !feature_available( feature_t::main_menu ) )
			return;

		demos( ).install_watch( );
		demos( ).install_playback( );
		menus( ).install_browser( );
		menus( ).install_finish( );
		menus( ).install_fullgame( );
		menus( ).install_practice( );
		demos( ).install_screen( );
	}

	// the pages that join Settings' navigation.
	void Client::install_settings_pages( ) {
		if( !feature_available( feature_t::settings_screen ) )
			return;

		settings( ).install_game_options( );
		settings( ).install_custom_actions_page( );
		tools( ).install_viewsnaps_pages( );
		settings( ).follow_held_keys( );
		mods( ).install_page( );
		mods( ).install_modpacks_page( );
	}

	void Client::connect_console( void* context, const frame_event_t& ) {
		auto& client = *static_cast< Client* >( context );
		client.m_events.remove_listener< frame_event_t >( &connect_console, context );
		client.game( ).install_save_redirect( );

		client.tell_blocked_plugins( );

		// the modpacks' file system and material system slots.
		if( client.feature_available( feature_t::modpacks ) && !client.game( ).m_engine.asset_mounts_supported( ) )
			client.feature_failed( feature_t::modpacks, "the file system's slots for them aren't known on this OS" );

		if( !client.m_events.available( event_t::map_loaded ) )
			client.feature_failed( feature_t::load_delay,
			                       "the engine bridge hears no map loads (LevelInitPostEntity isn't hooked)" );

		// without the console the bridge already lists that p2sr_status and
		// its other commands are missing; these go with them.
		client.game( ).add_commands( );
		client.settings( ).add_commands( );
		client.mods( ).add_commands( );
		client.run( ).add_commands( );
		client.tools( ).add_commands( );
		client.hud( ).add_commands( );
		client.menus( ).add_commands( );
		client.demos( ).add_commands( );
		client.coop( ).add_commands( );
		client.imports( ).add_commands( );
	}

	// the server plugins kept out while the engine started: told
	// once, now the console and the UI are there.
	void Client::tell_blocked_plugins( ) {
		const blocked_plugins_t& blocked = game( ).m_plugin_block.blocked( );
		const std::size_t        plugins = blocked.m_count.load( std::memory_order_acquire );
		for( std::size_t index = 0; index < plugins; ++index )
			console_print( "[p2sr] server plugin %s wasn't loaded: the client keeps server plugins out\n",
			               blocked.m_files[ index ] );
		if( !plugins )
			return;

		char name[ 64 ];
		char toast[ 160 ];
		plugin_name( blocked.m_files[ 0 ], name, sizeof( name ) );
		if( plugins + blocked.m_dropped == 1 )
			std::snprintf( toast, sizeof( toast ),
			               "Blocked the server plugin %s: P2SR Client doesn't load other plugins", name );
		else
			std::snprintf( toast, sizeof( toast ), "Blocked %u server plugins: P2SR Client doesn't load other plugins",
			               static_cast< unsigned >( plugins + blocked.m_dropped ) );
		m_ui.toast( toast, toast_t::warning );
	}

	void Client::follow_console_details( void* client, setting_id_t setting ) {
		const Client& self = *static_cast< const Client* >( client );
		if( setting == self.m_console_details )
			set_console_details( self.m_config.toggle( setting ) );
	}

	void Client::save_settings_frame( void* client, const frame_event_t& event ) {
		auto& self = *static_cast< Client* >( client );
		self.m_save_wait += event.m_frame_time;
		if( self.m_save_wait < save_interval )
			return;

		self.m_save_wait = 0.0f;
		self.m_config.save( );
	}

	std::string Client::core_folder( ) {
		const std::uintptr_t base   = os::module_containing( reinterpret_cast< const void* >( &core_folder ) );
		const std::string    folder = folder_of( base ? os::module_path( base ) : std::string{ } );

		return folder.empty( ) ? std::string{ "." } : folder;
	}

	std::string Client::game_root( ) {
		// the folder holding bin: <game>/bin/engine.dll on Windows,
		// <game>/bin/linux32/engine.so on Linux.
		const std::uintptr_t engine = os::find_module( game::portal2_engine_signatures( ).engine_module );
		const std::string    path   = engine ? os::module_path( engine ) : std::string{ };
		for( std::filesystem::path folder                          = std::filesystem::u8path( path ).parent_path( );
		     !path.empty( ) && folder.has_relative_path( ); folder = folder.parent_path( ) ) {
			const std::string name = folder.filename( ).u8string( );
			if( name.size( ) == 3 && ( name[ 0 ] | 0x20 ) == 'b' && ( name[ 1 ] | 0x20 ) == 'i' &&
			    ( name[ 2 ] | 0x20 ) == 'n' )
				return folder.parent_path( ).u8string( );
		}
		return { };
	}

	void Client::require_ui( feature_t which, const char* document, bool ( *install )( Client& client ) ) {
		std::error_code error;
		const char*     name = feature_info( which ).m_name;
		if( !game( ).m_render.installed( ) )
			m_errors.emplace_back( std::string{ name } + " unavailable: the UI can't draw" );
		else if( !std::filesystem::is_regular_file( std::filesystem::u8path( m_ui_folder ) / document, error ) )
			m_errors.emplace_back( std::string{ name } + " unavailable: ui/" + document + " is missing" );
		else
			require( which, install( *this ),
			         ( std::string{ name } + " couldn't start: the UI refused its document or data" ).c_str( ) );
	}

	void Client::require( bool installed, const char* error ) {
		if( !installed )
			m_errors.emplace_back( error );
	}

	void Client::require( feature_t which, bool installed, const char* error ) {
		m_available[ static_cast< std::size_t >( which ) ] = installed;
		require( installed, error );
	}

	void Client::feature_failed( feature_t which, const char* why ) {
		m_available[ static_cast< std::size_t >( which ) ] = false;
		m_errors.emplace_back( std::string{ feature_info( which ).m_name } + " unavailable: " + why );
		apply_enabled_state( );
	}

	bool Client::run_command( const char* command ) {
		return game( ).m_engine.run_command( command );
	}

	bool Client::solo_coop_run( ) const noexcept {
		return m_game_state.m_map[ 0 ] && !m_game_state.m_challenge_mode && cm::coop_map( m_game_state.m_map ) &&
		       game( ).m_engine.coop_partner( ) == coop_partner_t::splitscreen &&
		       run( ).m_fullgame.category( ).m_session == fullgame::session_t::splitscreen;
	}

	void Client::resume_after_restart( const game_restart::resume_t& resume ) {
		loading( ).m_resume  = resume;
		loading( ).m_resumed = true;
	}

	void Client::start_instant( bool instant ) noexcept {
		loading( ).m_instant_start = instant;
	}

	void Client::set_mode( run_mode_t mode ) {
		if( mode == m_mode )
			return;

		// in coop the P2SR host's mode is both players'.
		if( coop( ).m_coop_link.host_leads_mode( ) ) {
			m_ui.toast( "In coop, the host picks Run or Practice mode", toast_t::info );
			return;
		}

		apply_mode( mode );
	}

	void Client::follow_host_mode( void* client, run_mode_t mode ) {
		static_cast< Client* >( client )->apply_mode( mode );
	}

	void Client::apply_mode( run_mode_t mode ) {
		if( mode == m_mode )
			return;

		const run_mode_t previous = m_mode;
		m_mode                    = mode;
		apply_enabled_state( );
		m_events.dispatch( mode_changed_event_t{ mode, previous } );
	}

	int Client::feature( feature_t which ) const noexcept {
		const auto index = static_cast< std::size_t >( which );
		return index < feature_count ? m_features[ index ] : 0;
	}

	bool Client::set_feature( feature_t which, int value ) {
		const auto index = static_cast< std::size_t >( which );
		if( index >= feature_count || value < 0 || value > feature_table[ index ].m_maximum )
			return false;

		if( value && !m_available[ index ] )
			return false;

		if( settings( ).m_feature_settings.section_lock( which ) )
			return false;

		// loaded at the start only: the setting changes, the row stays what
		// this run has.
		if( settings::start_only( which ) )
			return settings( ).m_feature_settings.set( which, value );

		m_features[ index ] = value;
		apply_enabled_state( );

		// a menu's switch or p2sr_feature: the settings row follows and is saved.
		settings( ).m_feature_settings.set( which, value );
		return true;
	}

	bool Client::feature_available( feature_t which ) const noexcept {
		const auto index = static_cast< std::size_t >( which );
		return index < feature_count && m_available[ index ];
	}

	bool Client::feature_active( feature_t which ) const noexcept {
		const auto index = static_cast< std::size_t >( which );
		return index < feature_count &&
		       p2sr::feature_active( which, m_features[ index ], m_available[ index ], m_mode );
	}

	run_status_t Client::run_status( ) const noexcept {
		return run_mode::setup_run_status( m_mode, m_features, m_available );
	}

	// each feature member follows its row: one line per feature,
	// m_x.set_enabled( feature_active( feature_t::x ) ).
	void Client::apply_enabled_state( ) noexcept {
		demos( ).m_demos.set_enabled( feature_active( feature_t::auto_demos ) );
		game( ).m_hide_stock_menu.set_enabled( feature_active( feature_t::hide_stock_menu ) );
		loading( ).m_loading.set_enabled( feature_active( feature_t::loading_screen ) );
		game( ).m_hide_cm_popup.set_enabled( feature_active( feature_t::hide_cm_popup ) );
		run( ).m_timer.set_enabled( feature_active( feature_t::cm_timer ) );
		run( ).m_restart.set_auto( feature_active( feature_t::auto_restart ) );
		run( ).m_ghost.set_enabled( feature_active( feature_t::pb_ghost ) );
		hud( ).m_hud.set_enabled( feature_active( feature_t::hud ) );
		menus( ).m_menu.set_enabled( feature_active( feature_t::main_menu ) );
		menus( ).m_cm.set_enabled( feature_active( feature_t::main_menu ) );
		menus( ).m_fullgame_menu.set_enabled( feature_active( feature_t::main_menu ) );
		menus( ).m_practice.set_enabled( feature_active( feature_t::main_menu ) );
		demos( ).m_demos_screen.set_enabled( feature_active( feature_t::main_menu ) );
		demos( ).m_playback.set_enabled( feature_active( feature_t::main_menu ) );
		menus( ).m_boards.set_enabled( feature_active( feature_t::leaderboards ) );
		run( ).m_fullgame.set_enabled( feature_active( feature_t::autosplitter ) );
		run( ).m_fullgame.set_load_removal( feature_active( feature_t::load_removal ) );
		tools( ).m_trigger_tools.set_editor_enabled( feature_active( feature_t::trigger_editor ) );
		tools( ).m_trigger_tools.set_view_enabled( feature_active( feature_t::trigger_view ) );
		hud( ).m_crosshair.set_enabled( feature_active( feature_t::custom_crosshair ),
		                                feature_active( feature_t::custom_quickhud ) );
		coop( ).m_recorded_partner.set_enabled( feature_active( feature_t::recorded_partner ) );
		tools( ).m_viewsnaps.set_enabled( feature_active( feature_t::viewsnaps ) );
		hud( ).update_stock_crosshair( );
		menus( ).m_pause_takeover.set_enabled( feature_active( feature_t::pause_menu ) );
		menus( ).m_pause.set_enabled( feature_active( feature_t::pause_menu ) );
		coop( ).m_match_lobby.set_enabled( feature_active( feature_t::coop_lobby ) );
		coop( ).m_coop_lobby.set_enabled( feature_active( feature_t::coop_lobby ) );
		coop( ).m_coop_link.set_enabled( feature_active( feature_t::coop_link ) );

		// the host swap talks over the link and acts through the lobby.
		coop( ).m_host_swap.set_enabled( feature_active( feature_t::coop_lobby ) &&
		                                 feature_active( feature_t::coop_link ) );
		menus( ).m_console_takeover.set_enabled( feature_active( feature_t::console ) );
		menus( ).m_console.set_enabled( feature_active( feature_t::console ) );

		// Run mode mounts only the modpacks it allows.
		mods( ).m_modpacks.set_approved_only( m_mode == run_mode_t::run );
		mods( ).m_modpacks.set_enabled( feature_active( feature_t::modpacks ) );
		mods( ).m_modpacks_page.refresh( );

		// the matcher has no switch: off, it holds no set (the next map load
		// reads one again), and the settings screen just closes.
		if( !feature_active( feature_t::triggers ) )
			tools( ).m_triggers.clear( );
		if( !feature_active( feature_t::settings_screen ) && m_ui.showing( settings::SettingsScreen::screen_id ) )
			settings( ).m_settings.close( );
		if( !feature_active( feature_t::settings_screen ) && m_ui.showing( mods::ModsScreen::screen_id ) )
			mods( ).m_mods_screen.close( );
		if( !feature_active( feature_t::settings_screen ) && m_ui.showing( modpacks::ModpacksPage::screen_id ) )
			mods( ).m_modpacks_page.close( );
		if( !feature_active( feature_t::settings_screen ) && settings( ).m_game_options.showing( ) )
			settings( ).m_game_options.close( );

		// the menu's status bar follows the features, and the run badge
		// (HUD and menu) follows the mode and the features.
		const char* menu_status[]{ "Auto demos", "Split triggers" };
		const bool  menu_on[]{ feature_active( feature_t::auto_demos ), feature_active( feature_t::triggers ) };
		menus( ).m_menu.set_status( menu_status, menu_on, 2 );
		settings( ).follow_funnel( );
		run( ).m_run_mode.update( m_mode, m_features, m_available );

		// the rows fixes/ serves (the performance rows and hold_fov): each fix
		// gets its row's value while the row is active (on, installed, allowed
		// in this mode), else 0.
		feature_values_t fixes{ };
		for( std::size_t index = 0; index < feature_count; ++index ) {
			if( fixes_row( index ) && feature_active( static_cast< feature_t >( index ) ) )
				fixes[ index ] = m_features[ index ];
		}
		game( ).m_fixes.apply( fixes );
	}

	demos::stamp::place_t Client::place_stamp( const Config& config, const settings::FeatureSettings& rows,
	                                           setting_id_t setting, const settings::exception_t* place,
	                                           const std::string& trigger ) {
		char value[ 32 ]{ };
		std::snprintf( value, sizeof( value ), "%.6g", rows.acting( setting ) );
		const setting_info_t* info = config.info( setting );
		return { info ? info->m_name : "", value, place ? settings::place_text( place->m_place ) : std::string{ },
		         trigger };
	}
}
