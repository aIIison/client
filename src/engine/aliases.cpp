#include "aliases.h"

#include "engine_signatures.h"
#include "text.h"

#include <cstring>

namespace p2sr {

	static_assert( sizeof( void* ) != 4 || offsetof( cmdalias_t, value ) == 0x24,
	               "cmdalias_t's value follows its 32-byte name (docs/re/console.md)" );

	bool Aliases::install( const portal2_modules_t& modules, const game::engine_signatures_t& signatures,
	                       const char*& problem ) noexcept {
		problem = nullptr;
		m_head  = nullptr;

		// is the list known on this OS?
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

		m_head = head.as< cmdalias_t* const* >( );
		return true;
	}

	const char* Aliases::value( std::string_view name ) const noexcept {
		if( !m_head || name.empty( ) || name.size( ) >= sizeof( cmdalias_t::name ) )
			return nullptr;

		for( const cmdalias_t* alias = *m_head; alias; alias = alias->next ) {
			const bool same_length = std::strlen( alias->name ) == name.size( );
			if( same_length && starts_without_case( alias->name, name.data( ), name.size( ) ) )
				return alias->value;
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

		// where the aliases' texts come from and where the commands go.
		struct expansion_t {
			alias_value_fn_t m_value;
			void*            m_value_context;
			alias_visit_fn_t m_visit;
			void*            m_visit_context;

			void expand( std::string_view command, int depth ) const noexcept;
			void expand_text( std::string_view text, int depth ) const noexcept;
		};

		void expansion_t::expand( std::string_view command, int depth ) const noexcept {
			command = trimmed( command );
			if( command.empty( ) )
				return;

			// is its first word an alias?
			const std::string_view name = command.substr( 0, command.find_first_of( " \t" ) );
			const char*            runs{ };
			if( m_value && depth < max_alias_depth )
				runs = m_value( m_value_context, name );

			if( runs )
				expand_text( runs, depth + 1 );
			else
				m_visit( m_visit_context, command );
		}

		// the game splits an alias's text at ';' outside quotes and at every newline.
		void expansion_t::expand_text( std::string_view text, int depth ) const noexcept {
			bool        quoted{ };
			std::size_t start{ };

			for( std::size_t index = 0; index <= text.size( ); ++index ) {
				const bool ended  = index == text.size( );
				const char letter = ended ? ';' : text[ index ];
				if( letter == '"' ) {
					quoted = !quoted;
					continue;
				}

				const bool splits = ended || letter == '\n' || ( letter == ';' && !quoted );
				if( !splits )
					continue;

				// a command ends here; the next one starts outside quotes.
				expand( text.substr( start, index - start ), depth );
				start  = index + 1;
				quoted = false;
			}
		}
	}

	void expand_aliases( std::string_view command, alias_value_fn_t value, void* value_context, alias_visit_fn_t visit,
	                     void* visit_context ) noexcept {
		const expansion_t expansion{ value, value_context, visit, visit_context };
		expansion.expand( command, 0 );
	}
}
