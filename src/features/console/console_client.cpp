#include "console.h"

#include "../../engine/console.h"
#include "bridge/command_watch.h"
#include "bridge/engine_bridge.h"
#include "client.h"
#include "client_callbacks.h"
#include "console_filters.h"
#include "console_takeover.h"
#include "custom_actions/custom_actions.h"
#include "game_display.h"
#include "game_state.h"
#include "loading/loading_screen.h"
#include "menus/game_menu.h"
#include "menus/pause_screen.h"
#include "pause_takeover.h"
#include "ui_backend.h"

#include <cstdint>
#include <string>

// what the console asks of the client: what it reads from the game, how it pauses it, and its key.
namespace p2sr::console {
	namespace {
		// the value a variable starts with; null for a command.
		const char* variable_default( void* context, const char* name ) {
			sdk::ICvar* cvar = static_cast< Client* >( context )->game( ).cvar( );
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
			    static_cast< Client* >( context )->get< custom_actions::CustomActions >( ).find( id );
			return action ? action->m_name.c_str( ) : nullptr;
		}
	}

	// it shows the game's console output and runs the game's console underneath. without the
	// engine bridge's capture it doesn't open, and the game's own console stays.
	void Console::install( ) {
		std::string problem = get< GameDisplay >( ).ui_problem( document );

		if( problem.empty( ) && !install( client_sources( ) ) )
			problem = "the UI refused its document or data";

		if( !problem.empty( ) ) {
			fail( problem );
			return;
		}

		// its key opens it over every screen.
		UiBackend::instance( ).set_shortcut_listener( member_callback< &Console::on_shortcut >, this );
	}

	console_sources_t Console::client_sources( ) const {
		console_sources_t sources{ };

		// what the console works with.
		sources.m_ui           = &ui( );
		sources.m_events       = &events( );
		sources.m_config       = &config( );
		sources.m_context      = &client( );
		sources.m_history_path = client( ).user_data( ) + "/console_history.txt";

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
		sources.m_run   = component_callback< &Console::run_typed_line >;
		sources.m_apply = member_callback< &Client::run_command >;

		// the game's pause under it, and its key.
		sources.m_pause       = component_callback< &Console::pause_level >;
		sources.m_resume      = component_callback< &Console::resume_level >;
		sources.m_key_to_game = component_callback< &Console::key_to_game >;

		// a load that hangs runs frames, so the console opens over it.
		sources.m_loading = component_callback< &loading::LoadingScreen::showing >;

		sources.m_read_filters = component_callback< &ConsoleFilters::read_own >;

		return sources;
	}

	// echoed the way the game's console echoes what is typed.
	void Console::run_typed_line( const char* line ) {
		console_print( "] %s\n", line );

		const CommandWatch::SourceScope from{ game( ).command_watch( ), { command_origin_t::console } };
		client( ).run_command( line );
	}

	// -- the game's pause --

	// it pauses a level as the stock console does, with no menu over it.
	bool Console::pause_level( ) {
		const game_state_t& state = client( ).game_state( );

		// is a map running?
		if( !state.m_map[ 0 ] || state.m_loading )
			return false;

		// is it paused already?
		if( get< PauseTakeover >( ).game_ui_visible( ) )
			return false;

		return get< ConsoleTakeover >( ).pause_game( );
	}

	void Console::resume_level( ) {
		// is the game still paused, and by the console alone?
		const bool paused   = get< PauseTakeover >( ).game_ui_visible( );
		const bool by_other = get< pause::PauseScreen >( ).showing( ) || get< menu::GameMenu >( ).panel_holds_pause( );

		if( !paused || by_other )
			return;

		// at once, as the stock panel's own close; else with a command, which waits its turn.
		if( !get< ConsoleTakeover >( ).resume_game( ) )
			get< menu::GameMenu >( ).resume_game( );
	}

	// in a running level with no screen up, the key's own bind opens the console through the takeover.
	bool Console::key_to_game( ) const {
		const game_state_t& state = client( ).game_state( );

		// is a map running?
		if( !state.m_map[ 0 ] || state.m_loading )
			return false;

		// would the bind open the client's console?
		if( !on( ) || !get< ConsoleTakeover >( ).hooked( ) )
			return false;

		return !get< menu::GameMenu >( ).screen_up( );
	}
}
