#include "command_watch.h"

#include "aliases.h"
#include "engine/engine_client.h"
#include "text.h"
#include "vstdlib/cvar.h"

#include <algorithm>

// hears of each command the console is done with, and finds out who asked for it.
namespace p2sr {
	namespace {
		// a line runs in this frame or the next one. one that waits for longer isn't matched to its command.
		constexpr std::uint32_t line_frames{ 2 };

		// looks for one command among those a line runs, from a place in it on.
		struct search_t {
			std::string_view m_command;
			std::size_t      m_from{ };
			std::size_t      m_index{ };
			bool             m_found{ };

			static void visit( void* context, std::string_view command ) {
				auto& search = *static_cast< search_t* >( context );

				if( search.m_found )
					return;

				search.m_found = search.m_index >= search.m_from && command == search.m_command;
				++search.m_index;
			}
		};

		// takes the name off a command and leaves its arguments. it may stand in quotes.
		std::string_view take_name( std::string_view& command ) noexcept {
			const bool quoted = command.front( ) == '"';

			if( quoted )
				command.remove_prefix( 1 );

			const std::size_t      end  = std::min( command.find_first_of( quoted ? "\"" : " \t" ), command.size( ) );
			const std::string_view name = command.substr( 0, end );

			command = trimmed( command.substr( std::min( end + 1, command.size( ) ) ) );

			return name;
		}
	}

	bool CommandWatch::install( sdk::CDemoRecorder* recorder, sdk::ICvar* cvar, const Module& engine ) {
		remove( );

		if( !recorder || !cvar || !m_RecordCommand.install< &RecordCommand >( &recorder->RecordCommand, engine ) )
			return false;

		m_cvar     = cvar;
		m_instance = this;

		// without it only the commands that ran are heard of.
		m_Cmd_ExecuteCommand.install< &Cmd_ExecuteCommand >( &sdk::Cmd_ExecuteCommand );

		return true;
	}

	void CommandWatch::remove( ) {
		if( m_instance != this )
			return;

		m_Cmd_ExecuteCommand.remove( );
		m_RecordCommand.remove( );
		m_instance = nullptr;
		m_cvar     = nullptr;
	}

	const char* CommandWatch::problem( ) const noexcept {
		return m_instance == this ? nullptr : "the client didn't find the console's way to the demo recorder";
	}

	const char* CommandWatch::refusals_problem( ) const noexcept {
		if( const char* const nothing = problem( ) )
			return nothing;

		return m_Cmd_ExecuteCommand.installed( ) ? nullptr : "the client didn't find the game's command dispatcher";
	}

	// -- what the console does --

	void CommandWatch::RecordCommand( sdk::CDemoRecorder* recorder, const char* command ) {
		m_RecordCommand.original( recorder, command );

		if( m_instance && command )
			m_instance->tell( command, true );
	}

	const sdk::ConCommandBase* CommandWatch::Cmd_ExecuteCommand( int slot, const sdk::CCommand& command,
	                                                             sdk::cmd_source_t source, int client_slot ) {
		const sdk::ConCommandBase* const ran = m_Cmd_ExecuteCommand.original( slot, command, source, client_slot );

		// one that ran goes to the recorder next.
		if( !ran && source == sdk::src_command && m_instance )
			m_instance->tell( command.GetCommandString( ), false );

		return ran;
	}

	void CommandWatch::tell( const char* command, bool ran ) {
		const std::string_view text = trimmed( command );

		if( !m_seen || !m_cvar || text.empty( ) )
			return;

		// an alias is no command itself.
		std::string_view       arguments = text;
		const std::string_view name      = take_name( arguments );

		if( m_alias && m_alias( m_alias_context, name ) )
			return;

		// the game's own record of it. nothing of that name: whatever was typed stays private.
		char known_name[ 128 ]{ };

		if( name.size( ) >= sizeof( known_name ) )
			return;

		name.copy( known_name, name.size( ) );

		const sdk::ConCommandBase* const known = m_cvar->FindCommandBase( known_name );

		if( !known )
			return;

		// tell of it.
		const sdk::ConVar* const variable = m_cvar->FindVar( known_name );

		seen_command_t seen;
		seen.m_text      = text;
		seen.m_name      = name;
		seen.m_arguments = arguments;
		seen.m_flags     = known->m_nFlags;
		seen.m_ran       = ran;
		seen.m_value     = variable ? variable->GetString( ) : nullptr;
		seen.m_source    = source_of( text );

		m_seen( m_seen_context, seen );
	}

	// -- who asked for it --

	void CommandWatch::asked( const char* line ) noexcept {
		if( m_instance )
			m_instance->remember( line );
	}

	void CommandWatch::run_now( sdk::IVEngineClient* engine, const char* line ) {
		asked( line );
		engine->ExecuteClientCmd( line );
	}

	void CommandWatch::remember( const char* line ) noexcept {
		line_t& entry = m_lines[ m_next ];
		m_next        = ( m_next + 1 ) % m_lines.size( );

		copy_text( entry.m_text.data( ), entry.m_text.size( ), line );
		entry.m_frame  = m_frame;
		entry.m_ran    = 0;
		entry.m_source = m_source;
	}

	// the console runs the lines in the order they came.
	command_asker_t CommandWatch::source_of( std::string_view command ) noexcept {
		for( std::size_t index = 0; index < m_lines.size( ); ++index ) {
			line_t& line = m_lines[ ( m_next + index ) % m_lines.size( ) ];

			if( line.m_text[ 0 ] && runs( line, command ) )
				return line.m_source;
		}

		return { };
	}

	bool CommandWatch::runs( line_t& line, std::string_view command ) const noexcept {
		if( m_frame - line.m_frame > line_frames ) {
			line.m_text[ 0 ] = '\0';
			return false;
		}

		// is it one of those that haven't run yet?
		search_t search;
		search.m_command = command;
		search.m_from    = line.m_ran;
		expand_line( line.m_text.data( ), m_alias, m_alias_context, &search_t::visit, &search );

		if( search.m_found )
			line.m_ran = search.m_index;

		return search.m_found;
	}
}
