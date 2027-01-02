#pragma once

#include "component.h"
#include "console_commands.h"
#include "game_state.h"

#include <cstddef>

namespace p2sr {

	// the game's own `map` command, run while challenge mode plays, shuts the server down and then never loads the new
	// map, or hangs. leaving the map first works. so this wraps the command and turns such a call into `disconnect;
	// map <same arguments>`. every other `map` goes through unchanged. game thread only.
	class MapFromChallenge : public SelfAdding< MapFromChallenge, Component > {
	public:
		// whether a `map` now has to leave the map first.
		static bool needs_disconnect( const game_state_t& state ) noexcept;

		// writes "disconnect; map <arguments>". false when it doesn't fit, or an argument could end the
		// command early (a ';', a quote or a line break). the call then goes through as it was.
		static bool forward_line( const sdk::CCommand& command, char* out, std::size_t size ) noexcept;

		MapFromChallenge( );

		void first_frame( ) override;
		void remove( ) override;

	private:
		static MapFromChallenge* m_instance;
		static void              map( const sdk::CCommand& command );

		// whether this call was turned into the forwarded one.
		bool forward( const sdk::CCommand& command );

		CommandWrap m_map;
		bool        m_forwarding{ };  // our own `disconnect; map` is on its way
	};

}
