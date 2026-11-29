#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr {
	// one line on the screen, in back buffer pixels, colour as 0xAARRGGBB
	// (straight alpha).
	struct screen_line_t {
		float         m_x0;
		float         m_y0;
		float         m_x1;
		float         m_y1;
		std::uint32_t m_colour;
	};

	// the world drawing's lines from the game thread (the engine bridge
	// projects its shapes every frame) to the thread that presents (the UI
	// draws them): a lock-free triple buffer of fixed size, so neither side
	// allocates, waits or sees a half-written frame (#91).
	class ScreenLines {
	public:
		static constexpr std::size_t capacity{ 2048 };

		// the game thread: the buffer to fill this frame. a fixed array; set
		// its count, then publish.
		screen_line_t* write_buffer( ) noexcept {
			return m_buffers[ m_write ].m_lines.data( );
		}
		void publish( std::size_t count ) noexcept {
			m_buffers[ m_write ].m_count = count < capacity ? count : capacity;
			m_write                      = m_middle.exchange( m_write | fresh, std::memory_order_acq_rel ) & index_mask;
		}

		// the presenting thread: the newest published lines; they stay valid
		// until the next call.
		const screen_line_t* read( std::size_t& count ) noexcept {
			if( m_middle.load( std::memory_order_relaxed ) & fresh )
				m_read = m_middle.exchange( m_read, std::memory_order_acq_rel ) & index_mask;
			count = m_buffers[ m_read ].m_count;
			return m_buffers[ m_read ].m_lines.data( );
		}

	private:
		static constexpr std::uint32_t fresh{ 4 };
		static constexpr std::uint32_t index_mask{ 3 };

		struct buffer_t {
			std::array< screen_line_t, capacity > m_lines{ };
			std::size_t                           m_count{ };
		};

		std::array< buffer_t, 3 >    m_buffers{ };
		std::uint32_t                m_write{ 0 };   // the game thread's
		std::atomic< std::uint32_t > m_middle{ 1 };  // the hand-over, with fresh set when published
		std::uint32_t                m_read{ 2 };    // the presenting thread's
	};
}
