#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr {
	// one corner of a world overlay triangle (#388), in back buffer pixels.
	// colour as 0xAARRGGBB, straight alpha, blended across the triangle: a
	// corner at alpha 0 gives a soft edge. m_z is the depth buffer's value
	// there (0 at the near plane, 1 at the far one), for the draw that tests
	// the shapes against the scene's depth (#408). m_u and m_v are texture
	// coordinates where a texture is drawn with it (the labels' text); on a
	// world edge m_u counts pixels along it and m_v is 1, so the part a wall
	// hides is drawn dashed; else both are 0.
	struct shape_vertex_t {
		float         m_x;
		float         m_y;
		float         m_z;
		std::uint32_t m_colour;
		float         m_u;
		float         m_v;
	};

	// a 3D view's rect on the back buffer, in pixels: the whole screen, or
	// one player's part of it in split screen (#1081).
	struct screen_view_t {
		float m_x;
		float m_y;
		float m_width;
		float m_height;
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
		// split screen: 1 + the index of the view it stands in, and that
		// view's rect, which it stays inside; 0 for the only view.
		std::uint8_t  m_view;
		screen_view_t m_area;
	};

	// one frame of the world drawing: its triangles (three vertices each) and
	// labels, for one 3D view. In split screen each view has a frame of its
	// own, projected into its rect and clipped to it (#1081).
	struct screen_frame_t {
		static constexpr std::size_t triangle_capacity{ 6144 };
		// a view's labels, and room for two split-screen views' once shown
		// together.
		static constexpr std::size_t view_label_capacity{ 32 };
		static constexpr std::size_t label_capacity{ view_label_capacity * 2 };

		std::array< shape_vertex_t, triangle_capacity * 3 > m_vertices{ };
		std::size_t                                         m_triangles{ };
		std::array< screen_label_t, label_capacity >        m_labels{ };
		std::size_t                                         m_label_count{ };
		screen_view_t                                       m_area{ };  // the view it was projected for
		std::uint8_t                                        m_view{ };  // split screen: 1 + the view's index in its frame; 0 for the only view
	};

	// the world drawing's frames from the game thread (the engine bridge
	// projects its shapes every frame) to the render thread, which draws
	// them (#91, #371, #388, #408): a few frames of fixed size handed over
	// lock-free, so neither side allocates, waits or sees a half-written
	// frame. A frame reaches the screen one of two ways:
	// - published: the newest one is drawn over everything when the UI
	//   presents, and again at every present until a newer one comes;
	// - shown (scene depth, engine/world/scene_depth.h): the render thread drew
	//   it against the scene's depth where the 3D view ended, in order with
	//   the rest of the frame, and the next present composites that. It is
	//   shown at that one present only.
	// The render thread and the present are one thread, or jobs that never
	// overlap (the material system's queue).
	class ScreenLines {
	public:
		static constexpr std::size_t triangle_capacity{ screen_frame_t::triangle_capacity };
		static constexpr std::size_t label_capacity{ screen_frame_t::label_capacity };
		// the game thread may run up to two frames ahead of the render
		// thread (fixes/fps/queued_frames.h), each with a frame per split-screen
		// view queued to draw against the depth, one more frame being filled
		// and one on the screen; two spare, so a slow frame never leaves the
		// overlay out.
		static constexpr std::size_t frame_count{ 9 };

		// the game thread: a frame to fill, or null when all are in use.
		screen_frame_t* begin( ) noexcept {
			for( std::size_t index = 0; index < frame_count; ++index ) {
				std::uint8_t expected = state_free;
				if( m_states[ index ].compare_exchange_strong( expected, state_used, std::memory_order_acquire, std::memory_order_relaxed ) ) {
					m_frames[ index ].m_triangles   = 0;
					m_frames[ index ].m_label_count = 0;
					return &m_frames[ index ];
				}
			}

			return nullptr;
		}

		// the game thread: frame, filled, is the newest to draw over
		// everything; a published one the render thread never took is let go.
		void publish( screen_frame_t* frame ) noexcept {
			const std::uint32_t index = index_of( frame );
			if( index == none )
				return;

			const std::uint32_t old = m_latest.exchange( index, std::memory_order_acq_rel );
			if( old != none )
				release( &m_frames[ old ] );
		}

		// any thread: a frame from begin( ) that won't be drawn.
		void release( const screen_frame_t* frame ) noexcept {
			const std::uint32_t index = index_of( frame );
			if( index != none )
				m_states[ index ].store( state_free, std::memory_order_release );
		}

		// which of the frames frame is, or none.
		std::uint32_t index_of( const screen_frame_t* frame ) const noexcept {
			const auto first   = reinterpret_cast< std::uintptr_t >( m_frames.data( ) );
			const auto address = reinterpret_cast< std::uintptr_t >( frame );
			if( address < first || ( address - first ) % sizeof( screen_frame_t ) != 0 || ( address - first ) / sizeof( screen_frame_t ) >= frame_count )
				return none;

			return static_cast< std::uint32_t >( ( address - first ) / sizeof( screen_frame_t ) );
		}

		// the render thread: frame was drawn against the scene's depth
		// (drawn), or couldn't be; the next present shows it. A later
		// split-screen view of the same frame drew into the same picture:
		// the two views' labels show together, from the one frame kept.
		void show( const screen_frame_t* frame, bool drawn ) noexcept {
			const std::uint32_t index = index_of( frame );
			if( index != none && frame->m_view > 1 && m_scene_ready && m_held_scene && m_held != none && m_held != index ) {
				// the labels go to the frame with triangles, which the UI
				// composites by; the other frame goes back.
				screen_frame_t* kept  = &m_frames[ m_held ];
				screen_frame_t* other = &m_frames[ index ];
				if( kept->m_triangles == 0 && other->m_triangles != 0 ) {
					kept  = other;
					other = &m_frames[ m_held ];
				}
				for( std::size_t label = 0; label < other->m_label_count && kept->m_label_count < label_capacity; ++label )
					kept->m_labels[ kept->m_label_count++ ] = other->m_labels[ label ];
				if( kept == &m_frames[ index ] )
					hold( index );  // lets the one held go
				else
					release( other );
				m_scene_drawn = m_scene_drawn && drawn;
				return;
			}

			hold( index );
			m_held_scene  = true;
			m_scene_ready = true;
			m_scene_drawn = drawn;
		}

		// the render thread, when it presents: the frame to show now, or
		// null. in_scene: its triangles were drawn against the scene's depth
		// already, and only the labels and that drawing are left to show.
		const screen_frame_t* present( bool& in_scene ) noexcept {
			in_scene = false;
			if( m_scene_ready ) {
				m_scene_ready = false;
				in_scene      = m_scene_drawn;
				// one published before the 3D view came back is older: kept, it
				// would show again, for good, once the drawing ends (#641).
				const std::uint32_t old = m_latest.exchange( none, std::memory_order_acq_rel );
				if( old != none )
					release( &m_frames[ old ] );
				return held( );
			}
			if( m_latest.load( std::memory_order_relaxed ) != none ) {
				const std::uint32_t index = m_latest.exchange( none, std::memory_order_acq_rel );
				if( index != none ) {
					hold( index );
					m_held_scene = false;
				}
			}

			return m_held_scene ? nullptr : held( );
		}

		// the render thread: whether present( ) has anything to show.
		bool pending( ) const noexcept {
			if( m_scene_ready || m_latest.load( std::memory_order_relaxed ) != none )
				return true;

			const screen_frame_t* frame = held( );
			return !m_held_scene && frame && ( frame->m_triangles != 0 || frame->m_label_count != 0 );
		}

	private:
		static constexpr std::uint32_t none{ 0xFFFFFFFFu };
		static constexpr std::uint8_t  state_free{ 0 };
		static constexpr std::uint8_t  state_used{ 1 };

		// the render thread keeps one frame on the screen until another
		// replaces it.
		void hold( std::uint32_t index ) noexcept {
			if( index == none || index == m_held )
				return;
			if( m_held != none )
				release( &m_frames[ m_held ] );
			m_held = index;
		}

		const screen_frame_t* held( ) const noexcept {
			return m_held != none ? &m_frames[ m_held ] : nullptr;
		}

		std::array< screen_frame_t, frame_count >              m_frames{ };
		std::array< std::atomic< std::uint8_t >, frame_count > m_states{ };
		std::atomic< std::uint32_t >                           m_latest{ none };  // the newest published frame, not yet taken

		// the render thread's.
		std::uint32_t m_held{ none };  // the frame on the screen
		bool          m_held_scene{ };
		bool          m_scene_ready{ };
		bool          m_scene_drawn{ };
	};
}
