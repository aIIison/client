#include "menus_part.h"

#include "console.h"
#include "console_commands.h"
#include "feature_table.h"
#include "game_part.h"
#include "game_state.h"
#include "loading_part.h"
#include "part_callbacks.h"
#include "run/run_mode.h"
#include "settings_part.h"
#include "ui_backend.h"

#include <cstdint>
#include <string>

// the client's console: what it reads from the game, how it pauses it, and how it takes the place of the game's own.
namespace p2sr {

	namespace {
		// the value a variable starts with; null for a command.
		const char* variable_default( void* context, const char* name ) {
			sdk::ICvar* cvar = static_cast< Client* >( context )->game( ).m_engine.cvar( );
			if( !cvar || !name )
				return nullptr;

			// FindVar answers null for a command, whose fields aren't a value.
			const auto* variable = static_cast< const sdk::ConVar* >( cvar->FindVar( name ) );
			return variable ? variable->GetDefault( ) : nullptr;
		}

		// a custom action's name, beside the number that its line has.
		const char* argument_note( void* context, const char* line ) {
			std::uint32_t id{ };
			if( !custom_actions::parse_action_bind( line, id ) )
				return nullptr;

			const custom_actions::action_t* action =
			    static_cast< Client* >( context )->settings( ).m_custom_actions.find( id );
			return action ? action->m_name.c_str( ) : nullptr;
		}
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
		UiBackend::instance( ).set_shortcut_listener( member_callback< &console::Console::on_shortcut >, &m_console );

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
		sources.m_default   = &variable_default;
		sources.m_binding   = engine_callback< &EngineBridge::key_binding >;

		// a custom action's name beside its number.
		sources.m_argument_note = &argument_note;

		// running a line: a typed one is echoed.
		sources.m_run   = menus_callback< &MenusPart::run_typed_line >;
		sources.m_apply = member_callback< &Client::run_command >;

		// the game's pause under it, and its key.
		sources.m_pause       = menus_callback< &MenusPart::pause_for_console >;
		sources.m_resume      = menus_callback< &MenusPart::resume_from_console >;
		sources.m_key_to_game = menus_callback< &MenusPart::console_key_to_game >;

		// a load that hangs runs frames, so the console opens over it.
		sources.m_loading = member_callback< &Client::loading, &LoadingPart::m_loading, &loading::LoadingScreen::showing >;

		return sources;
	}

	// echoed the way the game's console echoes what is typed.
	void MenusPart::run_typed_line( const char* line ) {
		console_print( "] %s\n", line );

		const CommandWatch::SourceScope from{ m_client->game( ).m_engine.command_watch( ), { command_origin_t::console } };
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
		if( !m_pause_takeover.game_ui_visible( ) || m_pause.showing( ) || panel_holds_pause( ) )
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

		return !screen_up( );
	}

	bool MenusPart::screen_up( ) const noexcept {
		return UiBackend::instance( ).wants_input( ) || m_pause_takeover.game_ui_visible( );
	}

	// -- in place of the game's own panel --

	bool MenusPart::start_console_takeover( ) {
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
