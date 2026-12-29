#include "events.h"

namespace p2sr {

	bool Events::add( event_t event, raw_fn_t function, void* context ) noexcept {
		const auto index = static_cast< std::size_t >( event );
		if( !function || index >= event_count )
			return false;

		// the first free slot, unless this listener is there already.
		auto&       listeners = m_listeners[ index ];
		std::size_t free_slot = m_used[ index ];

		for( std::size_t slot = 0; slot < m_used[ index ]; ++slot ) {
			if( listeners[ slot ].m_function == function && listeners[ slot ].m_context == context )
				return false;

			if( !listeners[ slot ].m_function && free_slot == m_used[ index ] )
				free_slot = slot;
		}

		// no room.
		if( free_slot == max_listeners )
			return false;

		// take it.
		listeners[ free_slot ] = { function, context };

		if( free_slot == m_used[ index ] )
			++m_used[ index ];

		return true;
	}

	void Events::remove( event_t event, raw_fn_t function, void* context ) noexcept {
		const auto index = static_cast< std::size_t >( event );
		if( index >= event_count )
			return;

		// clear the slot instead of compacting, so a dispatch in progress never skips or repeats a listener.
		auto& listeners = m_listeners[ index ];

		for( std::size_t slot = 0; slot < m_used[ index ]; ++slot ) {
			if( listeners[ slot ].m_function == function && listeners[ slot ].m_context == context )
				listeners[ slot ] = { };
		}

		forget_free_slots( index );
	}

	void Events::remove_listeners( void* context ) noexcept {
		for( std::size_t index = 0; index < event_count; ++index ) {
			auto& listeners = m_listeners[ index ];

			for( std::size_t slot = 0; slot < m_used[ index ]; ++slot ) {
				if( listeners[ slot ].m_function && listeners[ slot ].m_context == context )
					listeners[ slot ] = { };
			}

			forget_free_slots( index );
		}
	}

	// the free slots at the table's end.
	void Events::forget_free_slots( std::size_t index ) noexcept {
		while( m_used[ index ] > 0 && !m_listeners[ index ][ m_used[ index ] - 1 ].m_function )
			--m_used[ index ];
	}

	bool Events::available( event_t event ) const noexcept {
		const auto index = static_cast< std::size_t >( event );
		return index < event_count && m_available[ index ];
	}

	void Events::set_available( event_t event, bool available ) noexcept {
		const auto index = static_cast< std::size_t >( event );
		if( index < event_count )
			m_available[ index ] = available;
	}

	std::size_t Events::listener_count( event_t event ) const noexcept {
		const auto index = static_cast< std::size_t >( event );
		if( index >= event_count )
			return 0;

		std::size_t count = 0;

		for( std::size_t slot = 0; slot < m_used[ index ]; ++slot )
			count += m_listeners[ index ][ slot ].m_function != nullptr;

		return count;
	}

}
