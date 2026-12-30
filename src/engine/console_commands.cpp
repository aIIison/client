#include "console_commands.h"

#include "os.h"
#include "report.h"
#include "text.h"

#include <cstdint>
#include <cstring>

namespace p2sr {
	// -- completion --

	CompletionLines::CompletionLines( const char* line, lines_t lines ) : m_lines{ lines } {
		const std::string text  = line ? line : "";
		const std::size_t start = text.find_first_not_of( ' ' );
		if( start == std::string::npos )
			return;

		// the command's name, and what is typed after it.
		const std::size_t end = text.find( ' ', start );
		m_command             = text.substr( start, end - start );

		const std::size_t typed = text.find_first_not_of( ' ', end );
		if( typed != std::string::npos )
			m_typed = text.substr( typed );
	}

	void CompletionLines::offer( const std::string& word ) {
		if( word.empty( ) || m_count >= sdk::COMMAND_COMPLETION_MAXITEMS )
			return;

		// does it start with what is typed?
		if( !starts_without_case( word.c_str( ), m_typed.c_str( ) ) )
			return;

		// a line cut short would name something else.
		const std::string line = m_command + " " + word;
		if( line.size( ) >= sdk::COMMAND_COMPLETION_ITEM_LENGTH )
			return;

		copy_text( m_lines[ m_count++ ], line );
	}

	void CompletionLines::offer_choices( const char* words ) {
		std::string  word;
		std::int32_t depth{ };       // inside < > or [ ], where a | parts no choices
		bool         word_ended{ };  // the rest of the choice is its arguments

		for( const char* at = words; *at; ++at ) {
			// the next choice.
			if( *at == '|' && depth == 0 ) {
				offer( word );
				word.clear( );
				word_ended = false;

				continue;
			}

			if( *at == '<' || *at == '[' )
				++depth;

			// only the first word is offered, and none the player makes up.
			word_ended = word_ended || *at == ' ' || depth > 0;
			if( !word_ended )
				word += *at;

			if( *at == '>' || *at == ']' )
				--depth;
		}

		offer( word );
	}

	// -- the client's commands --

	bool ConsoleCommandRegistry::connect( sdk::ICvar* cvar ) {
		if( m_cvar )
			return true;

		if( !cvar )
			return false;

		// the engine's command VMT is borrowed from a command the game always has.
		void* reference = cvar->FindCommandBase( "listdemo" );
		if( !reference )
			return false;

		m_cvar        = cvar;
		m_unchanged   = "none";
		m_command_vmt = static_cast< sdk::ConCommandBase* >( reference )->m_vmt;
		return m_command_vmt != nullptr;
	}

	bool ConsoleCommandRegistry::add( const char* name, const char* help, callback_fn_t callback,
	                                  completion_fn_t completion, int flags ) {
		if( !m_cvar || !m_command_vmt || !callback )
			return false;

		auto command   = std::make_unique< sdk::ConCommand >( name, help, callback, flags );
		command->m_vmt = m_command_vmt;

		if( completion ) {
			command->m_fnCompletionCallback   = completion;
			command->m_bHasCompletionCallback = true;
		}

		// the engine keeps the pointer, so the command lives in the list until it is unregistered.
		m_cvar->RegisterConCommand( command.get( ) );
		command->m_bRegistered = true;
		m_commands.push_back( std::move( command ) );

		return true;
	}

	bool ConsoleCommandRegistry::add_with_words( const char* name, const char* help, const char* words,
	                                             callback_fn_t callback, completion_fn_t completion ) {
		// the engine keeps the pointer to the help.
		const std::string usage = std::string{ help } + ": " + name + " " + words + ".";
		if( !add( name, keep_text( usage ), callback, completion ) )
			return false;

		m_words.push_back( { name, words } );
		return true;
	}

	int ConsoleCommandRegistry::complete_words( const char* line, CompletionLines::lines_t lines ) const {
		CompletionLines offered{ line, lines };

		for( const command_words_t& command : m_words ) {
			if( offered.command( ) == command.m_name )
				offered.offer_choices( command.m_words );
		}

		return offered.count( );
	}

	bool ConsoleCommandRegistry::remove( const char* name ) {
		if( !name )
			return false;

		for( auto it = m_commands.begin( ); it != m_commands.end( ); ++it ) {
			sdk::ConCommand* const command = it->get( );
			if( std::strcmp( command->m_pszName, name ) != 0 )
				continue;

			// the engine lets go of it before it is freed.
			if( m_cvar && command->m_bRegistered )
				m_cvar->UnregisterConCommand( command );

			m_commands.erase( it );
			return true;
		}

		return false;
	}

	bool ConsoleCommandRegistry::remove_flags( const char* name, int flags ) {
		if( !m_cvar || !name || !flags )
			return false;

		// commands and variables both start with a ConCommandBase.
		auto* command = static_cast< sdk::ConCommandBase* >( m_cvar->FindCommandBase( name ) );
		if( !command )
			return false;

		for( const restored_flags_t& restored : m_restored_flags ) {
			if( restored.m_command == command )
				return true;
		}

		// the flags as they were, so disconnect( ) puts back every one, those another plugin set before p2sr loaded
		// too.
		m_restored_flags.push_back( { command, command->m_nFlags, command->m_nFlags & flags, ModuleWatch{ command } } );
		command->m_nFlags &= ~flags;

		return true;
	}

	void ConsoleCommandRegistry::disconnect( ) {
		// the engine's own get their flags back, those of a module the game still has loaded.
		for( const restored_flags_t& restored : m_restored_flags ) {
			if( restored.m_command && restored.m_owner.mapped( ) )
				restored.m_command->m_nFlags = restored.m_original;
		}

		m_unchanged = m_restored_flags.empty( ) ? "unavailable" : "restored";
		m_restored_flags.clear( );

		// ours are unregistered before they are freed: the engine still points at them.
		if( m_cvar ) {
			for( auto& command : m_commands ) {
				if( command->m_bRegistered )
					m_cvar->UnregisterConCommand( command.get( ) );

				command->m_bRegistered = false;
			}
		}

		m_commands.clear( );
		m_words.clear( );
		m_command_vmt = nullptr;
		m_cvar        = nullptr;
	}

	void ConsoleCommandRegistry::report( Report& report, const char* state ) const {
		const char* word = m_unchanged;

		for( const restored_flags_t& restored : m_restored_flags ) {
			if( restored.off( ) )
				word = "changed";
		}

		report.state( state, word );

		// the engine flags (FCVAR_) that each one had and has no more.
		for( const restored_flags_t& restored : m_restored_flags ) {
			if( restored.off( ) )
				report.value( restored.m_command->m_pszName, restored.off( ) );
		}
	}

	bool parse_toggle( const sdk::CCommand& command, bool& enabled ) noexcept {
		if( command.ArgC( ) != 2 )
			return false;

		const char* text = command.Arg( 1 );
		if( !text || text[ 0 ] == '\0' || text[ 1 ] )
			return false;

		enabled = text[ 0 ] == '1';
		return enabled || text[ 0 ] == '0';
	}

	bool callback_is_code( const sdk::ConCommand& command ) noexcept {
		if( command.m_bUsingCommandCallbackInterface || !command.m_fnCommandCallback )
			return false;

		os::region_t region{ };
		const auto*  code = reinterpret_cast< const void* >( command.m_fnCommandCallback );

		return os::query( code, region ) && os::executable( region.m_protection );
	}

	sdk::ConCommand* code_command( sdk::ICvar* cvar, const char* name ) noexcept {
		auto* command = cvar && name ? static_cast< sdk::ConCommand* >( cvar->FindCommandBase( name ) ) : nullptr;
		if( !command || !command->m_bUsingNewCommandCallback )
			return nullptr;

		return callback_is_code( *command ) ? command : nullptr;
	}

	bool CommandWrap::install( sdk::ICvar* cvar, const char* name, callback_fn_t callback ) noexcept {
		remove( );

		sdk::ConCommand* const command = callback ? code_command( cvar, name ) : nullptr;
		if( !command )
			return false;

		// keep the engine's callback for the wrapper to call, then put ours in its place.
		m_command                    = command;
		m_owner                      = ModuleWatch{ command };
		m_original                   = command->m_fnCommandCallback;
		m_callback                   = callback;
		command->m_fnCommandCallback = callback;

		return true;
	}

	void CommandWrap::remove( ) noexcept {
		// another plugin may have wrapped it after us: then its wrapper calls ours, and the original can't go back
		// without dropping it. a command of a module the game unloaded is gone with it.
		if( m_command && m_owner.mapped( ) && m_command->m_fnCommandCallback == m_callback )
			m_command->m_fnCommandCallback = m_original;

		m_command  = nullptr;
		m_original = nullptr;
		m_callback = nullptr;
	}

}
