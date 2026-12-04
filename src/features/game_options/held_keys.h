#pragma once

#include "game_options_model.h"

#include <cstddef>
#include <cstdint>

// keys that run several commands (#710). When a key goes up, the game runs the
// '-' of its bind's first command only, so in "+jump; +use" the use would stay
// held. This sends the releases the game leaves out. Portable: the tests drive
// it with made-up keys.
namespace p2sr::game_options {
	// what a key's release needs after the game's own: each "+command" of the
	// bind but a first one, as its "-command". false for none. line keeps its
	// end when it is too small for all of them.
	bool missing_releases( const char* bind, std::int32_t code, char* line, std::size_t size ) noexcept;

	struct held_sources_t {
		// as sources_t's.
		const char* ( *m_binding )( void* context, std::int32_t code );
		bool ( *m_command )( void* context, const char* command );
		void* m_context;
	};

	// a key went up, and the game has run its own release: runs the rest. it
	// allocates nothing.
	void release_key( const held_sources_t& sources, std::int32_t code ) noexcept;
}
