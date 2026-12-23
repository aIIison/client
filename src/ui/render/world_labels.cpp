#include "world_labels.h"

#include "overlay_shapes.h"
#include "text.h"
#include "ui_backend.h"

#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/FileInterface.h>

#include <ft2build.h>
#include FT_FREETYPE_H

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
		const auto before = [ labels ]( std::size_t a, std::size_t b ) {
			if( labels[ a ].m_focus != labels[ b ].m_focus )
				return labels[ a ].m_focus;

			return labels[ a ].m_depth < labels[ b ].m_depth;
		};

		// an insertion sort: a few dozen labels, no allocation.
		for( std::size_t index = 0; index < count; ++index ) {
			std::size_t place = index;
			for( ; place > 0 && before( index, order[ place - 1 ] ); --place )
				order[ place ] = order[ place - 1 ];

			order[ place ] = index;
		}
	}

	const WorldLabels::glyph_t* WorldLabels::glyph( std::uint32_t character ) const noexcept {
		if( character >= 32 && character < 127 )
			return &m_glyphs[ character - 32 ];

		if( character >= 160 && character < 256 )
			return &m_glyphs[ 95 + character - 160 ];

		return nullptr;
	}

	float WorldLabels::text_width( const char* text ) const noexcept {
		float width = 0;

		for( auto                at        = reinterpret_cast< const unsigned char* >( text );
		     const std::uint32_t character = next_character( at ); ) {
			if( const glyph_t* found = glyph( character ) )
				width += found->m_advance;
		}

		return width;
	}

	bool WorldLabels::draw_glyphs( FT_Face face, std::vector< unsigned char >& alpha, int atlas_height ) {
		int x = white_block + 1, y = 0, shelf = white_block;

		for( std::size_t index = 0; index < glyph_count; ++index ) {
			const FT_ULong character = index < 95 ? 32 + index : 160 + ( index - 95 );
			glyph_t&       out       = m_glyphs[ index ];
			out                      = { };

			if( FT_Load_Char( face, character, FT_LOAD_RENDER ) != 0 )
				continue;

			const FT_GlyphSlot slot   = face->glyph;
			const FT_Bitmap&   bitmap = slot->bitmap;
			const int          width = static_cast< int >( bitmap.width ), height = static_cast< int >( bitmap.rows );
			out.m_advance = static_cast< float >( ( slot->advance.x + 32 ) >> 6 );

			if( width == 0 || height == 0 || bitmap.pixel_mode != FT_PIXEL_MODE_GRAY )
				continue;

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

		FT_Face face{ };
		bool    built = false;

		if( FT_New_Memory_Face( library, font.data( ), static_cast< FT_Long >( font.size( ) ), 0, &face ) == 0 &&
		    FT_Set_Char_Size( face, 0, static_cast< FT_F26Dot6 >( pixels ) << 6, 0, 0 ) == 0 ) {
			// shelves of glyphs, a pixel apart; a big size gets a taller atlas.
			const int                    atlas_height = pixels > 20 ? 1024 : 512;
			std::vector< unsigned char > alpha( static_cast< std::size_t >( atlas_width ) * atlas_height );

			for( int y = 0; y < white_block; ++y ) {
				for( int x = 0; x < white_block; ++x )
					alpha[ static_cast< std::size_t >( y ) * atlas_width + x ] = 255;
			}

			built = draw_glyphs( face, alpha, atlas_height );

			// the text sits in a line's middle by the font's ascent and descent,
			// as RmlUi centres a line.
			const float ascender  = static_cast< float >( face->size->metrics.ascender ) / 64.0f;
			const float descender = static_cast< float >( face->size->metrics.descender ) / 64.0f;
			m_baseline            = std::round( ( ascender + descender ) / 2.0f );

			// white premultiplied by each texel's coverage.
			if( built ) {
				std::vector< unsigned char > rgba( alpha.size( ) * 4 );

				for( std::size_t texel = 0; texel < alpha.size( ); ++texel ) {
					for( int channel = 0; channel < 4; ++channel )
						rgba[ texel * 4 + channel ] = alpha[ texel ];
				}

				m_atlas = render.GenerateTexture( { rgba.data( ), rgba.size( ) }, { atlas_width, atlas_height } );
				built   = m_atlas != 0;
			}
		}

		if( face )
			FT_Done_Face( face );

		FT_Done_FreeType( library );
	}

	void WorldLabels::release( D3d9RenderInterface& render ) noexcept {
		if( m_atlas )
			render.ReleaseTexture( m_atlas );

		m_atlas  = 0;
		m_device = nullptr;
		m_pixels = 0;
	}

	void WorldLabels::draw( D3d9RenderInterface& render, const screen_label_t* labels, std::size_t count,
	                        std::int32_t height ) {
		const double now     = ui_clock( );
		float        elapsed = static_cast< float >( now - m_last );
		elapsed              = elapsed < 0.0f || elapsed > 0.25f ? 1.0f / 60.0f : elapsed;
		m_last               = now;

		if( !labels || count == 0 ) {
			m_states.fill( { } );
			return;
		}

		// 13 dp, never smaller than 11 pixels; the atlas follows the size.
		const float dp     = height > 0 ? static_cast< float >( height ) / 900.0f : 1.0f;
		const int   pixels = static_cast< int >( std::fmax( std::round( text_size * dp ), 11.0f ) );
		if( render.device( ) != m_device || pixels != m_pixels ) {
			// a font that won't load leaves the labels out (the shapes still
			// draw), and isn't tried again at this size.
			release( render );
			m_device = render.device( );
			m_pixels = pixels;
			build( render, pixels );
		}

		if( !m_atlas )
			return;

		if( !m_vertices ) {
			m_vertices.reset( new( std::nothrow ) shape_vertex_t[ max_triangles * 3 ] );

			if( !m_vertices )
				return;
		}

		count               = count < ScreenLines::label_capacity ? count : ScreenLines::label_capacity;
		const float scale   = static_cast< float >( pixels ) / text_size;
		const float pill    = std::round( pill_height * scale );
		const float padding = std::round( pill_padding * scale );
		const float dot     = std::round( dot_size * scale );
		const float gap     = std::round( dot_gap * scale );
		const float space   = std::round( spacing * scale );
		const float step    = elapsed / overlay::fade_seconds;
		std::size_t order[ ScreenLines::label_capacity ]{ };
		label_order( labels, count, order );

		// where each would stand, then moved up clear of the ones before it.
		overlay::label_box_t boxes[ ScreenLines::label_capacity ]{ };

		for( std::size_t index = 0; index < count; ++index ) {
			const screen_label_t& label = labels[ order[ index ] ];
			const float           width = std::round( padding + dot + gap + text_width( label.m_text ) + padding );
			boxes[ index ]              = { std::round( label.m_x - width / 2.0f ),
			                                std::round( label.m_y - lift * scale - pill ),
			                                width,
			                                pill,
			                                0.0f,
			                                false,
			                                label.m_view };
		}

		overlay::layout_labels( boxes, count, space, 3.0f * ( pill + space ) );

		// in split screen a pill stays inside its view: one that would cross
		// its edge fades out as one without room.
		for( std::size_t index = 0; index < count; ++index ) {
			const screen_label_t& label = labels[ order[ index ] ];
			overlay::label_box_t& box   = boxes[ index ];

			const float top = box.m_y - box.m_shift;
			if( label.m_view != 0 && ( box.m_x < label.m_area.m_x || top < label.m_area.m_y ||
			                           box.m_x + box.m_width > label.m_area.m_x + label.m_area.m_width ||
			                           top + box.m_height > label.m_area.m_y + label.m_area.m_height ) )
				box.m_placed = false;
		}

		// each label's fade and slide from frame to frame, by its key.
		for( state_t& state : m_states )
			state.m_seen = false;

		state_t* states[ ScreenLines::label_capacity ]{ };

		for( std::size_t index = 0; index < count; ++index ) {
			const std::uint32_t key   = labels[ order[ index ] ].m_key;
			state_t*            found = nullptr;

			for( state_t& state : m_states ) {
				if( state.m_key == key && key != 0 && !state.m_seen ) {
					found = &state;
					break;
				}
			}

			// a new one starts where it belongs: the world drawing faded it in.
			for( std::size_t slot = 0; !found && slot < m_states.size( ); ++slot ) {
				if( m_states[ slot ].m_key == 0 ) {
					found  = &m_states[ slot ];
					*found = { key, boxes[ index ].m_placed ? 1.0f : 0.0f, boxes[ index ].m_shift, false };
				}
			}

			if( !found )
				continue;

			found->m_seen     = true;
			states[ index ]   = found;
			const float shown = found->m_shown + ( boxes[ index ].m_placed ? step : -step );
			found->m_shown    = shown < 0.0f ? 0.0f : ( shown > 1.0f ? 1.0f : shown );

			// one that lost its place fades where it was.
			if( boxes[ index ].m_placed )
				found->m_shift += ( boxes[ index ].m_shift - found->m_shift ) * std::fmin( 1.0f, step * 2.0f );
		}

		for( state_t& state : m_states ) {
			if( !state.m_seen )
				state = { };
		}

		// the last in order first, so the focused and nearest draw on top.
		overlay::triangle_sink_t sink{ m_vertices.get( ), 0, max_triangles };
		const auto               flat = [ & ]( std::size_t from ) {
            // shapes sample the atlas's white block.
            for( std::size_t vertex = from * 3; vertex < sink.m_count * 3; ++vertex )
                m_vertices[ vertex ].m_u = m_vertices[ vertex ].m_v = 0.0f;
		};

		// one pass for the only view; in split screen one per view, kept to
		// its rect.
		bool groups[ 3 ]{ };

		for( std::size_t index = 0; index < count; ++index )
			groups[ labels[ index ].m_view < 3 ? labels[ index ].m_view : 0 ] = true;

		for( std::uint8_t group = 0; group < 3; ++group ) {
			if( !groups[ group ] )
				continue;

			const std::size_t    group_first = sink.m_count;
			const screen_view_t* clip        = nullptr;

			for( std::size_t index = count; index-- > 0; ) {
				const screen_label_t& label = labels[ order[ index ] ];
				if( ( label.m_view < 3 ? label.m_view : 0 ) != group )
					continue;

				clip                 = group != 0 ? &label.m_area : nullptr;
				const state_t* state = states[ index ];

				const float opacity = state ? label.m_opacity * overlay::ease_out( state->m_shown ) : 0.0f;
				if( opacity <= 0.004f )
					continue;

				const overlay::label_box_t& box = boxes[ index ];
				const float left = box.m_x, top = std::round( box.m_y - state->m_shift ), right = left + box.m_width,
				            bottom      = top + box.m_height;
				const std::size_t first = sink.m_count;

				// pushed up: a leader down to its point, and a dot on it.
				if( state->m_shift > 1.0f ) {
					overlay::add_line( sink, label.m_x, label.m_y, label.m_x, bottom, std::fmax( scale, 1.0f ),
					                   scale_alpha( leader_colour, opacity ) );
					overlay::edge_point_t anchor[ dot_points ];
					overlay::circle_outline( label.m_x, label.m_y, anchor_size * scale, anchor, dot_points );
					overlay::add_shape( sink, anchor, dot_points, scale_alpha( label.m_colour, opacity ), 0, 0.0f );
				}

				const std::uint32_t   ground = label.m_focus ? overlay::over( accent_soft, hud_ground ) : hud_ground;
				const std::uint32_t   border = label.m_focus ? accent : overlay::over( hairline, ground );
				overlay::edge_point_t outline[ overlay::rounded_points ];
				overlay::rounded_outline( left, top, right, bottom, pill_radius * scale, outline );
				overlay::add_shape( sink, outline, overlay::rounded_points, scale_alpha( ground, opacity ),
				                    scale_alpha( border, opacity ),
				                    label.m_focus ? std::fmax( std::round( 1.5f * scale ), 1.0f ) : 1.0f );
				overlay::edge_point_t mark[ dot_points ];
				overlay::circle_outline( left + padding + dot / 2.0f, top + pill / 2.0f, dot / 2.0f, mark, dot_points );
				overlay::add_shape( sink, mark, dot_points, scale_alpha( label.m_colour, opacity ), 0, 0.0f );
				flat( first );

				// the text, a quad per glyph on whole pixels.
				const std::uint32_t colour   = scale_alpha( label.m_focus ? strong_colour : text_colour, opacity );
				const float         baseline = top + pill / 2.0f + m_baseline;
				float               pen      = left + padding + dot + gap;

				for( auto                at        = reinterpret_cast< const unsigned char* >( label.m_text );
				     const std::uint32_t character = next_character( at ); ) {
					const glyph_t* found = glyph( character );
					if( !found )
						continue;

					if( found->m_width > 0.0f && sink.room( 2 ) ) {
						const float          x0 = pen + found->m_left, y0 = baseline - found->m_top;
						const float          x1 = x0 + found->m_width, y1 = y0 + found->m_height;
						const shape_vertex_t corners[ 4 ]{
						    { x0, y0, 0.0f, colour, found->m_u0, found->m_v0 },
						    { x1, y0, 0.0f, colour, found->m_u1, found->m_v0 },
						    { x1, y1, 0.0f, colour, found->m_u1, found->m_v1 },
						    { x0, y1, 0.0f, colour, found->m_u0, found->m_v1 },
						};

						sink.add( corners[ 0 ], corners[ 1 ], corners[ 2 ] );
						sink.add( corners[ 0 ], corners[ 2 ], corners[ 3 ] );
					}

					pen += found->m_advance;
				}
			}

			render.draw_shapes( m_vertices.get( ) + group_first * 3, sink.m_count - group_first, m_atlas, clip );
		}
	}
}
