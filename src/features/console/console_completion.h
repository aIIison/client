#pragma once

#include "tier1/convar.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// what the console completes: which part of a line, with which names, and what can follow them. plain data, so the
// unit tests drive all of it.
namespace p2sr::console {
	// the flags that keep a command out of the completion list, as the stock console's: hidden ones
	// and those only development builds have.
	inline constexpr int hidden_flags{ sdk::FCVAR_DEVELOPMENTONLY | sdk::FCVAR_HIDDEN };

	struct command_entry_t {
		std::string m_name;
		std::string m_help;
	};

	// every console command and variable, sorted by name, matched against what's typed.
	class Completions {
	public:
		void clear( ) noexcept {
			m_entries.clear( );
		}

		// one engine entry; hidden ones are left out.
		void add( const char* name, const char* help, int flags );

		// sorts by name and drops repeated names, ignoring case; after the last add.
		void finish( );

		// what matches typed's first word, at most max from the first-th on, into out: names that start
		// with it, then names that contain it, each by name; every name for "", null for none. once a space
		// follows only the entry that is exactly it matches, so its help stays up while the arguments are typed.
		std::size_t match( const char* typed, const command_entry_t** out, std::size_t max,
		                   std::size_t first = 0 ) const;

		// how many entries match typed, as match lists them.
		std::size_t total( const char* typed ) const;

		std::size_t size( ) const noexcept {
			return m_entries.size( );
		}

	private:
		// calls visit with each match of typed in match's order until it returns false.
		template < typename visit_t >
		void each_match( const char* typed, visit_t&& visit ) const;

		std::vector< command_entry_t > m_entries;
	};

	// what the console asks about a variable.
	struct variables_t {
		const Completions* m_names;  // every command and variable

		// a variable's value now, and the one it starts with; null for a command.
		const char* ( *m_value )( void* context, const char* name );
		const char* ( *m_default )( void* context, const char* name );
		void* m_context;
	};

	// what can follow a command that has no list of its own, as whole lines: a variable's value now and its default,
	// and the variables that toggle, incrementvar, multvar and BindToggle take. in_bind: a value that needs quotes is
	// left out, since they would end the bind's.
	void list_arguments( const char* command, bool in_bind, const variables_t& variables,
	                     std::vector< command_entry_t >& found );

	// what the end of a line completes.
	enum class completes_t : std::uint8_t {
		command,    // a command's or a variable's name
		arguments,  // what follows it: those complete through the command's own completion, not by name
		key,        // the key bind and BindToggle take
		bound_key,  // and the one unbind takes
	};

	// the part of a line that is completed: a command of its own, from m_start to the end. it is the line's last, after
	// the ';' outside quotes, and once a bind has its key the last command of the bind.
	struct completing_t {
		completes_t m_kind;
		std::size_t m_start;
		bool        m_bind;    // a command of a bind: any can follow, so all are listed before one is typed
		bool        m_quotes;  // its bind has no quote open, so more than one word needs quotes
	};

	completing_t completing( const char* typed ) noexcept;

	// the name completed, for Completions; null while a key is typed, and before anything is, except in a bind.
	const char* typed_name( const char* typed ) noexcept;

	// typed with pick in place of the part completed, in quotes where the bind needs them. a space follows a name and
	// a key, for what comes next.
	std::string completed_line( const char* typed, const std::string& pick );

	// Tab through every completion, not only the ones shown: the index after selected (before it with
	// back) among total, wrapping; -1 (none yet) starts at the first, or the last going back.
	std::int32_t cycle_index( std::int32_t selected, std::size_t total, bool back ) noexcept;

	// the first completion the list shows so that selected is among the shown ones: the list scrolls
	// only as far as it must.
	std::size_t shown_first( std::size_t first, std::int32_t selected, std::size_t shown ) noexcept;
}
