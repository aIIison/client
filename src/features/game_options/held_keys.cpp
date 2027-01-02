#include "held_keys.h"

#include "bridge/engine_bridge.h"
#include "game_options_model.h"
#include "text.h"

#include <cstdio>
#include <cstring>
#include <string_view>

// what a key's bind runs as it goes down and up, and the releases the game leaves out.
namespace p2sr::game_options {
	namespace {
		// the next ';' part of what is left, which it is taken off. a string_view: the parts are slices of the bind,
		// with no copy.
		std::string_view take_part( std::string_view& rest ) noexcept {
			const std::size_t      end  = rest.find( ';' );
			const std::string_view part = trimmed( rest.substr( 0, end ), " \t" );
			rest                        = end == std::string_view::npos ? std::string_view{ } : rest.substr( end + 1 );

			return part;
		}
	}

	bool missing_releases( const char* bind, std::int32_t code, char* line, std::size_t size ) noexcept {
		if( size > 0 )
			line[ 0 ] = '\0';
		if( !bind || !bind[ 0 ] )
			return false;

		// a bind that starts with a '+' is sent with the key's code after it, so its last command was
		// pressed by that key and no other.
		const bool       coded = bind[ 0 ] == '+';
		std::string_view rest{ bind };
		std::size_t      length{ };
		bool             first{ true };
		bool             any{ };

		while( !rest.empty( ) ) {
			const std::string_view part    = take_part( rest );
			const bool             by_game = first && coded;
			first                          = false;

			if( by_game || part.size( ) < 2 || part.front( ) != '+' )
				continue;

			any = true;
			char number[ 16 ]{ };
			if( coded && rest.empty( ) )
				std::snprintf( number, sizeof( number ), " %d", code );

			// its '-' after the ones before it, while there is room.
			const int written = std::snprintf( line + length, size - length, "%s-%.*s%s", length ? ";" : "",
			                                   static_cast< int >( part.size( ) - 1 ), part.data( ) + 1, number );
			if( written < 0 || static_cast< std::size_t >( written ) >= size - length ) {
				line[ length ] = '\0';
				break;
			}

			length += static_cast< std::size_t >( written );
		}

		return any;
	}

	void key_commands( const char* bind, bool pressed, command_visit_fn_t visit, void* context ) noexcept {
		if( !bind || !bind[ 0 ] )
			return;

		// the game runs nothing on the release of a bind that doesn't start with a '+'.
		std::string_view rest{ pressed || bind[ 0 ] == '+' ? bind : "" };
		bool             first{ true };

		while( !rest.empty( ) ) {
			const std::string_view part = take_part( rest );
			if( part.empty( ) )
				continue;

			if( pressed || !first ) {
				visit( context, part );
				continue;
			}

			// the game's release: the first command with '-' for its '+'.
			first = false;
			char release[ 64 ]{ };
			std::snprintf( release, sizeof( release ), "-%.*s", static_cast< int >( part.size( ) - 1 ),
			               part.data( ) + 1 );
			visit( context, release );
		}

		if( pressed )
			return;

		// what missing_releases sends, without the code.
		char line[ max_bind_length + 32 ];
		if( !missing_releases( bind, 0, line, sizeof( line ) ) )
			return;

		std::string_view sent{ line };
		while( !sent.empty( ) ) {
			const std::string_view command = take_part( sent );
			visit( context, command.substr( 0, command.find( ' ' ) ) );
		}
	}

	namespace {
		// looks for a command among those a bind runs.
		struct bind_search_t {
			std::string_view m_command;
			alias_value_fn_t m_alias;
			void*            m_context;
			bool             m_found{ };

			static void compare( void* search, std::string_view command ) {
				auto& self   = *static_cast< bind_search_t* >( search );
				self.m_found = self.m_found || command == self.m_command;
			}

			static void visit( void* search, std::string_view command ) {
				const auto& self = *static_cast< const bind_search_t* >( search );
				expand_aliases( command, self.m_alias, self.m_context, &compare, search );
			}
		};
	}

	bool key_runs( const char* bind, bool pressed, std::int32_t code, std::string_view command, alias_value_fn_t alias,
	               void* context ) noexcept {
		// the bind doesn't have the code.
		char number[ 16 ]{ };
		std::snprintf( number, sizeof( number ), " %d", code );

		if( ends_with( command, number ) )
			command.remove_suffix( std::strlen( number ) );

		bind_search_t search{ command, alias, context };
		key_commands( bind, pressed, &bind_search_t::visit, &search );

		return search.m_found;
	}

	void release_key( EngineBridge& game, std::int32_t code ) noexcept {
		char line[ max_bind_length + 32 ];

		if( missing_releases( game.key_binding( code ), code, line, sizeof( line ) ) )
			game.run_command( line );
	}
}
