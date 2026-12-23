#include "aliases.h"

#include "engine_signatures.h"
#include "text.h"

#include <cstring>

namespace p2sr {

	static_assert( sizeof( void* ) != 4 || offsetof( cmd_alias_t, m_value ) == 0x24,
	               "cmdalias_t's value follows its 32-byte name (docs/re/console.md)" );

	bool Aliases::install( const portal2_modules_t& modules, const game::engine_signatures_t& signatures,
	                       const char*& problem ) noexcept {
		problem = nullptr;
		m_head  = nullptr;

		if( !signatures.alias_command || !signatures.xref_alias_list ) {
			problem = "aliases: the game's alias list isn't known on this OS; a key bound to an alias records no "
			          "Action commands in a run's demo";

			return false;
		}

		// `mov esi, [imm32]`: the operand is the address of the list's head.
		const Address command = modules.m_engine.find( signatures.alias_command );
		const Address head    = command ? command.operand( signatures.xref_alias_list ) : Address{ };
		if( !head || !modules.m_engine.contains( head, sizeof( void* ) ) ) {
			problem = "aliases: the game's alias list wasn't found; a key bound to an alias records no Action commands "
			          "in a run's demo";

			return false;
		}

		m_head = head.as< cmd_alias_t* const* >( );
		return true;
	}

	const char* Aliases::value( std::string_view name ) const noexcept {
		if( !m_head || name.empty( ) || name.size( ) >= sizeof( cmd_alias_t::m_name ) )
			return nullptr;

		for( const cmd_alias_t* alias = *m_head; alias; alias = alias->m_next ) {
			if( std::strlen( alias->m_name ) != name.size( ) )
				continue;

			bool same{ true };
			for( std::size_t index = 0; same && index < name.size( ); ++index )
				same = lowercase( alias->m_name[ index ] ) == lowercase( name[ index ] );

			if( same )
				return alias->m_value;
		}

		return nullptr;
	}

	namespace {
		std::string_view trimmed( std::string_view text ) noexcept {
			constexpr std::string_view blanks{ " \t\r\n" };
			while( !text.empty( ) && blanks.find( text.front( ) ) != std::string_view::npos )
				text.remove_prefix( 1 );
			while( !text.empty( ) && blanks.find( text.back( ) ) != std::string_view::npos )
				text.remove_suffix( 1 );

			return text;
		}

		void expand( std::string_view command, alias_value_fn_t value, void* value_context, alias_visit_fn_t visit,
		             void* visit_context, int depth ) noexcept {
			command = trimmed( command );
			if( command.empty( ) )
				return;

			const char* runs = value && depth < max_alias_depth
			                       ? value( value_context, command.substr( 0, command.find_first_of( " \t" ) ) )
			                       : nullptr;
			if( !runs ) {
				visit( visit_context, command );
				return;
			}

			// the game splits an alias's text at ';' and newlines outside quotes.
			std::string_view rest{ runs };
			bool             quoted{ };
			std::size_t      start{ };

			for( std::size_t index = 0; index <= rest.size( ); ++index ) {
				const char letter = index < rest.size( ) ? rest[ index ] : ';';
				if( letter == '"' )
					quoted = !quoted;
				else if( ( letter == ';' && !quoted ) || letter == '\n' || index == rest.size( ) ) {
					expand( rest.substr( start, index - start ), value, value_context, visit, visit_context,
					        depth + 1 );
					start  = index + 1;
					quoted = false;
				}
			}
		}
	}

	void expand_aliases( std::string_view command, alias_value_fn_t value, void* value_context, alias_visit_fn_t visit,
	                     void* visit_context ) noexcept {
		expand( command, value, value_context, visit, visit_context, 0 );
	}
}
