#include "mod_console.h"

#include "console.h"

#include <cctype>

namespace p2sr {

	namespace {
		// console names compare without case, as the engine's do.
		bool same_name( const std::string& stored, const char* name ) noexcept {
			if( !name )
				return false;
			std::size_t index = 0;
			for( ; index < stored.size( ) && name[ index ]; ++index ) {
				if( std::tolower( static_cast< unsigned char >( stored[ index ] ) ) != std::tolower( static_cast< unsigned char >( name[ index ] ) ) )
					return false;
			}
			return index == stored.size( ) && !name[ index ];
		}
	}

	EngineModConsole* EngineModConsole::m_instance{ };

	EngineModConsole::EngineModConsole( ConsoleCommandRegistry& registry ) noexcept
	    : m_registry{ registry } {
		m_instance = this;
	}

	EngineModConsole::~EngineModConsole( ) {
		for( const auto& command : m_commands )
			m_registry.remove( command->m_name.c_str( ) );
		for( const auto& cvar : m_cvars )
			m_registry.remove( cvar->m_name.c_str( ) );
		if( m_instance == this )
			m_instance = nullptr;
	}

	EngineModConsole::command_t* EngineModConsole::find_command( const char* name ) noexcept {
		for( const auto& command : m_commands ) {
			if( same_name( command->m_name, name ) )
				return command.get( );
		}
		return nullptr;
	}

	EngineModConsole::cvar_t* EngineModConsole::find_cvar( const char* name ) noexcept {
		for( const auto& cvar : m_cvars ) {
			if( same_name( cvar->m_name, name ) )
				return cvar.get( );
		}
		return nullptr;
	}

	bool EngineModConsole::add_command( const char* name, const char* help, command_fn_t callback, void* context ) {
		if( !name || !name[ 0 ] || !callback || m_registry.find_variable( name ) || find_command( name ) || find_cvar( name ) )
			return false;

		auto command        = std::make_unique< command_t >( );
		command->m_name     = name;
		command->m_help     = help ? help : "";
		command->m_callback = callback;
		command->m_context  = context;
		if( !m_registry.add( command->m_name.c_str( ), command->m_help.c_str( ), &Dispatch ) )
			return false;
		m_commands.push_back( std::move( command ) );
		return true;
	}

	void EngineModConsole::remove_command( const char* name ) {
		for( auto it = m_commands.begin( ); it != m_commands.end( ); ++it ) {
			if( !same_name( ( *it )->m_name, name ) )
				continue;
			m_registry.remove( ( *it )->m_name.c_str( ) );
			m_commands.erase( it );
			return;
		}
	}

	bool EngineModConsole::add_cvar( const char* name, const char* help, const char* default_value ) {
		if( !name || !name[ 0 ] || m_registry.find_variable( name ) || find_command( name ) || find_cvar( name ) )
			return false;

		auto cvar     = std::make_unique< cvar_t >( );
		cvar->m_name  = name;
		cvar->m_help  = help ? help : "";
		cvar->m_value = default_value ? default_value : "";
		if( !m_registry.add( cvar->m_name.c_str( ), cvar->m_help.c_str( ), &CvarDispatch ) )
			return false;
		m_cvars.push_back( std::move( cvar ) );
		return true;
	}

	void EngineModConsole::remove_cvar( const char* name ) {
		for( auto it = m_cvars.begin( ); it != m_cvars.end( ); ++it ) {
			if( !same_name( ( *it )->m_name, name ) )
				continue;
			m_registry.remove( ( *it )->m_name.c_str( ) );
			m_cvars.erase( it );
			return;
		}
	}

	const char* EngineModConsole::cvar_text( const char* name ) {
		const cvar_t* cvar = find_cvar( name );
		return cvar ? cvar->m_value.c_str( ) : nullptr;
	}

	bool EngineModConsole::set_cvar_text( const char* name, const char* value ) {
		cvar_t* cvar = find_cvar( name );
		if( !cvar || !value )
			return false;
		cvar->m_value = value;
		return true;
	}

	// every mod command: its name is the first argument.
	void P2SR_CDECL EngineModConsole::Dispatch( const sdk::CCommand& command ) {
		EngineModConsole* console = m_instance;
		const command_t*  found   = console ? console->find_command( command.Arg( 0 ) ) : nullptr;
		if( !found )
			return;

		const char*       arguments[ max_arguments ]{ };
		const std::size_t count = static_cast< std::size_t >( command.ArgC( ) ) < max_arguments ? static_cast< std::size_t >( command.ArgC( ) ) : max_arguments;
		for( std::size_t index = 0; index < count; ++index )
			arguments[ index ] = command.Arg( static_cast< int >( index ) );
		found->m_callback( found->m_context, static_cast< std::int32_t >( count ), arguments );
	}

	// a mod cvar: no argument prints it, one sets it.
	void P2SR_CDECL EngineModConsole::CvarDispatch( const sdk::CCommand& command ) {
		EngineModConsole* console = m_instance;
		cvar_t*           cvar    = console ? console->find_cvar( command.Arg( 0 ) ) : nullptr;
		if( !cvar )
			return;
		if( command.ArgC( ) < 2 ) {
			console_print( "\"%s\" = \"%s\"%s%s\n", cvar->m_name.c_str( ), cvar->m_value.c_str( ), cvar->m_help.empty( ) ? "" : " - ", cvar->m_help.c_str( ) );
			return;
		}
		cvar->m_value = command.Arg( 1 );
	}

}
