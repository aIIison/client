#pragma once

#include "overlay_shapes.h"
#include "render_d3d9.h"
#include "screen_lines.h"

#include <RmlUi/Core/Types.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

struct FT_FaceRec_;

namespace p2sr {
	// the world overlay's labels over the game's picture: pills like the HUD's chips (.tag.hud) with a dot of the
	// label's colour and its text, laid out so they never overlap (overlay::layout_labels). One that loses its place
	// fades out; one pushed up slides there, with a thin leader down to its point.
	// FreeType rasterises the font, as RmlUi does, into an atlas once per size, the first time a label shows; after
	// that a frame allocates nothing. Presenting thread.
	class WorldLabels {
	public:
		// the points of a label's dots, and the most triangles a frame of
		// labels takes: per label its pill, its dot, a leader with the
		// point's dot, and a quad per character.
		static constexpr std::size_t dot_points{ 12 };
		static constexpr std::size_t max_triangles{ ScreenLines::label_capacity *
		                                            ( overlay::shape_triangles( overlay::rounded_points, true ) +
		                                              2 * overlay::shape_triangles( dot_points, false ) +
		                                              overlay::line_triangles + 2 * screen_label_t::max_text ) };

		// draws the frame's labels between the render interface's
		// begin_frame and end_frame, on a back buffer height pixels high.
		void draw( D3d9RenderInterface& render, const screen_label_t* labels, std::size_t count, std::int32_t height );

		// lets the atlas go, before the device does.
		void release( D3d9RenderInterface& render ) noexcept;

	private:
		// a glyph in the atlas: its texture rectangle, its bitmap's place
		// from the pen on the baseline, and how far the pen moves.
		struct glyph_t {
			float m_u0;
			float m_v0;
			float m_u1;
			float m_v1;
			float m_left;
			float m_top;
			float m_width;
			float m_height;
			float m_advance;
		};

		// a label from frame to frame: how far it has faded in and how far
		// up it has slid.
		struct state_t {
			std::uint32_t m_key;
			float         m_shown;
			float         m_shift;
			bool          m_seen;
		};

		// a frame's labels and what is worked out for them. m_order lists them
		// by importance; m_boxes and m_followed go by the place in it.
		struct layout_t {
			const screen_label_t* m_labels;
			std::size_t           m_count;

			// pixels, from the theme's sizes in dp.
			float m_scale;
			float m_pill;
			float m_padding;
			float m_dot;
			float m_gap;
			float m_space;

			float m_step;  // how far a fade moves this frame

			std::size_t          m_order[ ScreenLines::label_capacity ];
			overlay::label_box_t m_boxes[ ScreenLines::label_capacity ];
			state_t*             m_followed[ ScreenLines::label_capacity ];

			const screen_label_t& label( std::size_t place ) const noexcept {
				return m_labels[ m_order[ place ] ];
			}
		};

		// printable ASCII and Latin-1.
		static constexpr std::size_t ascii_count{ 95 };
		static constexpr std::size_t glyph_count{ ascii_count + 96 };

		// the atlas: made again for another device or size, with the memory for
		// the triangles. false when there is nothing to draw with.
		bool prepare( D3d9RenderInterface& render, int pixels );
		void build( D3d9RenderInterface& render, int pixels );
		void build_atlas( D3d9RenderInterface& render, FT_FaceRec_* face, int pixels );

		// every glyph onto the atlas's shelves, a pixel apart, and into m_glyphs;
		// false when they don't fit.
		bool draw_glyphs( FT_FaceRec_* face, std::vector< unsigned char >& alpha, int atlas_height );

		// where each label stands this frame, and how far it has faded and slid.
		void     place( layout_t& layout ) const noexcept;
		void     follow( layout_t& layout ) noexcept;
		state_t* state_of( std::uint32_t key, const overlay::label_box_t& box ) noexcept;

		// the labels of one split-screen view (0: the only view), into sink.
		// the rect they are kept to, or null.
		const screen_view_t* add_view( overlay::triangle_sink_t& sink, const layout_t& layout, std::uint8_t view );
		void add_label( overlay::triangle_sink_t& sink, const layout_t& layout, std::size_t place, float opacity );
		void add_text( overlay::triangle_sink_t& sink, const char* text, float pen, float baseline,
		               std::uint32_t colour );

		const glyph_t* glyph( std::uint32_t character ) const noexcept;
		float          text_width( const char* text ) const noexcept;

		// the atlas, and the device and size it was built (or tried) for.
		Rml::TextureHandle                 m_atlas{ };
		IDirect3DDevice9*                  m_device{ };
		int                                m_pixels{ };
		float                              m_baseline{ };  // from a line's middle down to its baseline
		std::array< glyph_t, glyph_count > m_glyphs{ };

		// the labels that show, from frame to frame.
		std::array< state_t, ScreenLines::label_capacity > m_states{ };
		double                                             m_last{ };  // ui_clock( ) at the last draw

		std::unique_ptr< shape_vertex_t[] > m_vertices;  // 3 per triangle, max_triangles
	};

	// the order labels get their place in: the focused one first, then the
	// nearer ones. order receives count indices into labels.
	void label_order( const screen_label_t* labels, std::size_t count, std::size_t* order ) noexcept;
}
