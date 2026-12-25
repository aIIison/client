#pragma once

#include "window.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr {
	// keys held when a screen opened: the OS repeats a held key as presses, so W held through a chamber's end would act
	// in the CM finish screen. those repeats, and the text they type, are dropped until the key is let go. only for the
	// UI: the game still gets everything. lock-free, from any thread.
	class StaleKeys {
	public:
		// the window thread, every event, wherever it goes after: true for a
		// stale key's press and for the text that press types, which no
		// screen gets.
		bool drop( const os::input_event_t& event ) noexcept {
			switch( event.m_kind ) {
			case os::input_kind_t::key_down:
				m_drop_text = press( event.m_key );
				return m_drop_text;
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

		// the window thread, before drop: whether the key was down already, so that the OS only repeats it.
		bool repeats( const os::input_event_t& event ) noexcept {
			const std::atomic< std::uint8_t >* key = slot( event.m_key );
			return event.m_kind == os::input_kind_t::key_down && key && ( key->load( std::memory_order_relaxed ) & held );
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

		// notes a press; true when the key is stale.
		bool press( os::key_t pressed ) noexcept {
			std::atomic< std::uint8_t >* key = slot( pressed );
			if( !key )
				return false;

			// a new press clears what an earlier one left; a repeat keeps it.
			std::uint8_t state = key->load( std::memory_order_relaxed );
			while( !( state & held ) && !key->compare_exchange_weak( state, held, std::memory_order_relaxed ) ) {
			}

			return ( state & held ) && ( state & stale );
		}

		// null for a key with no name: those never go stale.
		std::atomic< std::uint8_t >* slot( os::key_t key ) noexcept {
			const auto index = static_cast< std::size_t >( key );
			return key == os::key_t::unknown || index >= key_count ? nullptr : &m_keys[ index ];
		}

		std::array< std::atomic< std::uint8_t >, key_count > m_keys{ };
		bool                                                 m_drop_text{ };  // the window thread's
	};
}
