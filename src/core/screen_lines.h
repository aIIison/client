#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr {
	// one corner of a world overlay triangle (#388), in back buffer pixels.
	// colour as 0xAARRGGBB, straight alpha, blended across the triangle: a
	// corner at alpha 0 gives a soft edge. m_u and m_v are texture
	// coordinates where a texture is drawn with it (the labels' text), else 0.
	struct shape_vertex_t {
		float         m_x;
		float         m_y;
		std::uint32_t m_colour;
		float         m_u;
		float         m_v;
	};

	// a label in the world: a pill in the UI's font, standing on a screen
	// point and drawn over everything. The UI lays labels out so they never
	// overlap; nearer ones and the focused one get the space first.
	struct screen_label_t {
		static constexpr std::size_t max_text{ 31 };

		float         m_x;  // the point it stands on, pixels
		float         m_y;
		float         m_depth;                 // how far the point is in front of the camera
		float         m_opacity;               // 0 to 1
		std::uint32_t m_colour;                // its dot, 0xAARRGGBB
		std::uint32_t m_key;                   // the same label from frame to frame
		bool          m_focus;                 // drawn with the focus ring
		char          m_text[ max_text + 1 ];  // UTF-8
	};

	// the world drawing's triangles and labels from the game thread (the
	// engine bridge projects its shapes every frame) to the thread that
	// presents (the UI draws them under its documents): a lock-free triple
	// buffer of fixed size, so neither side allocates, waits or sees a
	// half-written frame (#91, #371, #388).
	class ScreenLines {
	public:
		static constexpr std::size_t triangle_capacity{ 6144 };
		static constexpr std::size_t label_capacity{ 32 };

		// the game thread: the buffers to fill this frame, fixed arrays of
		// triangle_capacity triangles (three vertices each) and
		// label_capacity labels; then publish both counts.
		shape_vertex_t* write_triangles( ) noexcept {
			return m_buffers[ m_write ].m_vertices.data( );
		}
		screen_label_t* write_labels( ) noexcept {
			return m_buffers[ m_write ].m_labels.data( );
		}
		void publish( std::size_t triangles, std::size_t labels ) noexcept {
			m_buffers[ m_write ].m_triangles   = triangles < triangle_capacity ? triangles : triangle_capacity;
			m_buffers[ m_write ].m_label_count = labels < label_capacity ? labels : label_capacity;
			m_write                            = m_middle.exchange( m_write | fresh, std::memory_order_acq_rel ) & index_mask;
		}

		// the presenting thread: the newest published triangles; they and
		// the frame's labels stay valid until the next call.
		const shape_vertex_t* read( std::size_t& triangles ) noexcept {
			if( m_middle.load( std::memory_order_relaxed ) & fresh )
				m_read = m_middle.exchange( m_read, std::memory_order_acq_rel ) & index_mask;
			triangles = m_buffers[ m_read ].m_triangles;
			return m_buffers[ m_read ].m_vertices.data( );
		}

		// the same frame's labels, after read( ).
		const screen_label_t* labels( std::size_t& count ) const noexcept {
			count = m_buffers[ m_read ].m_label_count;
			return m_buffers[ m_read ].m_labels.data( );
		}

	private:
		static constexpr std::uint32_t fresh{ 4 };
		static constexpr std::uint32_t index_mask{ 3 };

		struct buffer_t {
			std::array< shape_vertex_t, triangle_capacity * 3 > m_vertices{ };
			std::size_t                                         m_triangles{ };
			std::array< screen_label_t, label_capacity >        m_labels{ };
			std::size_t                                         m_label_count{ };
		};

		std::array< buffer_t, 3 >    m_buffers{ };
		std::uint32_t                m_write{ 0 };   // the game thread's
		std::atomic< std::uint32_t > m_middle{ 1 };  // the hand-over, with fresh set when published
		std::uint32_t                m_read{ 2 };    // the presenting thread's
	};
}
