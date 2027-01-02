#pragma once

#include "aliases.h"

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace p2sr {
	class EngineBridge;
}

// keys that run several commands. when a key goes up, the game runs the '-' of its bind's first
// command only, so in "+jump; +use" the use would stay held: this sends the releases the game
// leaves out.
namespace p2sr::game_options {
	// what a key's release needs after the game's own: each "+command" of the bind but a first one, as
	// its "-command". false for none. line keeps its end when it is too small for all of them.
	bool missing_releases( const char* bind, std::int32_t code, char* line, std::size_t size ) noexcept;

	// every command a key's press or release runs through its bind, in order, without the key's code:
	// on a press the bind's commands; on a release, for a bind that starts with a '+', the first one's
	// '-', the others again and what missing_releases sends. visit gets slices, never a copy.
	using command_visit_fn_t = void ( * )( void* context, std::string_view command );
	void key_commands( const char* bind, bool pressed, command_visit_fn_t visit, void* context ) noexcept;

	// whether a key's press or release runs this command through its bind, straight or by an alias (alias tells what one
	// runs, null for none). the game may have put the key's code after the command.
	bool key_runs( const char* bind, bool pressed, std::int32_t code, std::string_view command, alias_value_fn_t alias,
	               void* context ) noexcept;

	// a key went up, and the game has run its own release: runs the rest. it
	// allocates nothing.
	void release_key( EngineBridge& game, std::int32_t code ) noexcept;
}
