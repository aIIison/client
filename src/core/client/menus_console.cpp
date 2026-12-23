#include "menus_part.h"

#include "console.h"
#include "feature_table.h"
#include "game_part.h"
#include "game_state.h"
#include "run/run_mode.h"
#include "ui_backend.h"

#include <string>

// the client's console: what it reads from the game, how it pauses it, and how it takes the place of the game's own.
namespace p2sr {

	namespace {
		// what the console asks the game's engine.
		template < auto function >
		constexpr auto engine_callback = member_callback< &Client::game, &GamePart::m_engine, function >;
	}

	// it shows the game's console output and runs the game's console underneath. without the
	// engine bridge's capture it doesn't open, and the game's own console stays.
	void MenusPart::install_console( ) {
		m_client->require_ui( feature_t::console, console::Console::document,
		                      []( Client& client ) { return client.menus( ).start_console( ); } );
	}

	bool MenusPart::start_console( ) {
		if( !m_console.install( console_sources( ) ) )
			return false;

		// its key opens it over every screen.
		UiBackend::instance( ).set_shortcut_listener( &console::Console::on_shortcut, &m_console );

		return start_console_takeover( );
	}

	console::console_sources_t MenusPart::console_sources( ) const {
		console::console_sources_t sources{ };

		// what the console works with.
		sources.m_ui           = &m_client->ui( );
		sources.m_events       = &m_client->events( );
		sources.m_config       = &m_client->config( );
		sources.m_context      = m_client;
		sources.m_history_path = m_client->user_data( ) + "/console_history.txt";

		// the game's output, commands, variables and binds. the arguments are the game's own
		// completion, such as map names for map.
		sources.m_log       = engine_callback< &EngineBridge::console_log >;
		sources.m_commands  = engine_callback< &EngineBridge::visit_console_commands >;
		sources.m_arguments = engine_callback< &EngineBridge::visit_command_arguments >;
		sources.m_value     = engine_callback< &EngineBridge::console_variable >;
		sources.m_binding   = engine_callback< &EngineBridge::key_binding >;

		// running a line: a typed one is echoed.
		sources.m_run   = menus_callback< &MenusPart::run_typed_line >;
		sources.m_apply = member_callback< &Client::run_command >;

		// the game's pause under it, and its key.
		sources.m_pause       = menus_callback< &MenusPart::pause_for_console >;
		sources.m_resume      = menus_callback< &MenusPart::resume_from_console >;
		sources.m_key_to_game = menus_callback< &MenusPart::console_key_to_game >;

		return sources;
	}

	// echoed the way the game's console echoes what is typed.
	void MenusPart::run_typed_line( const char* line ) {
		console_print( "] %s\n", line );
		m_client->run_command( line );
	}

	// -- the game's pause --

	// it pauses a level as the stock console does, with no menu over it.
	bool MenusPart::pause_for_console( ) {
		const game_state_t& state = m_client->game_state( );

		// is a map running?
		if( !state.m_map[ 0 ] || state.m_loading )
			return false;

		// is it paused already?
		if( m_pause_takeover.game_ui_visible( ) )
			return false;

		return m_console_takeover.pause_game( );
	}

	void MenusPart::resume_from_console( ) {
		// is the game still paused, and by the console alone?
		if( !m_pause_takeover.game_ui_visible( ) || m_pause.showing( ) )
			return;

		// at once, as the stock panel's own close; else with a command, which waits its turn.
		if( !m_console_takeover.resume_game( ) )
			resume_game( );
	}

	// in a running level with no screen up, the key's own bind opens the console through the takeover.
	bool MenusPart::console_key_to_game( ) const {
		const game_state_t& state = m_client->game_state( );

		// is a map running?
		if( !state.m_map[ 0 ] || state.m_loading )
			return false;

		// would the bind open the client's console?
		if( !m_client->feature_active( feature_t::console ) || !m_console_takeover.hooked( ) )
			return false;

		// is no screen up, neither the client's nor the game's?
		return !UiBackend::instance( ).wants_input( ) && !m_pause_takeover.game_ui_visible( );
	}

	// -- in place of the game's own panel --

	bool MenusPart::start_console_takeover( ) {
		// without it the console works all the same, from its key.
		if( !ConsoleTakeover::supported( ) ) {
			m_client->require( false, "console: the game's console panel can't be hidden on this OS yet; the "
			                          "console key opens the client's console" );

			return true;
		}

		ConsoleTakeover::sources_t takeover{ };

		// showconsole, toggleconsole and -console open the client's console.
		takeover.m_events  = &m_client->events( );
		takeover.m_context = m_client;
		takeover.m_open    = menus_callback< &MenusPart::open_console >;
		takeover.m_failed  = menus_callback< &MenusPart::console_takeover_failed >;

		// toggleconsole closes a console that paused, as it closes the stock panel.
		takeover.m_holding = menus_callback< &MenusPart::m_console, &console::Console::holding_pause >;
		takeover.m_hide    = menus_callback< &MenusPart::m_console, &console::Console::close_for_game >;

		return m_console_takeover.install( takeover );
	}

	bool MenusPart::open_console( ) {
		return m_client->feature_active( feature_t::console ) && m_console.open( );
	}

	// the client's console still opens with its key; only a scripted showconsole may show the game's panel.
	void MenusPart::console_takeover_failed( const char* why ) {
		const std::string problem = std::string{ "console: " } + why;

		m_client->require( false, problem.c_str( ) );
	}
}
