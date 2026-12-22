#pragma once

#include "portal2_context.h"

#include <cstddef>
#include <string_view>

namespace p2sr {

	namespace game {
		struct engine_signatures_t;
	}

	// one alias of the console's list (cmd.cpp's cmdalias_t): the list is
	// singly linked, newest first; the value ends in a newline.
	struct cmd_alias_t {
		cmd_alias_t* m_next;
		char         m_name[ 32 ];
		char*        m_value;
	};

	// the game's aliases (docs/re/console.md, "Aliases"), read where
	// the engine keeps them. game thread only.
	class Aliases {
	public:
		// false, with the reason in problem, when the list isn't known on
		// this OS or wasn't found.
		bool install( const portal2_modules_t& modules, const game::engine_signatures_t& signatures,
		              const char*& problem ) noexcept;

		// for the tests: the address of a list's head.
		void attach( cmd_alias_t* const* head ) noexcept {
			m_head = head;
		}

		void remove( ) noexcept {
			m_head = nullptr;
		}

		// what the alias named name runs, ignoring case; null for no such
		// alias or no list.
		const char* value( std::string_view name ) const noexcept;

	private:
		cmd_alias_t* const* m_head{ };
	};

	// the deepest alias expand_aliases follows inside another; the game
	// itself has no limit, and an alias that runs itself would never end.
	inline constexpr int max_alias_depth{ 8 };

	using alias_value_fn_t = const char* (*)( void* context, std::string_view name );
	using alias_visit_fn_t = void ( * )( void* context, std::string_view command );

	// visits command, or, when its first word names an alias, each command
	// that alias runs, through aliases inside it up to max_alias_depth deep.
	// nothing here allocates.
	void expand_aliases( std::string_view command, alias_value_fn_t value, void* value_context, alias_visit_fn_t visit,
	                     void* visit_context ) noexcept;
}
