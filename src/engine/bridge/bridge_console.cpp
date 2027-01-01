#include "engine_bridge.h"
#include "os.h"

// the game's console, for the client: running a command, adding its own ones, and the variables.
namespace p2sr {
	// -- commands --

	// ClientCmd_Unrestricted queues the line, so commands like map run where
	// the console would run them, not inside the frame hook that asked.
	bool EngineBridge::run_command( const char* command ) {
		if( !m_engine_client || m_hooks_removed || !command || !command[ 0 ] )
			return false;

		CommandWatch::asked( command );
		m_engine_client->ClientCmd_Unrestricted( command );

		return true;
	}

	bool EngineBridge::add_command( const char* name, const char* help, ConsoleCommandRegistry::callback_fn_t callback,
	                                ConsoleCommandRegistry::completion_fn_t completion, int flags ) {
		return !m_hooks_removed && m_commands.add( name, help, callback, completion, flags );
	}

	bool EngineBridge::add_word_command( const char* name, const char* help, const char* words,
	                                     ConsoleCommandRegistry::callback_fn_t callback ) {
		return !m_hooks_removed && m_commands.add_with_words( name, help, words, callback, &complete_words );
	}

	bool EngineBridge::add_old_command( const char* name, const char* help,
	                                    ConsoleCommandRegistry::callback_fn_t callback ) {
		return add_command( name, help, callback, nullptr, sdk::FCVAR_HIDDEN );
	}

	int EngineBridge::complete_words( const char* line, CompletionLines::lines_t lines ) {
		const EngineBridge* bridge = active( );

		return bridge ? bridge->m_commands.complete_words( line, lines ) : 0;
	}

	// -- variables --

	const sdk::ConVar* EngineBridge::find_variable( const char* name ) const {
		return m_hooks_removed ? nullptr : m_commands.find_variable( name );
	}

	bool EngineBridge::keep_from_detail_levels( const char* name ) {
		sdk::ConVar* const variable = m_hooks_removed ? nullptr : m_commands.find_variable( name );
		if( !variable )
			return false;

		variable->holder( ).m_nFlags |= sdk::FCVAR_ARCHIVE_GAMECONSOLE;
		return true;
	}

	void EngineBridge::set_variable_listener( variable_fn_t listener, void* context ) {
		sdk::ICvar* cvar    = m_hooks_removed ? nullptr : m_interfaces.cvar( );
		m_variable_listener = listener;
		m_variable_context  = context;

		if( listener && cvar && !m_variable_callback ) {
			m_variable_thread = os::current_thread_id( );
			cvar->InstallGlobalChangeCallback( &variable_changed );
			m_variable_callback = true;
		}
		else if( !listener && m_variable_callback ) {
			if( cvar )
				cvar->RemoveGlobalChangeCallback( &variable_changed );

			m_variable_callback = false;
		}
	}

	// every ConVar set anywhere reaches this, changed or not; the listener
	// compares a pointer or two.
	void EngineBridge::variable_changed( void* variable, const char*, float ) {
		EngineBridge* bridge = active( );
		if( !bridge || !bridge->m_variable_listener || !variable )
			return;

		if( os::current_thread_id( ) != bridge->m_variable_thread )
			return;

		bridge->m_variable_listener( bridge->m_variable_context, sdk::ConVar::of( variable ) );
	}

	bool EngineBridge::clear_cheats_flagged( ) {
		if( !m_engine_client || m_hooks_removed || !m_cheats_flagged )
			return false;

		// at once, not queued: the match title's frame would mark the session
		// again before a queued command ran.
		if( m_cheats_flagged->GetInt( ) != 0 )
			CommandWatch::run_now( m_engine_client, "sv_cheats_flagged 0" );

		return m_cheats_flagged->GetInt( ) == 0;
	}

	const char* EngineBridge::console_variable( const char* name ) const {
		sdk::ICvar* cvar = m_hooks_removed ? nullptr : m_interfaces.cvar( );
		if( !cvar || !name || !name[ 0 ] )
			return nullptr;

		// FindVar answers null for a command, whose fields aren't a value.
		const auto* variable = static_cast< const sdk::ConVar* >( cvar->FindVar( name ) );
		return variable ? variable->GetString( ) : nullptr;
	}
}
