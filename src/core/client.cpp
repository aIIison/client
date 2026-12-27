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
#include "events.h"
#include "feature_table.h"
#include "files.h"
#include "game_modules.h"
#include "os.h"
#include "store_schema.h"
#include "text.h"
#include "ui.h"
#include "user_data.h"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <thread>

// the client: its start and install order, the feature rows and the mode.
namespace p2sr {
	namespace {
		// whether the client can write to the user data folder. it does what a save does, for up to half a second: an
		// antivirus may hold a new file for a moment.
		bool writable( const std::string& user_data ) {
			const std::string path = user_data + "/write_test.txt";

			for( int attempt = 0; attempt < 10; ++attempt ) {
				if( write_file( path, "1" ) ) {
					std::error_code ignored;
					std::filesystem::remove( std::filesystem::u8path( path ), ignored );

					return true;
				}

				std::this_thread::sleep_for( std::chrono::milliseconds{ 50 } );
			}

			return false;
		}
	}

	Client g_client;

	Client::Client( )
	    : m_game( std::make_unique< GamePart >( this ) ), m_loading( std::make_unique< LoadingPart >( this ) ),
	      m_settings( std::make_unique< SettingsPart >( this ) ), m_mods( std::make_unique< ModsPart >( this ) ),
	      m_run( std::make_unique< RunPart >( this ) ), m_tools( std::make_unique< ToolsPart >( this ) ),
	      m_hud( std::make_unique< HudPart >( this ) ), m_menus( std::make_unique< MenusPart >( this ) ),
	      m_demos( std::make_unique< DemosPart >( this ) ), m_coop( std::make_unique< CoopPart >( this ) ),
	      m_imports( std::make_unique< ImportPart >( this ) ) {
	}

	Client::~Client( ) {
		shutdown( );
	}

	// -- the start --

	bool Client::startup( const startup_t& startup ) {
		if( m_started )
			return true;

		// every file the client writes lives in the user data folder; without one there is nowhere safe to keep
		// anything.
		if( !startup.m_user_data || !startup.m_user_data[ 0 ] )
			return false;

		// how this start was asked for, and nothing left over from an earlier one.
		m_user_data = startup.m_user_data;
		m_safe_mode = startup.m_safe_mode;
		m_test_mode = startup.m_test_mode;
		m_errors.clear( );
		m_available.fill( false );
		run( ).m_start_map[ 0 ] = '\0';

		// every start is in run mode: practice is chosen again each session.
		m_mode = run_mode_t::run;

		// the folder may not exist on first start. if it can't be made, the config and store below fail and say so in
		// p2sr_status.
		std::error_code error;
		std::filesystem::create_directories( std::filesystem::u8path( m_user_data ), error );

		// the logs folder, made here first for every log the client writes.
		const std::string logs = m_user_data + "/logs";
		std::filesystem::create_directories( std::filesystem::u8path( logs ), error );

		// DXVK writes its log next to the game executable unless told otherwise; it reads this when the renderer loads,
		// after start-up.
		os::set_environment_default( "DXVK_LOG_PATH", logs );

		// every feature goes in, then follows its row.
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

		// the challenge mode run, its triggers, ghost and coop link, and the fullgame timer.
		install_run( );

		// the HUD reads the timers; Settings lists every setting added so far.
		hud( ).install_hud( );
		settings( ).install_screen( );
		hud( ).install_editor( );
		settings( ).add_import_row( );
		settings( ).install_menu_sounds( );

		// the boards, before the screens that ask them.
		menus( ).install_boards( );
		install_menus( );

		// mods start last of the features, so they see every client setting and HUD element already in place.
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
		settings( ).install_about( );
		settings( ).install_preload( );
		settings( ).m_feature_settings.rows_added( );
	}

	void Client::install_config( ) {
		// settings and history come first: features read their settings and write attempts while they install.
		require( m_config.load( m_user_data.c_str( ) ), "config file unreadable; using defaults" );

		// a line the files couldn't read was skipped; the others loaded.
		for( std::size_t index = 0; index < m_config.skipped_count( ); ++index ) {
			early_log( "[p2sr] settings: skipped %s", m_config.skipped( index ) );
			m_errors.emplace_back( std::string{ "settings: skipped " } + m_config.skipped( index ) );
		}

		// changed settings are saved while the client runs.
		m_save_wait = 0.0f;

		require( m_events.add_listener< frame_event_t >( member_callback< &Client::save_settings >, this ),
		         "settings are saved only at map loads and shutdown: no room for their frame listener" );

		// the client's own detail lines in the console, before any feature prints one.
		m_console_details = m_config.add( console::details_setting_info( ) );
		set_console_details( m_config.toggle( m_console_details ) );

		require( m_console_details != invalid_setting &&
		             m_config.add_listener( member_callback< &Client::follow_console_details >, this ),
		         "Client details couldn't be added: the client's detail lines stay out of the console" );
	}

	void Client::install_store( ) {
		// where the folder can't be written, nothing the player does is kept.
		if( !writable( m_user_data ) ) {
			m_errors.emplace_back( "the user data folder can't be written: times and settings aren't saved" );
			m_ui.toast( "Your times and settings aren't saved: the client can't write to the user data folder",
			            toast_t::warning );
		}

		require( m_store.open( m_user_data.c_str( ) ), "run history unavailable" );

		// one session per client start: the menu's "This session" and the chambers' session attempts and best count
		// from here.
		if( m_store.opened( ) )
			m_store.begin_session( unix_time( ) );

		// a damaged history file was moved aside and a fresh one started.
		std::string moved_to;

		if( last_store_recovery( moved_to ) )
			m_errors.emplace_back( "run history was damaged and moved to " + moved_to + "; a new one was started" );
	}

	void Client::install_engine( ) {
		// the UI draws from the folder next to the core.
		m_ui_folder = core_folder( ) + "/ui";
		game( ).install_display( );
		game( ).install_bridge( m_game_state );

		// load_delay waits in map_loaded; whether the bridge hooked it is known at the first frame (connect_console).
		require( feature_t::load_delay, true, "" );

		// p2sr_feature goes next to p2sr_status once the bridge reached the console, on every OS and game, with or
		// without the performance fixes.
		require( m_events.add_listener< frame_event_t >( member_callback< &Client::connect_console >, this ),
		         "p2sr_feature is missing: no room for its frame listener" );

		// the modpacks, the performance fixes, and the demos' signature and recording.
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
		// the timer's attempts, a watched demo's splits, and what keeps a run from the boards.
		demos( ).install_start( );
		run( ).install_attempts( );
		demos( ).install_watched_run( );
		run( ).install_guard( );
		run( ).install_restart( );

		// the partner: the robot you play, their view, and a recorded one.
		coop( ).install_robot_switch( );
		coop( ).install_remote_view( );
		coop( ).install_recorded_partner( );

		// the practice tools, the split triggers, the ghost and the coop link.
		tools( ).install_practice( );
		loading( ).install_instant_savestates( );
		tools( ).install_viewsnaps( );
		tools( ).install_triggers( );
		run( ).install_ghost( );
		run( ).install_route_line( );
		run( ).install_instant_restart( );
		run( ).install_takeover( );
		coop( ).install_link( );

		// they hear a map load and a level start after everything above.
		run( ).follow_maps( );
		tools( ).install_base_sets( );
		run( ).follow_levels( );
		run( ).install_fullgame( );
		run( ).install_workshop( );
	}

	// the main menu and the screens it opens.
	void Client::install_menus( ) {
		menus( ).install_menu( );
		loading( ).install_splash( );

		if( !feature_available( feature_t::main_menu ) )
			return;

		// the screens the menu opens.
		demos( ).install_watch( );
		demos( ).install_playback( );
		menus( ).install_browser( );
		menus( ).install_finish( );
		menus( ).install_workshop_finish( );
		menus( ).install_fullgame( );
		menus( ).install_practice( );
		menus( ).install_partner_screen( );
		menus( ).install_workshop_page( );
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
	}

	// -- the first frame --

	void Client::connect_console( const frame_event_t& ) {
		// only once.
		m_events.remove_listener< frame_event_t >( member_callback< &Client::connect_console >, this );

		game( ).install_save_redirect( );
		tell_blocked_plugins( );

		// SDL has the player's layout only once the game's window is there.
		settings( ).read_keyboard( );
		menus( ).connect_workshop_page( );
		coop( ).connect_workshop( );

		// did the bridge hook the map loads load_delay waits in?
		if( !m_events.available( event_t::map_loaded ) )
			feature_failed( feature_t::load_delay,
			                "the engine bridge hears no map loads (LevelInitPostEntity isn't hooked)" );

		// without the console the bridge already lists that p2sr_status and its other commands are missing; these go
		// with them.
		game( ).add_commands( );
		settings( ).add_commands( );
		mods( ).add_commands( );
		run( ).add_commands( );
		tools( ).add_commands( );
		hud( ).add_commands( );
		menus( ).add_commands( );
		demos( ).add_commands( );
		coop( ).add_commands( );
		imports( ).add_commands( );
	}

	// the server plugins kept out while the engine started: told once, now the console and the UI are there.
	void Client::tell_blocked_plugins( ) {
		const blocked_plugins_t& blocked = game( ).m_plugin_block.blocked( );
		const std::size_t        plugins = blocked.m_count.load( std::memory_order_acquire );

		if( !plugins )
			return;

		// each by name in the console.
		for( std::size_t index = 0; index < plugins; ++index )
			console_print( "[p2sr] server plugin %s wasn't loaded: the client keeps server plugins out\n",
			               blocked.m_files[ index ] );

		// one toast for all of them; the list holds only so many, the rest are counted.
		const std::size_t total = plugins + blocked.m_dropped;
		char              toast[ 160 ];

		if( total == 1 ) {
			char name[ 64 ];

			plugin_name( blocked.m_files[ 0 ], name, sizeof( name ) );
			std::snprintf( toast, sizeof( toast ),
			               "Blocked the server plugin %s: P2SR Client doesn't load other plugins", name );
		}
		else {
			std::snprintf( toast, sizeof( toast ), "Blocked %u server plugins: P2SR Client doesn't load other plugins",
			               static_cast< unsigned >( total ) );
		}

		m_ui.toast( toast, toast_t::warning );
	}

	// -- while it runs --

	void Client::follow_console_details( setting_id_t setting ) {
		if( setting == m_console_details )
			set_console_details( m_config.toggle( setting ) );
	}

	void Client::save_settings( const frame_event_t& event ) {
		m_save_wait += event.m_frame_time;

		if( m_save_wait < save_interval )
			return;

		m_save_wait = 0.0f;
		m_config.save( );
	}

	bool Client::run_command( const char* command ) {
		return game( ).m_engine.run_command( command );
	}

	bool Client::solo_coop_run( ) const noexcept {
		// is a coop map loaded out of challenge mode?
		if( !m_game_state.m_map[ 0 ] || m_game_state.m_challenge_mode || !cm::coop_map( m_game_state.m_map ) )
			return false;

		// both robots are played in this game, under a Solo Co-op category.
		return game( ).m_engine.coop_partner( ) == coop_partner_t::splitscreen &&
		       run( ).m_fullgame.category( ).m_session == fullgame::session_t::splitscreen;
	}

	demos::stamp::place_t Client::place_stamp( const Config& config, const settings::FeatureSettings& rows,
	                                           setting_id_t setting, const settings::exception_t* place,
	                                           const std::string& trigger ) {
		const setting_info_t* info = config.info( setting );
		char                  value[ 32 ]{ };

		std::snprintf( value, sizeof( value ), "%.6g", rows.acting( setting ) );

		const std::string where = place ? settings::place_text( place->m_place ) : std::string{ };

		return { info ? info->m_name : "", value, where, trigger };
	}

	// -- a restart's start, before startup --

	void Client::resume_after_restart( const game_restart::resume_t& resume ) {
		loading( ).m_resume  = resume;
		loading( ).m_resumed = true;
	}

	void Client::start_instant( bool instant ) noexcept {
		loading( ).m_instant_start = instant;
	}

	// -- the folders --

	std::string Client::core_folder( ) {
		const std::uintptr_t base   = os::module_containing( reinterpret_cast< const void* >( &core_folder ) );
		const std::string    folder = folder_of( base ? os::module_path( base ) : std::string{ } );

		return folder.empty( ) ? std::string{ "." } : folder;
	}

	std::string Client::game_root( ) {
		// where is the engine?
		const std::uintptr_t engine = os::find_module( sdk::module_files::engine );
		const std::string    path   = engine ? os::module_path( engine ) : std::string{ };

		if( path.empty( ) )
			return { };

		// go up to the folder holding bin: <game>/bin/engine.dll on Windows, <game>/bin/linux32/engine.so on Linux.
		std::filesystem::path folder = std::filesystem::u8path( path ).parent_path( );

		while( folder.has_relative_path( ) ) {
			if( equal_without_case( folder.filename( ).u8string( ), "bin" ) )
				return folder.parent_path( ).u8string( );

			folder = folder.parent_path( );
		}

		return { };
	}

	// -- what installed and what didn't --

	void Client::require_ui( feature_t which, const char* document, bool ( *install )( Client& client ) ) {
		const std::string name = feature_info( which ).m_name;

		// can the UI draw at all?
		if( !game( ).m_render.installed( ) ) {
			m_errors.emplace_back( name + " unavailable: the UI can't draw" );
			return;
		}

		// is its document next to the core?
		std::error_code error;

		if( !std::filesystem::is_regular_file( std::filesystem::u8path( m_ui_folder ) / document, error ) ) {
			m_errors.emplace_back( name + " unavailable: ui/" + document + " is missing" );
			return;
		}

		require( which, install( *this ), ( name + " couldn't start: the UI refused its document or data" ).c_str( ) );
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

	// -- the mode --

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

	void Client::apply_mode( run_mode_t mode ) {
		if( mode == m_mode )
			return;

		const run_mode_t previous = m_mode;
		m_mode                    = mode;

		apply_enabled_state( );

		// what a development command left on has marked the run by now, and goes no further.
		if( mode == run_mode_t::run )
			run( ).end_development( );

		m_events.dispatch( mode_changed_event_t{ mode, previous } );
	}

	// -- the feature rows --

	int Client::feature( feature_t which ) const noexcept {
		const auto index = static_cast< std::size_t >( which );

		return index < feature_count ? m_features[ index ] : 0;
	}

	bool Client::set_feature( feature_t which, int value ) {
		const auto index = static_cast< std::size_t >( which );

		// does the row take this value?
		if( index >= feature_count || value < 0 || value > feature_table[ index ].m_maximum )
			return false;

		// a feature that didn't install can only go off, and a timer never does.
		if( value ? !m_available[ index ] : settings::always_on( which ) )
			return false;

		if( settings( ).m_feature_settings.section_lock( which ) )
			return false;

		// loaded at the start only: the setting changes, the row stays what this run has.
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

	// each feature member follows its row: one line per feature, m_x.set_enabled( feature_active( feature_t::x ) ).
	void Client::apply_enabled_state( ) noexcept {
		const bool menu_on = feature_active( feature_t::main_menu );

		// the run, its timer and the game's own menus and popups.
		demos( ).m_demos.set_enabled( feature_active( feature_t::auto_demos ) );
		game( ).m_hide_stock_menu.set_enabled( feature_active( feature_t::hide_stock_menu ) );
		loading( ).m_loading.set_enabled( feature_active( feature_t::loading_screen ) );
		game( ).m_hide_cm_popup.set_enabled( feature_active( feature_t::hide_cm_popup ) );
		run( ).m_timer.set_enabled( feature_active( feature_t::cm_timer ) );
		run( ).m_restart.set_auto( feature_active( feature_t::auto_restart ) );
		run( ).m_ghost.set_enabled( feature_active( feature_t::pb_ghost ) );
		hud( ).m_hud.set_enabled( feature_active( feature_t::hud ) );
		hud( ).enable_subtitles( feature_active( feature_t::karaoke_subtitles ) );
		demos( ).m_demo_stamps.content_hud_changed( );

		// while the route line's row is on, its run is kept in Run mode too: a PB set there leads through practice.
		run( ).m_route_line.set_enabled( feature_active( feature_t::route_line ) );
		run( ).m_ghost.set_needed( feature( feature_t::route_line ) != 0 );
		run( ).m_takeover.set_enabled( feature_active( feature_t::takeover ) );

		// the main menu's row covers every screen it opens.
		menus( ).m_menu.set_enabled( menu_on );
		menus( ).m_cm.set_enabled( menu_on );
		menus( ).m_fullgame_menu.set_enabled( menu_on );
		menus( ).m_practice.set_enabled( menu_on );
		menus( ).m_partner_screen.set_enabled( menu_on );
		menus( ).m_workshop_page.set_enabled( menu_on );
		demos( ).m_demos_screen.set_enabled( menu_on );
		demos( ).m_playback.set_enabled( menu_on );

		// the boards, the fullgame timer, and the tools in the level.
		menus( ).m_boards.set_enabled( feature_active( feature_t::leaderboards ) );
		run( ).m_fullgame.set_enabled( feature_active( feature_t::autosplitter ) && !coop( ).m_partner_session.active( ) );
		run( ).m_fullgame.set_load_removal( feature_active( feature_t::load_removal ) );
		tools( ).m_trigger_tools.set_editor_enabled( feature_active( feature_t::trigger_editor ) );
		tools( ).m_trigger_tools.set_view_enabled( feature_active( feature_t::trigger_view ) );
		hud( ).m_crosshair.set_enabled( feature_active( feature_t::custom_crosshair ),
		                                feature_active( feature_t::custom_quickhud ) );
		coop( ).m_recorded_partner.set_enabled( feature_active( feature_t::recorded_partner ) );
		tools( ).m_viewsnaps.set_enabled( feature_active( feature_t::viewsnaps ) );
		hud( ).update_stock_crosshair( );

		// the pause menu, the coop screens and the console.
		menus( ).m_pause_takeover.set_enabled( feature_active( feature_t::pause_menu ) );
		menus( ).m_pause.set_enabled( feature_active( feature_t::pause_menu ) );
		coop( ).m_match_lobby.set_enabled( feature_active( feature_t::coop_lobby ) );
		coop( ).m_coop_lobby.set_enabled( feature_active( feature_t::coop_lobby ) );
		coop( ).m_community_hold.set_enabled( feature_active( feature_t::coop_lobby ) );
		coop( ).m_coop_link.set_enabled( feature_active( feature_t::coop_link ) );

		// the host swap talks over the link and acts through the lobby.
		coop( ).m_host_swap.set_enabled( feature_active( feature_t::coop_lobby ) &&
		                                 feature_active( feature_t::coop_link ) );
		menus( ).m_console_takeover.set_enabled( feature_active( feature_t::console ) );
		menus( ).m_console.set_enabled( feature_active( feature_t::console ) );

		// Run mode leaves out a modpack that changes collision.
		mods( ).m_modpacks.set_approved_only( m_mode == run_mode_t::run );
		mods( ).m_modpacks.set_enabled( feature_active( feature_t::modpacks ) );
		mods( ).m_modpacks_page.refresh( );

		// the matcher has no switch: off, it holds no set, and the next map load reads one again.
		if( !feature_active( feature_t::triggers ) )
			tools( ).m_triggers.clear( );

		// the settings screen has none either: off, it just closes.
		if( !feature_active( feature_t::settings_screen ) )
			close_settings_screens( );

		// the menu's status bar follows the features.
		const char* status_names[]{ "Record every attempt", "Split triggers" };
		const bool  status_on[]{ feature_active( feature_t::auto_demos ), feature_active( feature_t::triggers ) };

		menus( ).m_menu.set_status( status_names, status_on, 2 );
		settings( ).follow_funnel( );

		// the run badge (HUD and menu) follows the mode and the features.
		run( ).m_run_mode.update( m_mode, m_features, m_available );

		// the rows fixes/ serves (the performance rows and hold_fov): each fix gets its row's value while the row is
		// active (on, installed, allowed in this mode), else 0.
		feature_values_t fixes{ };

		for( std::size_t index = 0; index < feature_count; ++index ) {
			if( fixes_row( index ) && feature_active( static_cast< feature_t >( index ) ) )
				fixes[ index ] = m_features[ index ];
		}

		game( ).m_fixes.apply( fixes );
	}

	// Settings and the pages in its navigation, whichever is open.
	void Client::close_settings_screens( ) {
		if( m_ui.showing( settings::SettingsScreen::screen_id ) )
			settings( ).m_settings.close( );

		if( m_ui.showing( mods::ModsScreen::screen_id ) )
			mods( ).m_mods_screen.close( );

		if( settings( ).m_game_options.showing( ) )
			settings( ).m_game_options.close( );
	}
}
