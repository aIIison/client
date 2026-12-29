#pragma once

#include <cstdint>
#include <string>
#include <string_view>

// which console commands a demo has, and how much of each. nothing private goes in: no chat, no password, no path and
// nothing a player types that isn't a gameplay command's argument.
namespace p2sr::demos {
	enum class recorded_t : std::uint8_t {
		never,
		by_name,  // what follows the name is left out
		whole,
	};

	// name and what follows it, as the console got them. flags are the game's FCVAR_* values of it.
	recorded_t recorded( std::string_view name, std::string_view arguments, int flags ) noexcept;

	// a button's command: "+attack" or "-attack".
	inline bool button_command( std::string_view name ) noexcept {
		return name.size( ) > 1 && ( name.front( ) == '+' || name.front( ) == '-' );
	}

	// a command as a demo has it: a long one is cut, and what is left out is said. empty for one it never has.
	std::string recorded_text( std::string_view name, std::string_view arguments, int flags );
}
