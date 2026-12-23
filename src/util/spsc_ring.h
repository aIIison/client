#pragma once

#include <array>
#include <atomic>
#include <cstddef>

namespace p2sr {
	// a fixed ring that hands values from one thread to another (the UI's
	// input from the window thread, its events to the game thread): one
	// producer and one consumer at a time, lock-free, never allocating. each
	// side works in a slot in place, so a large value is never copied: the
	// producer fills reserve( )'s slot and publishes it, the consumer reads
	// front( ) and pops it once done. it holds capacity values, a power of
	// two so the running counts wrap cleanly.
	template < typename value_t, std::size_t capacity >
	class SpscRing {
		static_assert( capacity > 0 && ( capacity & ( capacity - 1 ) ) == 0, "the capacity must be a power of two" );

	public:
		// the producer: the next free slot, or null while the ring is full.
		value_t* reserve( ) noexcept {
			const std::size_t head = m_head.load( std::memory_order_relaxed );
			if( head - m_tail.load( std::memory_order_acquire ) == capacity )
				return nullptr;

			return &m_slots[ head % capacity ];
		}

		// the producer: the slot reserve( ) gave is filled and goes to the consumer.
		void publish( ) noexcept {
			m_head.store( m_head.load( std::memory_order_relaxed ) + 1, std::memory_order_release );
		}

		// the producer: false, dropping value, while the ring is full.
		bool push( const value_t& value ) noexcept {
			value_t* slot = reserve( );
			if( !slot )
				return false;

			*slot = value;
			publish( );

			return true;
		}

		// the consumer: the oldest value, or null while none waits.
		value_t* front( ) noexcept {
			const std::size_t tail = m_tail.load( std::memory_order_relaxed );
			if( tail == m_head.load( std::memory_order_acquire ) )
				return nullptr;

			return &m_slots[ tail % capacity ];
		}

		// the consumer: done with front( )'s value; its slot is free again.
		void pop( ) noexcept {
			m_tail.store( m_tail.load( std::memory_order_relaxed ) + 1, std::memory_order_release );
		}

		// either side: whether nothing waits, as of now. two atomic loads.
		bool empty( ) const noexcept {
			return m_head.load( std::memory_order_acquire ) == m_tail.load( std::memory_order_acquire );
		}

	private:
		std::array< value_t, capacity > m_slots{ };
		std::atomic< std::size_t >      m_head{ };  // values published, ever
		std::atomic< std::size_t >      m_tail{ };  // values popped, ever
	};
}
