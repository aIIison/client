#include "console_completion.h"

#include "bridge/engine_bridge.h"
#include "text.h"

#include <algorithm>
#include <cstring>

// what the console completes: the names, the part of a line that is typed, and the lists of what can follow.
namespace p2sr::console {
	namespace {
		// where the first word of typed ends: at the first blank.
		std::size_t word_length( const char* typed ) noexcept {
			std::size_t length{ };
			while( typed[ length ] && typed[ length ] != ' ' && typed[ length ] != '\t' )
				++length;

			return length;
		}
	}

	void Completions::add( const char* name, const char* help, int flags ) {
		if( !name || !name[ 0 ] || ( flags & hidden_flags ) != 0 )
			return;

		m_entries.push_back( { name, help ? trim( help ) : std::string{} } );
	}

	namespace {
		bool name_before( const command_entry_t& left, const command_entry_t& right ) {
			return std::lexicographical_compare(
			    left.m_name.begin( ), left.m_name.end( ), right.m_name.begin( ), right.m_name.end( ),
			    []( char first, char second ) { return lowercase( first ) < lowercase( second ); } );
		}

		bool same_name( const command_entry_t& left, const command_entry_t& right ) {
			return equal_without_case( left.m_name, right.m_name.c_str( ) );
		}

		// the matches Completions::match lists: those after the skipped ones, until it is full.
		struct match_list_t {
			const command_entry_t** m_out;
			std::size_t             m_max;
			std::size_t             m_skip;
			std::size_t             m_count;

			// false once it is full.
			bool add( const command_entry_t& entry ) {
				if( m_skip > 0 ) {
					--m_skip;
					return true;
				}

				m_out[ m_count++ ] = &entry;
				return m_count < m_max;
			}
		};
	}

	// by name ignoring case, as the engine finds them; a name twice (the list can hold one under two
	// spellings) is kept once.
	void Completions::finish( ) {
		std::stable_sort( m_entries.begin( ), m_entries.end( ), name_before );

		const auto repeats = std::unique( m_entries.begin( ), m_entries.end( ), same_name );
		m_entries.erase( repeats, m_entries.end( ) );
	}

	template < typename visit_t >
	void Completions::each_match( const char* typed, visit_t&& visit ) const {
		if( !typed )
			return;

		// the word it starts with.
		while( *typed == ' ' || *typed == '\t' )
			++typed;

		const std::size_t length = word_length( typed );

		// arguments follow: only the command itself.
		if( typed[ length ] ) {
			for( const command_entry_t& entry : m_entries ) {
				if( entry.m_name.size( ) == length && starts_without_case( entry.m_name.c_str( ), typed, length ) ) {
					visit( entry );
					return;
				}
			}

			return;
		}

		// names that start with the word, then names that contain it.
		for( const command_entry_t& entry : m_entries ) {
			if( starts_without_case( entry.m_name.c_str( ), typed, length ) && !visit( entry ) )
				return;
		}

		for( const command_entry_t& entry : m_entries ) {
			const char* name     = entry.m_name.c_str( );
			const bool  contains = !starts_without_case( name, typed, length ) && contains_without_case( name, typed );
			if( contains && !visit( entry ) )
				return;
		}
	}

	std::size_t Completions::match( const char* typed, const command_entry_t** out, std::size_t max,
	                                std::size_t first ) const {
		if( !out || max == 0 )
			return 0;

		match_list_t list{ out, max, first, 0 };
		each_match( typed, [ &list ]( const command_entry_t& entry ) { return list.add( entry ); } );

		return list.m_count;
	}

	std::size_t Completions::total( const char* typed ) const {
		std::size_t count{ };
		each_match( typed, [ &count ]( const command_entry_t& ) { return ++count > 0; } );

		return count;
	}

	namespace {
		const char* skip_blanks( const char* text ) noexcept {
			while( *text == ' ' || *text == '\t' )
				++text;

			return text;
		}

		// the last command of a line: what follows the last ';' outside quotes.
		const char* last_command( const char* line ) noexcept {
			const char* start  = line;
			bool        quoted = false;

			for( const char* at = line; *at; ++at ) {
				if( *at == '"' )
					quoted = !quoted;
				else if( *at == ';' && !quoted )
					start = at + 1;
			}

			return skip_blanks( start );
		}

		bool first_word_is( const char* text, const char* word ) noexcept {
			const std::size_t length = std::strlen( word );

			return word_length( text ) == length && starts_without_case( text, word );
		}

		completes_t name_or_arguments( const char* command ) noexcept {
			return command[ word_length( command ) ] ? completes_t::arguments : completes_t::command;
		}

		// where the key at key ends, a closing quote included; null while it is still typed.
		const char* key_end( const char* key ) noexcept {
			const bool  quoted = key[ 0 ] == '"';
			const char* end    = quoted ? std::strchr( key + 1, '"' ) : key + word_length( key );
			if( !end )
				return nullptr;

			if( quoted )
				++end;

			return *end ? end : nullptr;
		}

		// the key a command takes first; arguments when it takes none.
		completes_t key_of( const char* command ) noexcept {
			if( first_word_is( command, "unbind" ) )
				return completes_t::bound_key;

			const bool takes_one = first_word_is( command, "bind" ) || first_word_is( command, "BindToggle" );
			return takes_one ? completes_t::key : completes_t::arguments;
		}

		// what the end of one command of the line completes: its name, its key or what follows. returns where its key
		// ends; null when it takes none, or while that is still typed.
		const char* complete_command( const char* typed, const char* command, completing_t& part ) noexcept {
			part.m_kind  = name_or_arguments( command );
			part.m_start = static_cast< std::size_t >( command - typed );

			// is a key typed first?
			const completes_t kind = key_of( command );
			if( part.m_kind == completes_t::command || kind == completes_t::arguments )
				return nullptr;

			const char* key = skip_blanks( command + word_length( command ) );
			const char* end = key_end( key );
			if( end )
				return end;

			part.m_kind  = kind;
			part.m_start = static_cast< std::size_t >( key - typed );

			return nullptr;
		}
	}

	completing_t completing( const char* typed ) noexcept {
		completing_t part{ };
		if( !typed )
			return part;

		const char* command   = last_command( typed );
		const char* after_key = complete_command( typed, command, part );
		if( !after_key || !first_word_is( command, "bind" ) )
			return part;

		// what the key runs; after the closing quote nothing follows.
		const char* bound  = skip_blanks( after_key );
		const bool  quoted = bound[ 0 ] == '"';
		if( quoted && std::strchr( bound + 1, '"' ) )
			return part;

		complete_command( typed, last_command( quoted ? bound + 1 : bound ), part );
		part.m_bind   = true;
		part.m_quotes = !quoted;

		return part;
	}

	const char* typed_name( const char* typed ) noexcept {
		const completing_t part = completing( typed );
		const bool         key  = part.m_kind == completes_t::key || part.m_kind == completes_t::bound_key;
		if( !typed || key )
			return nullptr;

		const char* name = typed + part.m_start;

		return name[ 0 ] || part.m_bind ? name : nullptr;
	}

	std::string completed_line( const char* typed, const std::string& pick ) {
		const completing_t part = completing( typed );
		const std::string  kept{ typed, part.m_start };

		if( part.m_kind != completes_t::arguments )
			return kept + pick + ' ';

		return part.m_quotes ? kept + '"' + pick + '"' : kept + pick;
	}

	// -- what can follow a command --

	namespace {
		// where the variable starts that the command takes; null when it takes none, or when more follows the variable.
		const char* typed_variable( const char* command ) noexcept {
			const char* after = command + word_length( command );

			// one of the commands takes a key first.
			if( first_word_is( command, "BindToggle" ) )
				after = key_end( skip_blanks( after ) );
			else if( !first_word_is( command, "toggle" ) && !first_word_is( command, "incrementvar" ) &&
			         !first_word_is( command, "multvar" ) )
				return nullptr;

			if( !after )
				return nullptr;

			const char* name = skip_blanks( after );
			return name[ word_length( name ) ] ? nullptr : name;
		}

		// the command with each variable that matches what is typed of its name.
		void list_variables( const char* command, const char* typed, const Completions& names, const EngineBridge& game,
		                     std::vector< command_entry_t >& found ) {
			std::vector< const command_entry_t* > matches( names.total( typed ) );
			names.match( typed, matches.data( ), matches.size( ) );

			const std::string before{ command, typed };

			for( const command_entry_t* match : matches ) {
				if( game.console_variable( match->m_name.c_str( ) ) )
					found.push_back( { before + match->m_name, match->m_help } );
			}
		}

		// text that isn't one word of a command, or that starts a comment.
		bool needs_quotes( const std::string& text ) noexcept {
			return text.empty( ) || text.find_first_of( " \t;" ) != std::string::npos ||
			       text.find( "//" ) != std::string::npos;
		}

		// the variable with its value now and its default, where they start with what is typed.
		void list_values( const char* command, bool in_bind, const EngineBridge& game,
		                  std::vector< command_entry_t >& found ) {
			const std::string name{ command, word_length( command ) };

			// find_variable finds commands too, but those have no value.
			const char*              now      = game.console_variable( name.c_str( ) );
			const sdk::ConVar* const variable = now ? game.find_variable( name.c_str( ) ) : nullptr;
			if( !variable )
				return;

			// one line when they are the same.
			const char*                    initial = variable->GetDefault( );
			const bool                     same    = std::strcmp( now, initial ) == 0;
			std::vector< command_entry_t > values{ { now, same ? "Its value now, the default" : "Its value now" } };
			if( !same )
				values.push_back( { initial, "Its default" } );

			// what is typed of a value may have its quote already.
			const char*       typed = skip_blanks( command + name.size( ) );
			const std::string before{ command, typed };
			if( typed[ 0 ] == '"' )
				++typed;

			for( const command_entry_t& value : values ) {
				const bool quotes = needs_quotes( value.m_name );
				if( ( quotes && in_bind ) || !starts_without_case( value.m_name.c_str( ), typed ) )
					continue;

				const std::string shown = quotes ? '"' + value.m_name + '"' : value.m_name;
				found.push_back( { before + shown, value.m_help } );
			}
		}
	}

	void list_arguments( const char* command, bool in_bind, const Completions& names, const EngineBridge& game,
	                     std::vector< command_entry_t >& found ) {
		const char* variable = typed_variable( command );
		if( variable )
			list_variables( command, variable, names, game, found );
		else
			list_values( command, in_bind, game, found );
	}

	// -- Tab's place in the list --

	std::int32_t cycle_index( std::int32_t selected, std::size_t total, bool back ) noexcept {
		if( total == 0 )
			return -1;

		const auto count = static_cast< std::int32_t >( total );
		if( selected < 0 || selected >= count )
			return back ? count - 1 : 0;

		return ( selected + ( back ? count - 1 : 1 ) ) % count;
	}

	std::size_t shown_first( std::size_t first, std::int32_t selected, std::size_t shown ) noexcept {
		if( selected < 0 || shown == 0 )
			return first;

		const auto index = static_cast< std::size_t >( selected );
		if( index < first )
			return index;

		if( index >= first + shown )
			return index - shown + 1;

		return first;
	}
}
