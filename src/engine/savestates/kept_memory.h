#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace p2sr::savestates {

	// game memory a restore leaves as it is now: m_count fields of m_size
	// bytes, m_stride bytes apart, from m_start.
	struct kept_span_t {
		std::uint8_t* m_start;
		std::size_t   m_size;
		std::size_t   m_stride;
		std::size_t   m_count;
	};

	// what keeps its value across a restore: the engine's frame clock
	// and the player's held input. take copies the spans out just before the
	// restore; put_back writes them over the restored memory right after, so
	// every kept field has its value from before the load and every other
	// byte the savestate's. Fixed storage: nothing allocates during a load.
	class KeptMemory {
	public:
		static constexpr std::size_t span_limit{ 64 };
		static constexpr std::size_t byte_limit{ 4096 };

		// false, adding nothing, for an empty span or one that doesn't fit.
		bool add( const kept_span_t& span ) noexcept {
			if( !span.m_start || !span.m_size || !span.m_count )
				return false;

			// fields may not overlap.
			if( span.m_count > 1 && span.m_stride < span.m_size )
				return false;

			if( m_count == span_limit || span.m_size * span.m_count > byte_limit - m_bytes )
				return false;

			m_spans[ m_count++ ] = span;
			m_bytes += span.m_size * span.m_count;

			return true;
		}

		// keeps the first count spans only.
		void truncate( std::size_t count ) noexcept {
			for( ; m_count > count; --m_count )
				m_bytes -= m_spans[ m_count - 1 ].m_size * m_spans[ m_count - 1 ].m_count;
		}

		void clear( ) noexcept {
			truncate( 0 );
		}

		std::size_t count( ) const noexcept {
			return m_count;
		}

		void take( ) noexcept {
			copy( true );
		}

		void put_back( ) noexcept {
			copy( false );
		}

	private:
		void copy( bool out ) noexcept {
			std::uint8_t* kept = m_kept.data( );

			for( std::size_t index = 0; index < m_count; ++index ) {
				const kept_span_t& span = m_spans[ index ];
				for( std::size_t field = 0; field < span.m_count; ++field ) {
					std::uint8_t* const memory = span.m_start + field * span.m_stride;

					if( out )
						std::memcpy( kept, memory, span.m_size );
					else
						std::memcpy( memory, kept, span.m_size );

					kept += span.m_size;
				}
			}
		}

		std::array< kept_span_t, span_limit >  m_spans{ };
		std::size_t                            m_count{ };
		std::size_t                            m_bytes{ };
		std::array< std::uint8_t, byte_limit > m_kept{ };
	};

}
