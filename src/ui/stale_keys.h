#pragma once

#include "window.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr {
	// keys held when a screen opened. A screen's key actions act
	// only on a press that began while it showed: a key held into it repeats
	// as presses from the OS, and W held through a chamber's end into the CM
	// finish screen, whose W watches the demo, started the demo. Those
	// repeats, and the text they type, are dropped until the key is let go.
	// This is the UI's view only: the game still gets every release and
	// whatever it got before, so a +forward held through the escape menu and
	// a restart drives the player from the first frame. Lock-free: the window
	// thread notes keys, any thread marks a screen opening.
	class StaleKeys {
	public:
		// the window thread, every event, wherever it goes after: true for a
		// stale key's press and for the text that press types, which no
		// screen gets.
		bool drop( const os::input_event_t& event ) noexcept {
			switch( event.m_kind ) {
			case os::input_kind_t::key_down: {
				std::atomic< std::uint8_t >* key = slot( event.m_key );
				if( !key ) {
					m_drop_text = false;
					return false;
				}

				// a new press clears what an earlier one left; a repeat keeps it.
				std::uint8_t state = key->load( std::memory_order_relaxed );
				while( !( state & held ) && !key->compare_exchange_weak( state, held, std::memory_order_relaxed ) ) {
				}

				m_drop_text = ( state & held ) && ( state & stale );
				return m_drop_text;
			}
			case os::input_kind_t::key_up:
				if( std::atomic< std::uint8_t >* key = slot( event.m_key ) )
					key->store( 0, std::memory_order_relaxed );

				m_drop_text = false;
				return false;
			case os::input_kind_t::text:
				return m_drop_text;
			case os::input_kind_t::focus_lost:
				// the keys are let go elsewhere, with no release here.
				for( std::atomic< std::uint8_t >& key : m_keys )
					key.store( 0, std::memory_order_relaxed );

				m_drop_text = false;
				return false;
			default:
				return false;
			}
		}

		// any thread: a screen opens, and every key held now is stale to it.
		void screen_opened( ) noexcept {
			for( std::atomic< std::uint8_t >& key : m_keys ) {
				std::uint8_t state = key.load( std::memory_order_relaxed );
				while( ( state & held ) && !( state & stale ) &&
				       !key.compare_exchange_weak( state, state | stale, std::memory_order_relaxed ) ) {
				}
			}
		}

	private:
		static constexpr std::uint8_t held{ 1u << 0 };
		static constexpr std::uint8_t stale{ 1u << 1 };
		static constexpr std::size_t  key_count{ static_cast< std::size_t >( os::key_t::count ) };

		// null for a key with no name: those never go stale.
		std::atomic< std::uint8_t >* slot( os::key_t key ) noexcept {
			const auto index = static_cast< std::size_t >( key );
			return key == os::key_t::unknown || index >= key_count ? nullptr : &m_keys[ index ];
		}

		std::array< std::atomic< std::uint8_t >, key_count > m_keys{ };
		bool                                                 m_drop_text{ };  // the window thread's
	};
}
