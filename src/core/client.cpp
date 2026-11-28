#include "client.h"

#include "console.h"
#include "store_schema.h"
#include "version.h"
#include "os.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>

namespace p2sr {

	Client g_client;

	namespace {
		// <the folder the core library is in>/ui: the documents and the theme.
		std::string ui_folder( ) {
			const std::uintptr_t base  = os::module_containing( reinterpret_cast< const void* >( &ui_folder ) );
			std::string          path  = base ? os::module_path( base ) : std::string{ };
			const std::size_t    slash = path.find_last_of( '/' );
			path                       = slash == std::string::npos ? std::string{ "." } : path.substr( 0, slash );

			return path + "/ui";
		}

		// non-PB demos kept by default; PBs are always kept.
		constexpr const char* demos_keep_setting{ "demos_keep" };
		constexpr double      demos_keep_default{ 100.0 };

		// the engine bridge serves p2sr_status from the console.
		void print_client_status( void* client, EngineBridge::print_fn_t print, void* context ) {
			static_cast< const Client* >( client )->print_status( print, context );
		}

		// a row of the performance group, the rows p2sr_performance switches.
		bool performance_row( std::size_t index ) noexcept {
			return feature_table[ index ].m_group == feature_group_t::performance;
		}

		// a whole non-negative decimal number; anything else is rejected
		// rather than coerced (docs/style.md).
		bool parse_value( const char* text, int& value ) noexcept {
			if( !text || !text[ 0 ] )
				return false;

			long parsed{ };
			for( const char* character = text; *character; ++character ) {
				if( *character < '0' || *character > '9' )
					return false;
				parsed = parsed * 10 + ( *character - '0' );
				if( parsed > 1000000 )
					return false;
			}

			value = static_cast< int >( parsed );
			return true;
		}

		// the feature with this name, or feature_count.
		std::size_t find_feature( const char* name ) noexcept {
			if( !name )
				return feature_count;

			std::size_t index = 0;
			while( index < feature_count && std::strcmp( feature_table[ index ].m_name, name ) != 0 )
				++index;
			return index;
		}
	}

	bool EngineDemoRecorder::start( const char* name ) {
		if( !m_engine || !name || !name[ 0 ] )
			return false;

		std::error_code error;
		std::filesystem::create_directories( std::filesystem::u8path( m_folder ), error );
		// one kind of separator, the OS's own.
		const std::string path = ( std::filesystem::u8path( m_folder ) / name ).make_preferred( ).u8string( );
		return m_engine->start_recording( path.c_str( ) );
	}

	void EngineDemoRecorder::stop( ) {
		if( m_engine )
			m_engine->stop_recording( );
	}

	std::string EngineDemoRecorder::finished_path( const char* name ) {
		return m_folder + "/" + ( name ? name : "" ) + ".dem";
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
		m_errors.clear( );
		m_available.fill( false );

		// the folder may not exist on first start. if it can't be made, the
		// config and store below fail and say so in p2sr_status.
		std::error_code error;
		std::filesystem::create_directories( std::filesystem::u8path( m_user_data ), error );

		install_features( );
		apply_enabled_state( );
		m_started = true;
		return true;
	}

	// every feature validates its own signatures and stays off on failure; a
	// failure is listed under p2sr_status issues. a feature member installs
	// here with require( feature_t::x, m_x.install( ... ), "reason" ).
	void Client::install_features( ) {
		// settings and history come first: features read their settings and
		// write attempts while they install.
		require( m_config.load( m_user_data.c_str( ) ), "config file unreadable; using defaults" );
		require( m_store.open( m_user_data.c_str( ) ), "run history unavailable" );

		// a damaged history file was moved aside and a fresh one started.
		std::string moved_to;
		if( last_store_recovery( moved_to ) )
			m_errors.emplace_back( "run history was damaged and moved to " + moved_to + "; a new one was started" );

		// the UI draws through the game's D3D9 device once it exists; the
		// documents live next to the core in ui/. whether the renderer chain
		// is right is only known later, so the hook reports that itself.
		std::error_code log_error;
		std::filesystem::create_directories( std::filesystem::u8path( m_user_data ) / "logs", log_error );
		const std::string ui_log = ( std::filesystem::u8path( m_user_data ) / "logs" / "ui.log" ).u8string( );
		require( m_render.install( ui_folder( ).c_str( ), ui_log.c_str( ) ), "UI unavailable: the render hook couldn't start" );

		// the engine bridge fires the game events and fills m_game_state. it
		// waits for the engine in the background, so which of its pieces
		// failed is only known later; it reports those itself.
		require( m_engine.install( m_events, m_game_state, &print_client_status, this ), "game events unavailable: the engine bridge couldn't start" );

		// the performance fixes install on the game thread at the first frame
		// (Fixes::start), so every performance row stays unavailable until
		// fixes_installed( ) fills them in from what actually installed.
		const Fixes::host_t fixes_host{
		    this,
		    []( void* client ) {
			    static_cast< Client* >( client )->fixes_installed( );
		    },
		    []( void* client, const sdk::CCommand& command ) {
			    static_cast< Client* >( client )->feature_command( command );
		    },
		    []( void* client, const sdk::CCommand& command ) {
			    static_cast< Client* >( client )->performance_command( command );
		    },
		};
		// on an OS without the fixes' signatures (Linux until task 3.9) every
		// performance row just stays unavailable in p2sr_status.
		if( fixes_supported( ) )
			require( m_fixes.start( m_events, m_user_data.c_str( ), fixes_host ), "performance fixes couldn't start" );
		// automatic demos record through the bridge; the files stay in the
		// user data folder.
		const std::string demo_folder = ( std::filesystem::u8path( m_user_data ) / "demos" ).u8string( );
		setting_id_t      keep        = m_config.find( demos_keep_setting );
		if( keep == invalid_setting )
			keep = m_config.add( { demos_keep_setting, "client", "Demos", "Demos to keep", "How many demos that aren't personal bests are kept; 0 keeps them all.",
			                       setting_type_t::integer, demos_keep_default, 0.0, 100000.0, nullptr, false } );
		m_demo_recorder.connect( &m_engine, demo_folder + "/recording" );
		demos::demos_sources_t demo_sources{ };
		demo_sources.m_events   = &m_events;
		demo_sources.m_store    = &m_store;
		demo_sources.m_recorder = &m_demo_recorder;
		demo_sources.m_folder   = demo_folder;
		demo_sources.m_keep     = static_cast< std::size_t >( keep == invalid_setting ? demos_keep_default : m_config.integer( keep ) );
		require( feature_t::auto_demos, m_demos.install( demo_sources ), "automatic demos unavailable: no demos folder" );
		// front-end trims; on an OS without their values the rows just stay
		// unavailable in p2sr_status.
		if( HideWorkshop::supported( ) )
			require( feature_t::hide_workshop, m_hide_workshop.install( m_events ), "hide_workshop couldn't start" );
	}

	void Client::require( bool installed, const char* error ) {
		if( !installed )
			m_errors.emplace_back( error );
	}

	void Client::require( feature_t which, bool installed, const char* error ) {
		m_available[ static_cast< std::size_t >( which ) ] = installed;
		require( installed, error );
	}

	void Client::shutdown( ) {
		if( !m_started )
			return;

		// the engine bridge goes first: no game event reaches a feature
		// that is being removed. features go next, in the reverse of their
		// install order, so none of them runs against the shared services
		// below after they are gone.
		m_engine.remove( );

		// the performance fixes hand mat_queue_mode back and take their
		// patches out; no other feature depends on them.
		m_fixes.remove( );
		// a recording still running stops when the game disconnects; Demos
		// moves what it has and its worker finishes.
		m_demos.remove( );
		m_hide_workshop.remove( );

		// screens and HUD elements reference feature data models.
		m_ui.close_all( );

		// the render hook stops drawing and shuts RmlUi down before the
		// store goes, and after every feature that owns a screen.
		m_render.remove( );

		// the store finishes its queued writes last, after every feature that
		// records attempts or demos is removed.
		m_store.close( );
		m_available.fill( false );
		m_started = false;
	}

	void Client::set_mode( run_mode_t mode ) {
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

		m_features[ index ] = value;
		apply_enabled_state( );
		return true;
	}

	bool Client::feature_available( feature_t which ) const noexcept {
		const auto index = static_cast< std::size_t >( which );
		return index < feature_count && m_available[ index ];
	}

	bool Client::feature_active( feature_t which ) const noexcept {
		const auto index = static_cast< std::size_t >( which );
		return index < feature_count && p2sr::feature_active( which, m_features[ index ], m_available[ index ], m_mode );
	}

	run_status_t Client::run_status( ) const noexcept {
		return strictest_run_status( m_features, m_available, m_mode );
	}

	// each feature member follows its row: one line per feature,
	// m_x.set_enabled( feature_active( feature_t::x ) ).
	void Client::apply_enabled_state( ) noexcept {
		m_demos.set_enabled( feature_active( feature_t::auto_demos ) );
		m_hide_workshop.set_enabled( feature_active( feature_t::hide_workshop ) );
		// the performance rows: each fix gets its row's value while the row is
		// active (on, installed, allowed in this mode), else 0.
		feature_values_t performance{ };
		for( std::size_t index = 0; index < feature_count; ++index ) {
			if( performance_row( index ) && feature_active( static_cast< feature_t >( index ) ) )
				performance[ index ] = m_features[ index ];
		}
		m_fixes.apply( performance );
	}

	// the fixes installed on the game thread: their rows become available,
	// their failures join the install failures, and every fix gets its row.
	void Client::fixes_installed( ) {
		for( std::size_t index = 0; index < feature_count; ++index ) {
			if( performance_row( index ) )
				m_available[ index ] = m_fixes.available( static_cast< feature_t >( index ) );
		}
		for( std::size_t index = 0; index < m_fixes.problem_count( ); ++index )
			m_errors.emplace_back( m_fixes.problem( index ) );

		apply_enabled_state( );
	}

	// p2sr_performance, p2boost_enable's global A/B switch: 0 switches every
	// performance row off and remembers the values, 1 brings them back (or the
	// defaults). the rows themselves change, so the run-status badge follows.
	void Client::set_performance( bool on ) {
		if( !on ) {
			if( !m_performance_off ) {
				m_performance_saved = m_features;
				m_performance_off   = true;
			}
			for( std::size_t index = 0; index < feature_count; ++index ) {
				if( performance_row( index ) )
					m_features[ index ] = 0;
			}
		} else {
			const feature_values_t source = m_performance_off ? m_performance_saved : default_features( );
			for( std::size_t index = 0; index < feature_count; ++index ) {
				if( performance_row( index ) )
					m_features[ index ] = source[ index ];
			}
			m_performance_off = false;
		}

		apply_enabled_state( );
	}

	void Client::performance_command( const sdk::CCommand& command ) {
		if( command.ArgC( ) == 1 ) {
			bool any{ };
			for( std::size_t index = 0; index < feature_count; ++index )
				any = any || ( performance_row( index ) && feature_active( static_cast< feature_t >( index ) ) );
			console_print( "[p2sr] performance fixes %s (p2sr_performance 0|1)\n", any ? "on" : "off" );
			return;
		}

		const char* text = command.Arg( 1 );
		if( command.ArgC( ) != 2 || !text || ( text[ 0 ] != '0' && text[ 0 ] != '1' ) || text[ 1 ] ) {
			console_print( "[p2sr] usage: p2sr_performance 0|1\n" );
			return;
		}

		set_performance( text[ 0 ] == '1' );
		console_print( "[p2sr] performance fixes %s; run status %s\n", text[ 0 ] == '1' ? "on" : "off", run_status_name( run_status( ) ) );
	}

	// p2sr_feature [name] [value]: list every row, or read or set one, as
	// p2boost_fix does for its fixes.
	void Client::feature_command( const sdk::CCommand& command ) {
		const auto print_row = [ this ]( std::size_t index, bool described ) {
			const auto  which = static_cast< feature_t >( index );
			const char* state = !m_available[ index ]     ? "unavailable"
			                    : feature_active( which ) ? "active"
			                    : m_features[ index ]     ? "off in run mode"
			                                              : "off";
			char        detail[ 160 ]{ };
			if( performance_row( index ) && m_available[ index ] )
				m_fixes.describe( which, detail, sizeof( detail ) );
			console_print( "[p2sr]   %-18s %4d  %-16s %s%s%s\n", feature_table[ index ].m_name, m_features[ index ], state,
			               run_status_name( feature_table[ index ].m_run_status ), detail[ 0 ] ? ", " : "", detail );
			if( described )
				console_print( "[p2sr]   %s (0..%d, default %d)\n", feature_table[ index ].m_help, feature_table[ index ].m_maximum,
				               feature_table[ index ].m_default );
		};

		if( command.ArgC( ) == 1 ) {
			for( std::size_t index = 0; index < feature_count; ++index )
				print_row( index, false );
			console_print( "[p2sr]   p2sr_feature <name> says what one does\n" );
			return;
		}

		const std::size_t index = find_feature( command.Arg( 1 ) );
		if( index == feature_count || command.ArgC( ) > 3 ) {
			console_print( "[p2sr] usage: p2sr_feature [name] [value]; run p2sr_feature for the list\n" );
			return;
		}

		if( command.ArgC( ) == 3 ) {
			int value{ };
			if( !parse_value( command.Arg( 2 ), value ) || value > feature_table[ index ].m_maximum ) {
				console_print( "[p2sr] usage: p2sr_feature %s <0..%d>\n", feature_table[ index ].m_name, feature_table[ index ].m_maximum );
				return;
			}
			if( !set_feature( static_cast< feature_t >( index ), value ) ) {
				console_print( "[p2sr] %s is unavailable on this build\n", feature_table[ index ].m_name );
				return;
			}

			// a performance row set by hand ends what p2sr_performance 0 remembered.
			if( performance_row( index ) )
				m_performance_off = false;
		}

		print_row( index, command.ArgC( ) == 2 );
	}

	void Client::print_status( print_fn_t print, void* context ) const {
		if( !print )
			return;

		char line[ 512 ];
		std::snprintf( line, sizeof( line ), "[p2sr] p2sr %s: %s, %s mode, run status %s%s", version( ),
		               m_started ? "started" : "not started", run_mode_name( m_mode ), run_status_name( run_status( ) ),
		               m_safe_mode ? ", safe mode" : "" );
		print( context, line );
		std::snprintf( line, sizeof( line ), "[p2sr]   user data  %s", m_user_data.empty( ) ? "(none)" : m_user_data.c_str( ) );
		print( context, line );

		for( std::size_t index = 0; index < feature_count; ++index ) {
			const auto  which = static_cast< feature_t >( index );
			const char* state = !m_available[ index ]     ? "unavailable"
			                    : feature_active( which ) ? "active"
			                    : m_features[ index ]     ? "off in run mode"
			                                              : "off";
			std::snprintf( line, sizeof( line ), "[p2sr]   %-18s %4d  %-16s %s", feature_table[ index ].m_name, m_features[ index ], state,
			               run_status_name( feature_table[ index ].m_run_status ) );
			print( context, line );
		}

		m_engine.print_status( print, context );

		// the render hook finds out late (after the engine loads) whether it
		// can draw; its problem joins the install failures.
		const char* render_problem = m_render.problem( );
		if( m_errors.empty( ) && !render_problem )
			return;

		print( context, "[p2sr]   issues:" );
		for( const std::string& error : m_errors ) {
			std::snprintf( line, sizeof( line ), "[p2sr]     - %s", error.c_str( ) );
			print( context, line );
		}
		if( render_problem ) {
			std::snprintf( line, sizeof( line ), "[p2sr]     - %s", render_problem );
			print( context, line );
		}
	}

}
