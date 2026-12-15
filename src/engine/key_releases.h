#pragma once

#include "abi.h"
#include "hook.h"
#include "portal2_context.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	class FrameMetrics;

	// the keys that went up, for what the game leaves out of their binds
	// (#710). The game reads its input more often than it draws, and each read
	// forgets the last one's events, so this listens to every read
	// (docs/re/frontend.md, "Keys let go"). The frame trace times each read
	// there too (#1161). Game thread only.
	class KeyReleases {
	public:
		KeyReleases( ) = default;
		~KeyReleases( );
		KeyReleases( const KeyReleases& )            = delete;
		KeyReleases& operator=( const KeyReleases& ) = delete;

		// false, changing nothing, when the input system isn't there.
		bool install( const portal2_modules_t& modules );
		void remove( );

		// a key the game must not see (#1072): called for each key press and
		// release of a read, by its engine code; true takes the event, which
		// the game then reads as a press or release of no key. null: every
		// key goes to the game. set only while a custom action remaps one.
		using filter_fn_t = bool ( * )( void* context, std::int32_t code, bool pressed );

		void set_filter( filter_fn_t filter, void* context ) noexcept {
			m_filter_context = context;
			m_filter         = filter;
		}

		// the frame trace each read is timed for; null for none. it belongs
		// to the client and outlives the hook.
		void set_frame_trace( FrameMetrics* metrics ) noexcept {
			m_metrics = metrics;
		}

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
		filter_fn_t                    m_filter{ };
		void*                          m_filter_context{ };
		FrameMetrics*                  m_metrics{ };
	};

}
