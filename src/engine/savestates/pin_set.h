#pragma once

#include <cstddef>
#include <cstdint>
#include <mutex>

// the objects outside the arena that a savestate refers to: MP3
// decoders, Bink videos. adapted from ChocolateLoading (MIT, Copyright (c)
// 2026 Blenderiste09; see arena.h).
namespace p2sr::savestates {

	// one bit per savestate slot.
	using slot_mask_t = std::uint32_t;
	inline constexpr std::size_t max_slots{ 32 };

	constexpr slot_mask_t slot_bit( std::size_t slot ) noexcept {
		return static_cast< slot_mask_t >( 1u << slot );
	}

	inline std::size_t slot_count( slot_mask_t mask ) noexcept {
		std::size_t count = 0;

		for( ; mask; mask &= mask - 1 )
			++count;

		return count;
	}

	// each object carries the savestates that refer to it and whether the
	// current timeline has it. when the game destroys one a savestate still
	// refers to, the destruction waits; one no savestate refers to and the
	// current timeline doesn't have is destroyed for good. a restore makes
	// the restored savestate's objects live again and discards the others
	// (discard before the memory is copied back, revive after).
	template < std::size_t capacity >
	class PinSet {
	public:
		bool overflowed( ) const noexcept {
			return m_overflow;
		}

		// the game made object.
		void created( void* object ) {
			std::lock_guard< std::mutex > guard{ m_mutex };

			// an address used again after a destruction we didn't see: a new object.
			std::size_t index = find( object );
			if( index == npos && m_count < capacity )
				index = m_count++;

			if( index == npos )
				m_overflow = true;
			else
				m_entries[ index ] = entry_t{ object, 0, true };
		}

		// the game destroys object: true to destroy it now, false when a
		// savestate still needs it.
		bool destroyed( void* object ) {
			std::lock_guard< std::mutex > guard{ m_mutex };
			const std::size_t             index = find( object );
			const bool                    now   = index == npos || !m_entries[ index ].m_mask;

			if( index != npos ) {
				if( now )
					m_entries[ index ] = m_entries[ --m_count ];
				else
					m_entries[ index ].m_alive = false;
			}

			return now;
		}

		// a savestate was taken in slot: it refers to every live object.
		void pin( std::size_t slot ) {
			std::lock_guard< std::mutex > guard{ m_mutex };

			for( std::size_t index = 0; index < m_count; ++index )
				if( m_entries[ index ].m_alive )
					m_entries[ index ].m_mask |= slot_bit( slot );
		}

		// before slot is restored: what the restored timeline won't have is
		// no longer alive, and what no savestate refers to is destroyed
		// while its owners are still intact.
		template < typename destroy_t >
		void discard( std::size_t slot, destroy_t destroy ) {
			{
				std::lock_guard< std::mutex > guard{ m_mutex };

				for( std::size_t index = 0; index < m_count; ++index )
					if( !( m_entries[ index ].m_mask & slot_bit( slot ) ) )
						m_entries[ index ].m_alive = false;
			}

			destroy_unused( destroy );
		}

		// after slot was restored: its objects are alive again.
		void revive( std::size_t slot ) {
			std::lock_guard< std::mutex > guard{ m_mutex };

			for( std::size_t index = 0; index < m_count; ++index )
				if( m_entries[ index ].m_mask & slot_bit( slot ) )
					m_entries[ index ].m_alive = true;
		}

		// slot's savestate is gone: destroy what nothing refers to any more.
		template < typename destroy_t >
		void unpin( std::size_t slot, destroy_t destroy ) {
			{
				std::lock_guard< std::mutex > guard{ m_mutex };

				for( std::size_t index = 0; index < m_count; ++index )
					m_entries[ index ].m_mask &= ~slot_bit( slot );
			}

			destroy_unused( destroy );
		}

	private:
		struct entry_t {
			void*       m_object;
			slot_mask_t m_mask;
			bool        m_alive;
		};

		static constexpr std::size_t npos{ static_cast< std::size_t >( -1 ) };

		std::size_t find( void* object ) const noexcept {
			for( std::size_t index = 0; index < m_count; ++index )
				if( m_entries[ index ].m_object == object )
					return index;

			return npos;
		}

		// forget what neither the current timeline nor a savestate has, then
		// destroy it outside the lock.
		template < typename destroy_t >
		void destroy_unused( destroy_t destroy ) {
			void*       doomed[ capacity ];
			std::size_t count = 0;
			{
				std::lock_guard< std::mutex > guard{ m_mutex };

				for( std::size_t index = 0; index < m_count; ) {
					const entry_t entry = m_entries[ index ];
					if( entry.m_alive || entry.m_mask ) {
						++index;
						continue;
					}

					// the last entry takes its place.
					doomed[ count++ ]  = entry.m_object;
					m_entries[ index ] = m_entries[ --m_count ];
				}
			}

			for( std::size_t index = 0; index < count; ++index )
				destroy( doomed[ index ] );
		}

		std::mutex  m_mutex;
		entry_t     m_entries[ capacity ]{ };
		std::size_t m_count{ };
		bool        m_overflow{ };
	};

}
