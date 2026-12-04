#pragma once

#include "abi.h"
#include "hook.h"
#include "portal2_context.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	// the keys that went up, for what the game leaves out of their binds
	// (#710). The game reads its input more often than it draws, and each read
	// forgets the last one's events, so this listens to every read
	// (docs/re/frontend.md, "Keys let go"). Game thread only.
	class KeyReleases {
	public:
		KeyReleases( ) = default;
		~KeyReleases( );
		KeyReleases( const KeyReleases& )            = delete;
		KeyReleases& operator=( const KeyReleases& ) = delete;

		// false, changing nothing, when the input system isn't there.
		bool install( const portal2_modules_t& modules );
		void remove( );

		// calls let_go( code ) for every key that went up since the last call,
		// by its engine code; the game has run its own releases by then.
		template < typename function_t >
		void take( const function_t& let_go ) {
			for( std::size_t index = 0; index < m_count; ++index )
				let_go( m_codes[ index ] );
			m_count = 0;
		}

	private:
		using poll_fn_t = void( P2SR_THISCALL* )( void* );

		static void P2SR_THISCALL_HOOK PollInputState( void* self P2SR_EDX );

		static KeyReleases* m_instance;

		VmtHook                        m_poll;
		std::array< std::int32_t, 32 > m_codes{ };  // more than that between two frames are dropped
		std::size_t                    m_count{ };
	};

}
