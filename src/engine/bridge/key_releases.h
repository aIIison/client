#pragma once

#include "inputsystem/input_system.h"
#include "portal2_context.h"
#include "typed_hook.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace p2sr {

	class FrameMetrics;

	// the keys that went down and up: for what the game leaves out of their binds, and for
	// which key ran which game actions in a run. each of the game's reads forgets the last
	// one's events, so this listens to every read (docs/re/frontend.md). game thread only.
	class KeyReleases {
	public:
		KeyReleases( ) = default;
		~KeyReleases( );
		KeyReleases( const KeyReleases& )            = delete;
		KeyReleases& operator=( const KeyReleases& ) = delete;

		// false, changing nothing, when the input system isn't there.
		bool install( const portal2_modules_t& modules );
		void remove( );

		bool installed( ) const noexcept {
			return m_instance == this;
		}

		// a key the game must not see: called for each key press and release of a read, by its
		// engine code; true takes the event, which the game then reads as a press or release of
		// no key. null: every key goes to the game. set only while a custom action remaps one.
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

		// calls key( code, pressed ) for every key that went down or up since the last call, in order, by its engine
		// code; the game has given the console its binds by then. a taken key (the filter's) comes as code 0.
		template < typename function_t >
		void take( const function_t& key ) {
			std::copy_n( m_keys.begin( ), m_count, m_given.begin( ) );
			m_given_count = std::exchange( m_count, 0 );

			for( const key_t& given : *this )
				key( given.m_code, given.m_pressed );
		}

		struct key_t {
			std::int32_t m_code;
			bool         m_pressed;
		};

		// the keys that the last take( ) gave: the console runs their binds after it, in the same frame.
		const key_t* begin( ) const noexcept {
			return m_given.data( );
		}

		const key_t* end( ) const noexcept {
			return m_given.data( ) + m_given_count;
		}

		// how many there was no room for since the last call.
		std::uint32_t take_lost( ) noexcept {
			return std::exchange( m_lost, 0 );
		}

		// after a read of the game's: takes the filter's keys out of it and keeps the rest.
		void read_keys( sdk::IInputSystem* input );

	private:
		// IInputSystem::PollInputState: lets the game read, then goes through what that brought.
		static void PollInputState( sdk::IInputSystem* input );

		static KeyReleases* m_instance;

		static inline Hook< void( sdk::IInputSystem* input ) > m_PollInputState;

		std::array< key_t, 32 > m_keys{ };
		std::size_t             m_count{ };
		std::array< key_t, 32 > m_given{ };
		std::size_t             m_given_count{ };
		std::uint32_t           m_lost{ };  // more than that between two frames
		filter_fn_t             m_filter{ };
		void*                   m_filter_context{ };
		FrameMetrics*           m_metrics{ };
	};

}
