#pragma once

#include "engine/cmd.h"

#include <string_view>

namespace p2sr {

	// the game's aliases (docs/re/console.md, "Aliases"), read where the engine keeps them. game thread only.
	class Aliases {
	public:
		// false when the list wasn't found.
		bool install( );

		// for the tests: the address of a list's head.
		void attach( sdk::cmdalias_t* const* head ) noexcept {
			m_head = head;
		}

		void remove( ) noexcept {
			m_head = nullptr;
		}

		// what the alias named name runs, ignoring case; null for no such alias or no list.
		const char* value( std::string_view name ) const noexcept;

	private:
		sdk::cmdalias_t* const* m_head{ };
	};

	// how deep expand_aliases follows aliases inside each other. the game itself has no limit, and an alias that runs
	// itself would never end.
	inline constexpr int max_alias_depth{ 8 };

	using alias_value_fn_t = const char* (*)( void* context, std::string_view name );
	using alias_visit_fn_t = void ( * )( void* context, std::string_view command );

	// visits command, or, when its first word names an alias, each command that alias runs, through aliases
	// inside it up to max_alias_depth deep. nothing here allocates.
	void expand_aliases( std::string_view command, alias_value_fn_t value, void* value_context, alias_visit_fn_t visit,
	                     void* visit_context ) noexcept;

	// the same for each command of a console line.
	void expand_line( std::string_view line, alias_value_fn_t value, void* value_context, alias_visit_fn_t visit,
	                  void* visit_context ) noexcept;
}
