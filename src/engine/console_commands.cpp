#include "console_commands.h"

#include "os.h"

#include <cstring>

namespace p2sr {
	ConCommandBase::ConCommandBase( const char* command_name, const char* command_help, int command_flags )
	    : m_pszName{ command_name }, m_pszHelpString{ command_help }, m_nFlags{ command_flags } {
	}

	ConCommand::ConCommand( const char* command_name, const char* command_help, FnCommandCallback_t command_callback,
	                        int command_flags )
	    : ConCommandBase{ command_name, command_help, command_flags }, m_fnCommandCallback{ command_callback },
	      m_callback_flags{ new_callback } {
	}

	bool ConsoleCommandRegistry::connect( sdk::ICvar* cvar ) {
		if( m_cvar )
			return true;

		m_cvar = cvar;
		if( !m_cvar )
			return false;

		// borrow the engine's command VMT from a known built-in command.
		void* reference = m_cvar->FindCommandBase( "listdemo" );
		if( !reference ) {
			m_cvar = nullptr;
			return false;
		}

		m_command_vmt = static_cast< ConCommandBase* >( reference )->m_vmt;
		return m_command_vmt != nullptr;
	}

	bool ConsoleCommandRegistry::add( const char* name, const char* help, callback_fn_t callback,
	                                  completion_fn_t completion, int flags ) {
		// Source expects the object layout declared in console_commands.h.
		if( !m_cvar || !m_command_vmt || !callback )
			return false;

		auto command   = std::make_unique< ConCommand >( name, help, callback, flags );
		command->m_vmt = m_command_vmt;

		if( completion ) {
			command->m_fnCompletionCallback = completion;
			command->m_callback_flags |= ConCommand::has_completion;
		}

		m_cvar->RegisterConCommand( command.get( ) );
		command->m_bRegistered = true;
		m_commands.push_back( std::move( command ) );

		return true;
	}

	bool ConsoleCommandRegistry::remove( const char* name ) {
		if( !name )
			return false;

		for( auto it = m_commands.begin( ); it != m_commands.end( ); ++it ) {
			if( std::strcmp( ( *it )->m_pszName, name ) != 0 )
				continue;

			if( m_cvar && ( *it )->m_bRegistered )
				m_cvar->UnregisterConCommand( it->get( ) );

			m_commands.erase( it );
			return true;
		}

		return false;
	}

	bool ConsoleCommandRegistry::remove_flags( const char* name, int flags ) {
		if( !m_cvar || !name || !flags )
			return false;

		// engine cvars share ConCommandBase's leading layout. remember the exact
		// value so disconnect restores every flag, including flags owned by
		// another plugin loaded before p2sr.
		auto* command = static_cast< ConCommandBase* >( m_cvar->FindCommandBase( name ) );
		if( !command )
			return false;

		for( const restored_flags_t& restored : m_restored_flags ) {
			if( restored.m_command == command )
				return true;
		}

		m_restored_flags.push_back( { command, command->m_nFlags, ModuleWatch{ command } } );
		command->m_nFlags &= ~flags;

		return true;
	}

	void ConsoleCommandRegistry::disconnect( ) {
		// restore engine-owned cvars before releasing the ICvar interface,
		// those of a module the game still has loaded.
		for( const restored_flags_t& restored : m_restored_flags ) {
			if( restored.m_command && restored.m_owner.mapped( ) )
				restored.m_command->m_nFlags = restored.m_original;
		}

		m_restored_flags.clear( );

		// unregister before releasing storage the engine may still reference.
		if( m_cvar ) {
			for( auto& command : m_commands ) {
				if( command->m_bRegistered )
					m_cvar->UnregisterConCommand( command.get( ) );

				command->m_bRegistered = false;
			}
		}

		m_commands.clear( );
		m_command_vmt = nullptr;
		m_cvar        = nullptr;
	}

	ConCommand* code_command( sdk::ICvar* cvar, const char* name ) noexcept {
		auto* command = cvar && name ? static_cast< ConCommand* >( cvar->FindCommandBase( name ) ) : nullptr;
		if( !command )
			return nullptr;

		// only a command that takes a CCommand, no callback interface, and
		// whose callback is in executable memory: a ConVar's VMT at that
		// offset is in read-only data.
		if( !( command->m_callback_flags & ConCommand::new_callback ) ||
		    ( command->m_callback_flags & ConCommand::callback_interface ) || !command->m_fnCommandCallback )
			return nullptr;

		os::region_t region{ };
		if( !os::query( reinterpret_cast< const void* >( command->m_fnCommandCallback ), region ) ||
		    !os::executable( region.m_protection ) )
			return nullptr;

		return command;
	}

	bool CommandWrap::install( sdk::ICvar* cvar, const char* name, callback_fn_t callback ) noexcept {
		remove( );
		ConCommand* const command = callback ? code_command( cvar, name ) : nullptr;
		if( !command )
			return false;

		m_command                    = command;
		m_owner                      = ModuleWatch{ command };
		m_original                   = command->m_fnCommandCallback;
		m_callback                   = callback;
		command->m_fnCommandCallback = callback;

		return true;
	}

	void CommandWrap::remove( ) noexcept {
		// another plugin may have wrapped it after us; then its wrapper calls
		// ours, and the original can't go back without dropping it. a command
		// of a module the game unloaded is gone with it.
		if( m_command && m_owner.mapped( ) && m_command->m_fnCommandCallback == m_callback )
			m_command->m_fnCommandCallback = m_original;

		m_command  = nullptr;
		m_original = nullptr;
		m_callback = nullptr;
	}

}
