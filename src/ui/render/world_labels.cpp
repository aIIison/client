#include "world_labels.h"

#include "overlay_shapes.h"
#include "text.h"
#include "ui_backend.h"

#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/FileInterface.h>

#include <ft2build.h>
#include FT_FREETYPE_H

#include <algorithm>
#include <cmath>
#include <new>
#include <vector>

namespace p2sr {
	namespace {
		// the theme's label face (theme.rcss, weight 600), as RmlUi opens it.
		constexpr const char* font_path{ "theme/fonts/Inter-SemiBold.ttf" };

		// the pill, in dp at the 13 dp text size (components.rcss, .tag.hud
		// made smaller for the world).
		constexpr float text_size{ 13.0f };
		constexpr float pill_height{ 26.0f };
		constexpr float pill_padding{ 10.0f };
		constexpr float pill_radius{ 7.0f };
		constexpr float dot_size{ 7.0f };
		constexpr float dot_gap{ 7.0f };
		constexpr float lift{ 6.0f };         // from the label's point up to the pill
		constexpr float spacing{ 4.0f };      // between two pills
		constexpr float anchor_size{ 2.5f };  // the point's dot under a pushed-up pill

		// the theme's colours (src/ui/theme/README.md), 0xAARRGGBB.
		constexpr std::uint32_t hud_ground{ 0xCC0C0D0Fu };     // .bg-hud
		constexpr std::uint32_t hairline{ 0x14FFFFFFu };       // a control's border
		constexpr std::uint32_t text_colour{ 0xFFECEDEFu };    // .text
		constexpr std::uint32_t strong_colour{ 0xFFFFFFFFu };  // .text-strong
		constexpr std::uint32_t accent_soft{ 0x2E5B9DFFu };    // a selected background
		constexpr std::uint32_t accent{ 0xFF5B9DFFu };         // focus
		constexpr std::uint32_t leader_colour{ 0x66ECEDEFu };

		// the atlas: a white block for flat shapes at its top left (so u and
		// v 0 sample white), then the glyphs on shelves.
		constexpr int atlas_width{ 512 };
		constexpr int white_block{ 2 };

		// a label's view, 0 for one that names none there is.
		constexpr std::uint8_t view_count{ 3 };

		std::uint8_t view_of( const screen_label_t& label ) noexcept {
			return label.m_view < view_count ? label.m_view : 0;
		}

		// the focused label first, then the nearer ones.
		bool before( const screen_label_t& a, const screen_label_t& b ) noexcept {
			if( a.m_focus != b.m_focus )
				return a.m_focus;

			return a.m_depth < b.m_depth;
		}

		// whether a pill, where it slid to, lies inside a view.
		bool inside( const overlay::label_box_t& box, const screen_view_t& area ) noexcept {
			const float top = box.m_y - box.m_shift;
			if( box.m_x < area.m_x || top < area.m_y )
				return false;

			return box.m_x + box.m_width <= area.m_x + area.m_width && top + box.m_height <= area.m_y + area.m_height;
		}

		void add_dot( overlay::triangle_sink_t& sink, float x, float y, float radius, std::uint32_t colour ) noexcept {
			overlay::edge_point_t outline[ WorldLabels::dot_points ];
			overlay::circle_outline( x, y, radius, outline, WorldLabels::dot_points );
			overlay::add_shape( sink, outline, WorldLabels::dot_points, { colour } );
		}

		// the font file's bytes, through RmlUi's file interface.
		bool read_font( std::vector< unsigned char >& bytes ) {
			Rml::FileInterface*   files = Rml::GetFileInterface( );
			const Rml::FileHandle file  = files ? files->Open( font_path ) : 0;
			if( !file )
				return false;

			bytes.resize( files->Length( file ) );
			const std::size_t read = bytes.empty( ) ? 0 : files->Read( bytes.data( ), bytes.size( ), file );
			files->Close( file );

			return !bytes.empty( ) && read == bytes.size( );
		}
	}

	void label_order( const screen_label_t* labels, std::size_t count, std::size_t* order ) noexcept {
		// an insertion sort: a few dozen labels, no allocation.
		for( std::size_t index = 0; index < count; ++index ) {
			std::size_t place = index;
			for( ; place > 0 && before( labels[ index ], labels[ order[ place - 1 ] ] ); --place )
				order[ place ] = order[ place - 1 ];

			order[ place ] = index;
		}
	}

	// -- the font --

	const WorldLabels::glyph_t* WorldLabels::glyph( std::uint32_t character ) const noexcept {
		if( character >= 32 && character < 127 )
			return &m_glyphs[ character - 32 ];

		if( character >= 160 && character < 256 )
			return &m_glyphs[ ascii_count + character - 160 ];

		return nullptr;
	}

	float WorldLabels::text_width( const char* text ) const noexcept {
		float width = 0;

		auto at = reinterpret_cast< const unsigned char* >( text );
		while( const std::uint32_t character = next_character( at ) ) {
			if( const glyph_t* found = glyph( character ) )
				width += found->m_advance;
		}

		return width;
	}

	bool WorldLabels::draw_glyphs( FT_Face face, std::vector< unsigned char >& alpha, int atlas_height ) {
		// the place of the next glyph, and how tall its shelf is so far.
		int x     = white_block + 1;
		int y     = 0;
		int shelf = white_block;

		for( std::size_t index = 0; index < glyph_count; ++index ) {
			const FT_ULong character = index < ascii_count ? 32 + index : 160 + ( index - ascii_count );
			glyph_t&       out       = m_glyphs[ index ];
			out                      = { };

			if( FT_Load_Char( face, character, FT_LOAD_RENDER ) != 0 )
				continue;

			const FT_GlyphSlot slot   = face->glyph;
			const FT_Bitmap&   bitmap = slot->bitmap;
			const int          width  = static_cast< int >( bitmap.width );
			const int          height = static_cast< int >( bitmap.rows );
			out.m_advance             = static_cast< float >( ( slot->advance.x + 32 ) >> 6 );

			// a space has no picture.
			if( width == 0 || height == 0 || bitmap.pixel_mode != FT_PIXEL_MODE_GRAY )
				continue;

			// a full shelf: the next one starts below it.
			if( x + width > atlas_width ) {
				x = 0;
				y += shelf + 1;
				shelf = 0;
			}

			if( y + height > atlas_height )
				return false;

			for( int row = 0; row < height; ++row ) {
				for( int column = 0; column < width; ++column )
					alpha[ static_cast< std::size_t >( y + row ) * atlas_width + x + column ] =
					    bitmap.buffer[ row * bitmap.pitch + column ];
			}

			// where the atlas has it, and where it goes from the pen.
			out.m_u0     = static_cast< float >( x ) / atlas_width;
			out.m_v0     = static_cast< float >( y ) / atlas_height;
			out.m_u1     = static_cast< float >( x + width ) / atlas_width;
			out.m_v1     = static_cast< float >( y + height ) / atlas_height;
			out.m_left   = static_cast< float >( slot->bitmap_left );
			out.m_top    = static_cast< float >( slot->bitmap_top );
			out.m_width  = static_cast< float >( width );
			out.m_height = static_cast< float >( height );

			x += width + 1;
			shelf = height > shelf ? height : shelf;
		}

		return true;
	}

	void WorldLabels::build( D3d9RenderInterface& render, int pixels ) {
		std::vector< unsigned char > font;
		FT_Library                   library{ };
		if( !read_font( font ) || FT_Init_FreeType( &library ) != 0 )
			return;

		FT_Face    face{ };
		const auto length = static_cast< FT_Long >( font.size( ) );
		const auto size   = static_cast< FT_F26Dot6 >( pixels ) << 6;

		if( FT_New_Memory_Face( library, font.data( ), length, 0, &face ) == 0 &&
		    FT_Set_Char_Size( face, 0, size, 0, 0 ) == 0 )
			build_atlas( render, face, pixels );

		if( face )
			FT_Done_Face( face );

		FT_Done_FreeType( library );
	}

	void WorldLabels::build_atlas( D3d9RenderInterface& render, FT_Face face, int pixels ) {
		// shelves of glyphs, a pixel apart; a big size gets a taller atlas.
		const int                    atlas_height = pixels > 20 ? 1024 : 512;
		std::vector< unsigned char > alpha( static_cast< std::size_t >( atlas_width ) * atlas_height );

		for( int y = 0; y < white_block; ++y ) {
			for( int x = 0; x < white_block; ++x )
				alpha[ static_cast< std::size_t >( y ) * atlas_width + x ] = 255;
		}

		const bool drawn = draw_glyphs( face, alpha, atlas_height );

		// the text sits in a line's middle by the font's ascent and descent,
		// as RmlUi centres a line.
		const float ascender  = static_cast< float >( face->size->metrics.ascender ) / 64.0f;
		const float descender = static_cast< float >( face->size->metrics.descender ) / 64.0f;
		m_baseline            = std::round( ( ascender + descender ) / 2.0f );

		if( !drawn )
			return;

		// white premultiplied by each texel's coverage.
		std::vector< unsigned char > rgba( alpha.size( ) * 4 );

		for( std::size_t texel = 0; texel < alpha.size( ); ++texel ) {
			for( int channel = 0; channel < 4; ++channel )
				rgba[ texel * 4 + channel ] = alpha[ texel ];
		}

		m_atlas = render.GenerateTexture( { rgba.data( ), rgba.size( ) }, { atlas_width, atlas_height } );
	}

	void WorldLabels::release( D3d9RenderInterface& render ) noexcept {
		if( m_atlas )
			render.ReleaseTexture( m_atlas );

		m_atlas  = 0;
		m_device = nullptr;
		m_pixels = 0;
	}

	bool WorldLabels::prepare( D3d9RenderInterface& render, int pixels ) {
		// a font that won't load leaves the labels out (the shapes still
		// draw), and isn't tried again at this size.
		if( render.device( ) != m_device || pixels != m_pixels ) {
			release( render );
			m_device = render.device( );
			m_pixels = pixels;
			build( render, pixels );
		}

		if( !m_atlas )
			return false;

		// made once, for the most a frame can need.
		if( !m_vertices )
			m_vertices.reset( new( std::nothrow ) shape_vertex_t[ max_triangles * 3 ] );

		return m_vertices != nullptr;
	}

	// -- a frame --

	void WorldLabels::draw( D3d9RenderInterface& render, const screen_label_t* labels, std::size_t count,
	                        std::int32_t height ) {
		// after a pause the fades go on as from one frame to the next.
		const double now     = ui_clock( );
		float        elapsed = static_cast< float >( now - m_last );
		m_last               = now;

		if( elapsed < 0.0f || elapsed > 0.25f )
			elapsed = 1.0f / 60.0f;

		if( !labels || count == 0 ) {
			m_states.fill( { } );
			return;
		}

		// 13 dp, never smaller than 11 pixels; the atlas follows the size.
		const float dp     = height > 0 ? static_cast< float >( height ) / 900.0f : 1.0f;
		const int   pixels = static_cast< int >( std::fmax( std::round( text_size * dp ), 11.0f ) );
		if( !prepare( render, pixels ) )
			return;

		// the theme's sizes in whole pixels.
		const float scale = static_cast< float >( pixels ) / text_size;
		layout_t    layout{ };
		layout.m_labels  = labels;
		layout.m_count   = count < ScreenLines::label_capacity ? count : ScreenLines::label_capacity;
		layout.m_scale   = scale;
		layout.m_pill    = std::round( pill_height * scale );
		layout.m_padding = std::round( pill_padding * scale );
		layout.m_dot     = std::round( dot_size * scale );
		layout.m_gap     = std::round( dot_gap * scale );
		layout.m_space   = std::round( spacing * scale );
		layout.m_step    = elapsed / overlay::fade_seconds;

		label_order( labels, layout.m_count, layout.m_order );
		place( layout );
		follow( layout );

		// one pass for the only view; in split screen one per view, kept to
		// its rect.
		bool views[ view_count ]{ };

		for( std::size_t index = 0; index < layout.m_count; ++index )
			views[ view_of( labels[ index ] ) ] = true;

		overlay::triangle_sink_t sink{ m_vertices.get( ), 0, max_triangles };

		for( std::uint8_t view = 0; view < view_count; ++view ) {
			if( !views[ view ] )
				continue;

			const std::size_t    first = sink.m_count;
			const screen_view_t* clip  = add_view( sink, layout, view );
			render.draw_shapes( m_vertices.get( ) + first * 3, sink.m_count - first, m_atlas, clip );
		}
	}

	void WorldLabels::place( layout_t& layout ) const noexcept {
		// where each would stand: centred over its point.
		for( std::size_t index = 0; index < layout.m_count; ++index ) {
			const screen_label_t& label = layout.label( index );
			const float           text  = text_width( label.m_text );
			const float           width = std::round( layout.m_padding + layout.m_dot + layout.m_gap + text + layout.m_padding );

			overlay::label_box_t& box = layout.m_boxes[ index ];
			box.m_x                   = std::round( label.m_x - width / 2.0f );
			box.m_y                   = std::round( label.m_y - lift * layout.m_scale - layout.m_pill );
			box.m_width               = width;
			box.m_height              = layout.m_pill;
			box.m_group               = label.m_view;
		}

		// then moved up clear of the ones before it.
		overlay::layout_labels( layout.m_boxes, layout.m_count, layout.m_space,
		                        3.0f * ( layout.m_pill + layout.m_space ) );

		// in split screen a pill stays inside its view: one that would cross
		// its edge fades out as one without room.
		for( std::size_t index = 0; index < layout.m_count; ++index ) {
			const screen_label_t& label = layout.label( index );
			if( label.m_view != 0 && !inside( layout.m_boxes[ index ], label.m_area ) )
				layout.m_boxes[ index ].m_placed = false;
		}
	}

	WorldLabels::state_t* WorldLabels::state_of( std::uint32_t key, const overlay::label_box_t& box ) noexcept {
		// it was there last frame.
		for( state_t& state : m_states ) {
			if( state.m_key == key && key != 0 && !state.m_seen )
				return &state;
		}

		// a new one starts where it belongs: the world drawing faded it in.
		for( state_t& state : m_states ) {
			if( state.m_key == 0 ) {
				state.m_key   = key;
				state.m_shown = box.m_placed ? 1.0f : 0.0f;
				state.m_shift = box.m_shift;
				state.m_seen  = false;

				return &state;
			}
		}

		return nullptr;
	}

	void WorldLabels::follow( layout_t& layout ) noexcept {
		for( state_t& state : m_states )
			state.m_seen = false;

		for( std::size_t index = 0; index < layout.m_count; ++index ) {
			const overlay::label_box_t& box   = layout.m_boxes[ index ];
			state_t* const              state = state_of( layout.label( index ).m_key, box );
			if( !state )
				continue;

			layout.m_followed[ index ] = state;
			state->m_seen              = true;
			state->m_shown             = std::clamp( state->m_shown + ( box.m_placed ? layout.m_step : -layout.m_step ), 0.0f,
			                                         1.0f );

			// one that lost its place fades where it was.
			if( box.m_placed )
				state->m_shift += ( box.m_shift - state->m_shift ) * std::fmin( 1.0f, layout.m_step * 2.0f );
		}

		// the ones that are gone free their place.
		for( state_t& state : m_states ) {
			if( !state.m_seen )
				state = { };
		}
	}

	// -- the triangles --

	const screen_view_t* WorldLabels::add_view( overlay::triangle_sink_t& sink, const layout_t& layout,
	                                            std::uint8_t view ) {
		const screen_view_t* clip = nullptr;

		// the last in order first, so the focused and nearest draw on top.
		for( std::size_t place = layout.m_count; place-- > 0; ) {
			const screen_label_t& label = layout.label( place );
			if( view_of( label ) != view )
				continue;

			if( view != 0 )
				clip = &label.m_area;

			const state_t* state   = layout.m_followed[ place ];
			const float    opacity = state ? label.m_opacity * overlay::ease_out( state->m_shown ) : 0.0f;
			if( opacity > 0.004f )
				add_label( sink, layout, place, opacity );
		}

		return clip;
	}

	void WorldLabels::add_label( overlay::triangle_sink_t& sink, const layout_t& layout, std::size_t place,
	                             float opacity ) {
		const screen_label_t&       label  = layout.label( place );
		const overlay::label_box_t& box    = layout.m_boxes[ place ];
		const float                 shift  = layout.m_followed[ place ]->m_shift;
		const float                 scale  = layout.m_scale;
		const float                 left   = box.m_x;
		const float                 top    = std::round( box.m_y - shift );
		const float                 right  = left + box.m_width;
		const float                 bottom = top + box.m_height;
		const float                 middle = top + layout.m_pill / 2.0f;
		const std::uint32_t         dot    = scale_alpha( label.m_colour, opacity );
		const std::size_t           first  = sink.m_count;

		// pushed up: a leader down to its point, and a dot on it.
		if( shift > 1.0f ) {
			overlay::add_line( sink, { label.m_x, label.m_y, label.m_x, bottom, std::fmax( scale, 1.0f ),
			                           scale_alpha( leader_colour, opacity ) } );
			add_dot( sink, label.m_x, label.m_y, anchor_size * scale, dot );
		}

		// the pill, with the focus ring or a hairline around it.
		const std::uint32_t   ground = label.m_focus ? overlay::over( accent_soft, hud_ground ) : hud_ground;
		const std::uint32_t   border = label.m_focus ? accent : overlay::over( hairline, ground );
		const float           weight = label.m_focus ? std::fmax( std::round( 1.5f * scale ), 1.0f ) : 1.0f;
		overlay::edge_point_t outline[ overlay::rounded_points ];
		overlay::rounded_outline( left, top, right, bottom, pill_radius * scale, outline );
		overlay::add_shape( sink, outline, overlay::rounded_points,
		                    { scale_alpha( ground, opacity ), scale_alpha( border, opacity ), weight } );

		add_dot( sink, left + layout.m_padding + layout.m_dot / 2.0f, middle, layout.m_dot / 2.0f, dot );

		// shapes sample the atlas's white block.
		for( std::size_t vertex = first * 3; vertex < sink.m_count * 3; ++vertex )
			m_vertices[ vertex ].m_u = m_vertices[ vertex ].m_v = 0.0f;

		add_text( sink, label.m_text, left + layout.m_padding + layout.m_dot + layout.m_gap, middle + m_baseline,
		          scale_alpha( label.m_focus ? strong_colour : text_colour, opacity ) );
	}

	void WorldLabels::add_text( overlay::triangle_sink_t& sink, const char* text, float pen, float baseline,
	                            std::uint32_t colour ) {
		auto at = reinterpret_cast< const unsigned char* >( text );
		while( const std::uint32_t character = next_character( at ) ) {
			const glyph_t* found = glyph( character );
			if( !found )
				continue;

			// a quad on whole pixels.
			if( found->m_width > 0.0f && sink.room( 2 ) ) {
				const float          left   = pen + found->m_left;
				const float          top    = baseline - found->m_top;
				const float          right  = left + found->m_width;
				const float          bottom = top + found->m_height;
				const shape_vertex_t corners[ 4 ]{
				    { left, top, 0.0f, colour, found->m_u0, found->m_v0 },
				    { right, top, 0.0f, colour, found->m_u1, found->m_v0 },
				    { right, bottom, 0.0f, colour, found->m_u1, found->m_v1 },
				    { left, bottom, 0.0f, colour, found->m_u0, found->m_v1 },
				};

				sink.add( corners[ 0 ], corners[ 1 ], corners[ 2 ] );
				sink.add( corners[ 0 ], corners[ 2 ], corners[ 3 ] );
			}

			pen += found->m_advance;
		}
	}
}
