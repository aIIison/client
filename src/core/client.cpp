#include "client.h"

#include "bridge/engine_bridge.h"
#include "callback.h"
#include "clock.h"
#include "console.h"
#include "coop/coop_link.h"
#include "core_start.h"
#include "files.h"
#include "game_display.h"
#include "game_modules.h"
#include "leaderboard.h"
#include "os.h"
#include "run/run_mode.h"
#include "settings/feature_settings.h"
#include "settings/menu_sounds.h"
#include "store_schema.h"
#include "text.h"
#include "user_data.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <thread>

// the client's start and end, the mode and the feature rows. what goes in and out in between says so itself
// (component.h).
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

	Client::Client( ) : m_game( std::make_unique< EngineBridge >( ) ) {
	}

	Client::~Client( ) {
		shutdown( );
	}

	Components& Client::components( ) const {
		if( !m_components )
			m_components = std::make_unique< Components >( const_cast< Client& >( *this ) );

		return *m_components;
	}

	// -- the start --

	bool Client::startup( const startup_t& startup ) {
		if( m_started )
			return true;

		// every file the client writes lives in the user data folder; without one there is nowhere safe to keep
		// anything.
		if( !startup.m_user_data || !startup.m_user_data[ 0 ] )
			return false;

		// how this start was asked for, and nothing left over from an earlier one. every start is in run mode: practice
		// is chosen again each session.
		m_user_data = startup.m_user_data;
		m_safe_mode = startup.m_safe_mode;
		m_mode      = run_mode_t::run;
		m_features  = default_features( );
		m_available.fill( false );
		m_errors.clear( );

		m_test_script = startup.m_test_script ? startup.m_test_script : "";

		// neither folder may be there on the first start. if they can't be made, the config and the store fail below and
		// say so in p2sr_status.
		std::error_code error;
		std::filesystem::create_directories( std::filesystem::u8path( m_user_data + "/logs" ), error );

		// the settings and the history, which everything below reads.
		load_config( );
		open_store( );

		// a test reads what the player is told.
		if( test_mode( ) )
			ui( ).tell_toasts( []( void*, const char* text ) { console_print( "[p2sr] message: %s\n", text ); }, nullptr );

		// what the rest stands on, the game, and then everything else, each stage after the one before.
		components( ).install( stage_t::start );
		start_engine( );
		components( ).install( stage_t::demos, stage_t::mods );

		// every row follows its value from here on.
		get< settings::FeatureSettings >( ).rows_added( );
		apply_enabled_state( );
		m_started = true;

		return true;
	}

	void Client::load_config( ) {
		require( m_config.load( m_user_data.c_str( ) ), "config file unreadable; using defaults" );

		// a line the files couldn't read was skipped; the others loaded.
		for( std::size_t index = 0; index < m_config.skipped_count( ); ++index ) {
			early_log( "[p2sr] settings: skipped %s", m_config.skipped( index ) );
			m_errors.emplace_back( std::string{ "settings: skipped " } + m_config.skipped( index ) );
		}
	}

	void Client::open_store( ) {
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

	// the engine bridge fires the game's events and fills the state. it waits for the engine in the background, so which
	// of its pieces failed is only known later; it reports those itself. it serves p2sr_status too.
	void Client::start_engine( ) {
		require( m_game->install( m_events, m_game_state, member_callback< &Client::print_status >, this ),
		         "game events unavailable: the engine bridge couldn't start" );

		require( m_events.add_listener< frame_event_t >( member_callback< &Client::first_frame >, this ),
		         "performance fixes and the console's commands couldn't start: no room for their frame listener" );

		require( m_events.add_listener< client_shutdown_event_t >( member_callback< &Client::game_quits >, this ),
		         "a quit can crash: no room for the listener that leaves the graphics device" );
	}

	// -- while the game runs --

	void Client::first_frame( const frame_event_t& ) {
		m_events.remove_listener< frame_event_t >( member_callback< &Client::first_frame >, this );

		portal2_modules_t modules;
		modules.refresh( );

		// a game nobody knows gets no fixes.
		const bool known = game::active( ) || game::detect( modules );
		require( known, "performance fixes: the running game wasn't recognized; every fix is off" );

		if( known ) {
			components( ).install( stage_t::first_frame );
			get< GameDisplay >( ).fixes_are_in( );

			// they come out at the game's own shutdown (game_quits), while the modules they patch are still loaded.
			require( m_events.available( event_t::client_shutdown ),
			         "performance fixes: the engine bridge has no client_shutdown event; fixes stay in at quit" );
		}

		components( ).first_frame( );

		// every fix gets its row.
		apply_enabled_state( );
	}

	void Client::game_quits( const client_shutdown_event_t& ) {
		components( ).remove( stage_t::display );
		get< GameDisplay >( ).leave_device( );

		// the modules these patch are still loaded.
		components( ).remove( stage_t::first_frame );
	}

	// -- the end --

	void Client::shutdown( ) {
		if( !m_started )
			return;

		// a row that still changes has nothing to switch any more.
		m_started = false;

		// stop_core (core_start.h) calls this once the game's main has returned: the game has unloaded its modules, and
		// every CommandWrap, hook and patch below leaves that memory alone (ModuleWatch). the engine bridge goes first, so
		// no game event reaches a component that is going out.
		m_game->remove( );
		m_events.remove_listeners( this );

		// the leaderboard's worker writes into the store, and works for the boards, submitting and the update check, which
		// finish what it didn't get to.
		get< Leaderboard >( ).remove( );

		// the fixes are out since the game's own shutdown (game_quits), and its modules may be gone: those aren't touched.
		if( os::find_module( sdk::module_files::client ) )
			components( ).remove( stage_t::first_frame, stage_t::display );

		components( ).remove( stage_t::demos, stage_t::mods );

		// screens and HUD elements reference the components' data models.
		m_ui.close_all( );

		// what the session changed, the components' last values included; stop_core waits for the write.
		m_config.save( );
		components( ).remove( stage_t::start );

		// the store finishes its queued writes last, after everything that records attempts or demos.
		m_store.close( );
		m_available.fill( false );
	}

	// -- the console --

	bool Client::run_command( const char* command ) {
		return m_game->run_command( command );
	}

	bool Client::variable_value( const char* name, float& value ) const {
		// p2sr_intensity is the display adjustments' command, not a cvar.
		if( name && std::strcmp( name, "p2sr_intensity" ) == 0 ) {
			const DisplayAdjustments& display = get< GameDisplay >( ).adjustments( );
			value                             = display.intensity( );

			return display.installed( );
		}

		// the menu sounds' rows are the client's settings.
		if( get< settings::MenuSounds >( ).value( name, value ) )
			return true;

		const sdk::ConVar* const variable = m_game->find_variable( name );

		if( !variable )
			return false;

		value = variable->GetFloat( );
		return true;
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

	void Client::require( bool installed, const char* error ) {
		if( !installed )
			m_errors.emplace_back( error );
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
		if( get< coop::Link >( ).host_leads_mode( ) ) {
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
		m_events.dispatch( mode_changed_event_t{ mode, previous } );
	}

	// -- the feature rows --

	int Client::feature( feature_t which ) const noexcept {
		const auto index = static_cast< std::size_t >( which );

		return index < feature_count( ) ? m_features[ index ] : 0;
	}

	bool Client::set_feature( feature_t which, int value ) {
		const auto index = static_cast< std::size_t >( which );

		// does the row take this value?
		if( index >= feature_count( ) || value < 0 || value > feature_rows( )[ index ].m_maximum )
			return false;

		// a feature that didn't install can only go off, and a timer never does.
		if( value ? !m_available[ index ] : settings::always_on( which ) )
			return false;

		if( get< settings::FeatureSettings >( ).section_lock( which ) )
			return false;

		m_features[ index ] = value;
		apply_enabled_state( );

		// a menu's switch or p2sr_feature: the settings row follows and is saved.
		get< settings::FeatureSettings >( ).set( which, value );
		return true;
	}

	bool Client::feature_available( feature_t which ) const noexcept {
		const auto index = static_cast< std::size_t >( which );

		return index < feature_count( ) && m_available[ index ];
	}

	bool Client::feature_active( feature_t which ) const noexcept {
		const auto index = static_cast< std::size_t >( which );

		return index < feature_count( ) &&
		       p2sr::feature_active( which, m_features[ index ], m_available[ index ], m_mode );
	}

	void Client::report( Report& report ) const {
		components( ).report( report );
		game( ).report( report );
	}

	run_status_t Client::run_status( ) const noexcept {
		return run_mode::setup_run_status( m_mode, m_features, m_available );
	}

	void Client::apply_enabled_state( ) noexcept {
		components( ).follow( );
	}
}
