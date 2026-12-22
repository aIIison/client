#include "world_draw.h"

#include "text.h"

#include <chrono>
#include <cmath>

namespace p2sr {
	namespace {
		constexpr float pi{ 3.14159265f };

		// a box's corners: bit 0 of the index is +x, bit 1 +y, bit 2 +z,
		// before the turn by yaw degrees about the vertical axis.
		void box_corners( const vector_t& centre, const vector_t& size, float yaw,
		                  vector_t ( &corners )[ 8 ] ) noexcept {
			const float radians = yaw * pi / 180.0f;
			const float cosine = std::cos( radians ), sine = std::sin( radians );
			for( int index = 0; index < 8; ++index ) {
				const float x    = ( index & 1 ? 0.5f : -0.5f ) * size.m_x;
				const float y    = ( index & 2 ? 0.5f : -0.5f ) * size.m_y;
				const float z    = ( index & 4 ? 0.5f : -0.5f ) * size.m_z;
				corners[ index ] = { centre.m_x + x * cosine - y * sine, centre.m_y + x * sine + y * cosine,
				                     centre.m_z + z };
			}
		}

		// each channel (alpha too) from from toward to by progress.
		std::uint32_t mix( std::uint32_t from, std::uint32_t to, float progress ) noexcept {
			if( progress >= 1.0f || from == to )
				return to;

			std::uint32_t result = 0;
			for( int shift = 0; shift < 32; shift += 8 ) {
				const float start = static_cast< float >( ( from >> shift ) & 0xFFu ),
				            end   = static_cast< float >( ( to >> shift ) & 0xFFu );
				result |= static_cast< std::uint32_t >( start + ( end - start ) * progress + 0.5f ) << shift;
			}

			return result;
		}

		// the look (docs/style.md, World overlay). Sizes in dp, the UI's
		// units (a 900 pixel high window has one pixel per dp).
		constexpr float       edge_weight{ 1.5f };     // a zone's edges and lines
		constexpr float       focus_weight{ 2.25f };   // the focused zone's edges
		constexpr float       edge_alpha{ 0.9f };      // a zone's edges, of its colour
		constexpr float       front_alpha{ 0.16f };    // its faces toward the camera
		constexpr float       back_alpha{ 0.07f };     // and away from it
		constexpr float       front_lighten{ 0.25f };  // faces toward the camera, toward white
		constexpr float       focus_fill{ 1.6f };      // the focused zone's faces, times as opaque
		constexpr std::size_t dot_points{ 16 };        // a handle's outline

		// with distance: a zone keeps half its strength out to 5000 units,
		// a label is gone by 5000 (a chamber is a few thousand across).
		float box_fade( float depth ) noexcept {
			return 1.0f - 0.5f * overlay::smooth( 2500.0f, 5000.0f, depth );
		}

		float label_fade( float depth ) noexcept {
			return 1.0f - overlay::smooth( 2500.0f, 5000.0f, depth );
		}

		double clock_seconds( ) noexcept {
			return std::chrono::duration< double >( std::chrono::steady_clock::now( ).time_since_epoch( ) ).count( );
		}
	}

	void box_edges( const vector_t& centre, const vector_t& size, float yaw, vector_t ( &edges )[ 12 ][ 2 ] ) noexcept {
		vector_t corners[ 8 ];
		box_corners( centre, size, yaw, corners );

		// every pair of corners that differs in exactly one axis bit.
		int edge = 0;
		for( int from = 0; from < 8; ++from ) {
			for( int bit = 1; bit < 8; bit <<= 1 ) {
				if( !( from & bit ) ) {
					edges[ edge ][ 0 ]   = corners[ from ];
					edges[ edge++ ][ 1 ] = corners[ from | bit ];
				}
			}
		}
	}

	void box_faces( const vector_t& centre, const vector_t& size, float yaw, vector_t ( &faces )[ 6 ][ 4 ],
	                vector_t ( &normals )[ 6 ] ) noexcept {
		vector_t corners[ 8 ];
		box_corners( centre, size, yaw, corners );

		// -x, +x, -y, +y, -z, +z, each going round its face.
		static constexpr std::uint8_t rounds[ 6 ][ 4 ]{ { 0, 2, 6, 4 }, { 1, 5, 7, 3 }, { 0, 4, 5, 1 },
		                                                { 2, 3, 7, 6 }, { 0, 1, 3, 2 }, { 4, 6, 7, 5 } };
		const float                   radians = yaw * pi / 180.0f;
		const float                   cosine = std::cos( radians ), sine = std::sin( radians );
		const vector_t axes[ 3 ]{ { cosine, sine, 0.0f }, { -sine, cosine, 0.0f }, { 0.0f, 0.0f, 1.0f } };
		for( int face = 0; face < 6; ++face ) {
			for( int corner = 0; corner < 4; ++corner )
				faces[ face ][ corner ] = corners[ rounds[ face ][ corner ] ];
			const vector_t& axis = axes[ face / 2 ];
			const float     sign = face % 2 ? 1.0f : -1.0f;
			normals[ face ]      = { axis.m_x * sign, axis.m_y * sign, axis.m_z * sign };
		}
	}

	float scene_depth( const depth_map_t& map, float depth, float near ) noexcept {
		// the buffer keeps a + b / w (world_view.h).
		const float nearer = std::fmax( depth - ( 1.0f + depth * 0.002f ), near > 0.0f ? near : 1.0f );
		const float value  = map.m_a + map.m_b / nearer;
		return value < 0.0f ? 0.0f : ( value > 1.0f ? 1.0f : value );
	}

	std::uint32_t text_key( const char* text ) noexcept {
		// FNV-1a; never 0, which means no key.
		std::uint32_t hash = 2166136261u;
		for( ; text && *text; ++text )
			hash = ( hash ^ static_cast< std::uint8_t >( *text ) ) * 16777619u;

		return hash ? hash : 1;
	}

	WorldDraw::shape_t* WorldDraw::add( shape_kind_t kind, draw_layer_t layer, std::uint32_t key, std::uint32_t colour,
	                                    std::uint32_t colour_b, std::uint8_t slot ) noexcept {
		// a full list first lets go of the layer's cleared shapes, fading
		// or not.
		if( m_count >= max_shapes ) {
			std::size_t kept = 0;
			for( std::size_t index = 0; index < m_count; ++index ) {
				const shape_t& shape = m_shapes[ index ];
				if( !shape.m_cleared || shape.m_layer != layer )
					m_shapes[ kept++ ] = shape;
			}
			m_count = kept;
			if( m_count >= max_shapes )
				return nullptr;
		}

		shape_t shape{ };
		shape.m_kind     = kind;
		shape.m_layer    = layer;
		shape.m_key      = key;
		shape.m_slot     = slot;
		shape.m_colour   = colour;
		shape.m_colour_b = colour_b;
		shape.m_from     = colour;
		shape.m_from_b   = colour_b;
		shape.m_tween    = 1.0f;
		// a new keyed shape in a layer that shows fades in; anything else
		// shows with its layer.
		shape.m_shown = key != 0 && m_layer_shown[ static_cast< std::size_t >( layer ) ] > 0.0f ? 0.0f : 1.0f;

		if( key != 0 ) {
			// the n-th such shape drawn now takes the place of the n-th cleared one.
			std::size_t place = 0;
			for( std::size_t index = 0; index < m_count; ++index ) {
				const shape_t& other = m_shapes[ index ];
				place += !other.m_cleared && other.m_layer == layer && other.m_key == key && other.m_kind == kind &&
				                 other.m_slot == slot
				             ? 1
				             : 0;
			}
			for( std::size_t index = 0; index < m_count; ++index ) {
				const shape_t& old = m_shapes[ index ];
				if( !old.m_cleared || old.m_layer != layer || old.m_key != key || old.m_kind != kind ||
				    old.m_slot != slot || place-- != 0 )
					continue;

				shape.m_shown = old.m_shown;
				// a new colour tweens from the one on the screen now.
				const float progress = overlay::ease_out( old.m_tween );
				if( colour != old.m_colour || colour_b != old.m_colour_b ) {
					shape.m_from   = mix( old.m_from, old.m_colour, progress );
					shape.m_from_b = mix( old.m_from_b, old.m_colour_b, progress );
					shape.m_tween  = 0.0f;
				} else {
					shape.m_from   = old.m_from;
					shape.m_from_b = old.m_from_b;
					shape.m_tween  = old.m_tween;
				}
				for( std::size_t after = index + 1; after < m_count; ++after )
					m_shapes[ after - 1 ] = m_shapes[ after ];
				--m_count;
				break;
			}
		}

		m_shapes[ m_count ] = shape;
		return &m_shapes[ m_count++ ];
	}

	bool WorldDraw::add_box( draw_layer_t layer, const vector_t& centre, const vector_t& size, float yaw,
	                         std::uint32_t colour, std::uint32_t key, bool focus ) noexcept {
		shape_t* shape = add( shape_kind_t::box, layer, key, colour, 0 );
		if( !shape )
			return false;

		shape->m_a     = centre;
		shape->m_b     = size;
		shape->m_yaw   = yaw;
		shape->m_focus = focus;
		return true;
	}

	bool WorldDraw::add_line( draw_layer_t layer, const vector_t& from, const vector_t& to, std::uint32_t colour,
	                          std::uint32_t key ) noexcept {
		shape_t* shape = add( shape_kind_t::line, layer, key, colour, 0 );
		if( !shape )
			return false;

		shape->m_a = from;
		shape->m_b = to;
		return true;
	}

	bool WorldDraw::add_label( draw_layer_t layer, const vector_t& at, const char* text, std::uint32_t colour,
	                           std::uint32_t key, bool focus ) noexcept {
		if( !text )
			return false;

		shape_t* shape = add( shape_kind_t::label, layer, key, colour, 0 );
		if( !shape )
			return false;

		shape->m_a     = at;
		shape->m_focus = focus;
		copy_text( shape->m_text, text );
		return true;
	}

	bool WorldDraw::add_dot( draw_layer_t layer, const vector_t& at, float radius, std::uint32_t fill,
	                         std::uint32_t rim, std::uint32_t key ) noexcept {
		if( !( radius > 0.0f ) )
			return false;

		shape_t* shape = add( shape_kind_t::dot, layer, key, fill, rim );
		if( !shape )
			return false;

		shape->m_a      = at;
		shape->m_size_a = radius;
		return true;
	}

	bool WorldDraw::add_screen_rect( draw_layer_t layer, float x, float y, float width, float height,
	                                 std::uint32_t colour, std::uint32_t key, std::uint8_t slot ) noexcept {
		if( !( width > 0.0f ) || !( height > 0.0f ) )
			return false;

		shape_t* shape = add( shape_kind_t::screen_rect, layer, key, colour, colour, slot );
		if( !shape )
			return false;

		shape->m_a = { x, y, 0.0f };
		shape->m_b = { width, height, 0.0f };
		return true;
	}

	bool WorldDraw::add_capsule( draw_layer_t layer, const vector_t& a, const vector_t& b, float radius,
	                             std::uint32_t fill, std::uint32_t rim ) noexcept {
		if( !( radius > 0.0f ) )
			return false;

		shape_t* shape = add( shape_kind_t::capsule, layer, 0, fill, rim );
		if( !shape )
			return false;

		shape->m_a      = a;
		shape->m_b      = b;
		shape->m_size_a = radius;
		return true;
	}

	bool WorldDraw::add_ribbon( draw_layer_t layer, const vector_t& from, const vector_t& to, float from_width,
	                            float to_width, std::uint32_t from_colour, std::uint32_t to_colour ) noexcept {
		shape_t* shape = add( shape_kind_t::ribbon, layer, 0, from_colour, to_colour );
		if( !shape )
			return false;

		shape->m_a      = from;
		shape->m_b      = to;
		shape->m_size_a = from_width;
		shape->m_size_b = to_width;
		return true;
	}

	void WorldDraw::clear( draw_layer_t layer ) noexcept {
		for( std::size_t index = 0; index < m_count; ++index ) {
			if( m_shapes[ index ].m_layer == layer )
				m_shapes[ index ].m_cleared = true;
		}
	}

	std::size_t WorldDraw::count( ) const noexcept {
		std::size_t drawn = 0;
		for( std::size_t index = 0; index < m_count; ++index )
			drawn += m_shapes[ index ].m_cleared ? 0 : 1;

		return drawn;
	}

	void WorldDraw::set_label_shade( shade_side_t side, float width ) noexcept {
		m_shade_side   = side;
		m_shade_target = width > 0.0f ? width : 0.0f;
		// a side that starts dimming starts at its full width.
		const std::size_t index = side == shade_side_t::left ? 0 : 1;
		if( side != shade_side_t::none && m_shade_amount[ index ] <= 0.0f )
			m_shade_width[ index ] = m_shade_target;
	}

	float WorldDraw::label_shade( float x, float width, float dp ) const noexcept {
		// labels this far past the panel's edge start to dim, in dp.
		constexpr float ramp = 48.0f;
		float           kept = 1.0f;
		if( m_shade_amount[ 0 ] > 0.0f ) {
			const float edge = m_shade_width[ 0 ] * dp;
			kept -= ( 1.0f - label_shade_alpha ) * overlay::ease_out( m_shade_amount[ 0 ] ) *
			        ( 1.0f - overlay::smooth( edge, edge + ramp * dp, x ) );
		}
		if( m_shade_amount[ 1 ] > 0.0f ) {
			const float edge = width - m_shade_width[ 1 ] * dp;
			kept -= ( 1.0f - label_shade_alpha ) * overlay::ease_out( m_shade_amount[ 1 ] ) *
			        overlay::smooth( edge - ramp * dp, edge, x );
		}

		return kept < label_shade_alpha ? label_shade_alpha : kept;
	}

	void WorldDraw::advance( float step ) noexcept {
		// the label shade: the side set dims in, the other fades out, and the
		// width eases to the one set.
		for( std::size_t side = 0; side < 2; ++side ) {
			const bool  on         = m_shade_side == ( side == 0 ? shade_side_t::left : shade_side_t::right );
			const float amount     = m_shade_amount[ side ] + ( on ? step : -step );
			m_shade_amount[ side ] = amount < 0.0f ? 0.0f : ( amount > 1.0f ? 1.0f : amount );
			if( on ) {
				const float gap       = m_shade_target - m_shade_width[ side ];
				m_shade_width[ side ] = std::fabs( gap ) < 0.5f || step >= 1.0f ? m_shade_target
				                                                                : m_shade_width[ side ] + gap * step;
			}
		}

		constexpr std::size_t layers = static_cast< std::size_t >( draw_layer_t::count );
		bool                  live[ layers ]{ };
		for( std::size_t index = 0; index < m_count; ++index )
			live[ static_cast< std::size_t >( m_shapes[ index ].m_layer ) ] |= !m_shapes[ index ].m_cleared;
		for( std::size_t layer = 0; layer < layers; ++layer ) {
			const float shown      = m_layer_shown[ layer ] + ( live[ layer ] ? step : -step );
			m_layer_shown[ layer ] = shown < 0.0f ? 0.0f : ( shown > 1.0f ? 1.0f : shown );
		}

		// a cleared shape in a layer that draws again is replaced: a keyed
		// one fades out on its own, the others go now. a layer with nothing
		// drawn again keeps its shapes until it has faded out.
		std::size_t kept = 0;
		for( std::size_t index = 0; index < m_count; ++index ) {
			shape_t&          shape = m_shapes[ index ];
			const std::size_t layer = static_cast< std::size_t >( shape.m_layer );
			bool              keep  = true;
			if( !shape.m_cleared ) {
				shape.m_shown = shape.m_shown + step > 1.0f ? 1.0f : shape.m_shown + step;
				shape.m_tween = shape.m_tween + step > 1.0f ? 1.0f : shape.m_tween + step;
			} else if( live[ layer ] ) {
				shape.m_shown -= step;
				keep = shape.m_key != 0 && shape.m_shown > 0.0f;
			} else
				keep = m_layer_shown[ layer ] > 0.0f;
			if( keep )
				m_shapes[ kept++ ] = shape;
		}
		m_count = kept;
	}

	void capsule_outline( const screen_circle_t& a, const screen_circle_t& b,
	                      outline_point_t ( &points )[ outline_points ] ) noexcept {
		// the hull's furthest point in a direction is on the circle whose
		// centre and radius reach furthest that way; between the two arcs
		// the neighbouring points join along the tangent.
		constexpr float step = 2.0f * pi / static_cast< float >( outline_points );
		for( std::size_t index = 0; index < outline_points; ++index ) {
			const float            angle = step * static_cast< float >( index );
			const float            nx = std::cos( angle ), ny = std::sin( angle );
			const bool             on_b   = b.m_x * nx + b.m_y * ny + b.m_radius > a.m_x * nx + a.m_y * ny + a.m_radius;
			const screen_circle_t& circle = on_b ? b : a;
			points[ index ] = { circle.m_x + circle.m_radius * nx, circle.m_y + circle.m_radius * ny, nx, ny, on_b };
		}
	}

	void add_capsule_triangles( overlay::triangle_sink_t& sink, const screen_circle_t& a, const screen_circle_t& b,
	                            std::uint32_t fill, std::uint32_t rim ) noexcept {
		if( !sink.room( capsule_triangles ) )
			return;

		outline_point_t outline[ outline_points ];
		capsule_outline( a, b, outline );

		// the rings, as offsets from the outline in pixels (inward negative):
		// the fill's inner edge, the rim's inner and outer edge, the feather.
		// a small capsule keeps its rings inside its smaller circle.
		const float smaller           = a.m_radius < b.m_radius ? a.m_radius : b.m_radius;
		float       rim_width         = smaller * 0.12f;
		rim_width                     = rim_width < 1.0f ? 1.0f : ( rim_width > 3.0f ? 3.0f : rim_width );
		const float         inner     = rim_width + 1.5f < smaller * 0.8f ? rim_width + 1.5f : smaller * 0.8f;
		const float         rim_inner = rim_width < inner ? rim_width : inner;
		const float         offsets[ 4 ]{ -inner, -rim_inner, 0.0f, 1.0f };
		const std::uint32_t colours[ 4 ]{ fill, rim, rim, rim & 0x00FFFFFFu };
		const std::uint32_t middle = scale_alpha( fill, 0.25f );

		const auto ring = [ & ]( std::size_t point, std::size_t level ) -> shape_vertex_t {
			const outline_point_t& at     = outline[ point % outline_points ];
			const screen_circle_t& circle = at.m_on_b ? b : a;
			return { at.m_x + at.m_nx * offsets[ level ],
			         at.m_y + at.m_ny * offsets[ level ],
			         circle.m_depth,
			         colours[ level ],
			         0.0f,
			         0.0f };
		};
		const auto centre = [ & ]( std::size_t point ) -> shape_vertex_t {
			const screen_circle_t& circle = outline[ point % outline_points ].m_on_b ? b : a;
			return { circle.m_x, circle.m_y, circle.m_depth, middle, 0.0f, 0.0f };
		};

		for( std::size_t point = 0; point < outline_points; ++point ) {
			const std::size_t next = point + 1;
			// the middle: from the line between the centres to the fill's edge.
			sink.add( centre( point ), ring( point, 0 ), ring( next, 0 ) );
			if( outline[ point ].m_on_b != outline[ next % outline_points ].m_on_b )
				sink.add( centre( point ), ring( next, 0 ), centre( next ) );
			for( std::size_t level = 0; level < 3; ++level ) {
				sink.add( ring( point, level ), ring( point, level + 1 ), ring( next, level + 1 ) );
				sink.add( ring( point, level ), ring( next, level + 1 ), ring( next, level ) );
			}
		}
	}

	void WorldDraw::frame( screen_frame_t& out, const view_matrix_t& view, float width, float height ) noexcept {
		frame( out, view, width, height, clock_seconds( ) );
	}

	void WorldDraw::frame( screen_frame_t& out, const view_matrix_t& view, float width, float height,
	                       double now ) noexcept {
		project( out, view, { 0.0f, 0.0f, width, height }, 0, width, height, now );
	}

	void WorldDraw::frame_view( screen_frame_t& out, const view_matrix_t& view, const screen_view_t& area,
	                            std::uint8_t index, float screen_width, float screen_height ) noexcept {
		frame_view( out, view, area, index, screen_width, screen_height, clock_seconds( ) );
	}

	void WorldDraw::frame_view( screen_frame_t& out, const view_matrix_t& view, const screen_view_t& area,
	                            std::uint8_t index, float screen_width, float screen_height, double now ) noexcept {
		project( out, view, area, static_cast< std::uint8_t >( index + 1 ), screen_width, screen_height, now );
	}

	void WorldDraw::project( screen_frame_t& out, const view_matrix_t& view, const screen_view_t& area,
	                         std::uint8_t tag, float screen_width, float screen_height, double now ) noexcept {
		out.m_triangles   = 0;
		out.m_label_count = 0;
		out.m_area        = area;
		out.m_view        = tag;
		if( !busy( ) )
			return;

		// the fades move with the clock; after a pause (or the first frame)
		// by one frame's worth, so nothing jumps.
		double elapsed = m_last_frame < 0.0 ? 0.0 : now - m_last_frame;
		if( elapsed < 0.0 || elapsed > 0.25 )
			elapsed = 1.0 / 60.0;
		m_last_frame = now;
		advance( static_cast< float >( elapsed ) / overlay::fade_seconds );

		overlay::triangle_sink_t sink{ out.m_vertices.data( ), 0, screen_frame_t::triangle_capacity };
		screen_label_t*          labels      = out.m_labels.data( );
		std::size_t              label_count = 0;

		// projected into the view's rect from its corner, then moved there.
		const float       width = area.m_width, height = area.m_height;
		const float       dp    = screen_height > 0.0f ? screen_height / 900.0f : 1.0f;
		const float       scale = pixel_scale( view, width, height );
		const depth_map_t map   = depth_mapping( view );
		const float       near  = std::fmax( near_depth( map ), 1.0f );
		vector_t          camera{ };
		const bool        has_camera = camera_position( view, camera );
		const float       weight     = std::fmax( edge_weight * dp, 1.25f );
		const auto        depth      = [ & ]( float w ) { return scene_depth( map, w, near ); };
		const auto        vertex     = [ & ]( const screen_point_t& point, std::uint32_t colour ) -> shape_vertex_t {
            return { point.m_x, point.m_y, depth( point.m_w ), colour, 0.0f, 0.0f };
		};
		const auto line = [ & ]( const vector_t& from, const vector_t& to, float line_weight, std::uint32_t colour ) {
			screen_point_t a{ }, b{ };
			if( !segment_to_screen( view, from, to, width, height, near, a, b ) )
				return;
			const overlay::line_depth_t ends{ depth( a.m_w ), depth( b.m_w ) };
			overlay::add_line( sink, a.m_x, a.m_y, b.m_x, b.m_y, line_weight, colour, &ends );
		};
		// a world ball on the screen; false when it isn't wholly in front.
		const auto circle = [ & ]( const vector_t& centre, float radius, screen_circle_t& on_screen ) {
			float w = 0;
			if( !world_to_screen( view, centre, width, height, on_screen.m_x, on_screen.m_y, w ) || w < radius ||
			    w < near )
				return false;
			on_screen.m_radius = radius * scale / w;
			on_screen.m_depth  = depth( w - radius );
			return true;
		};

		for( std::size_t index = 0; index < m_count; ++index ) {
			const shape_t& shape = m_shapes[ index ];
			const float    alpha = overlay::ease_out( shape.m_shown ) *
			                    overlay::ease_out( m_layer_shown[ static_cast< std::size_t >( shape.m_layer ) ] );
			if( alpha <= 0.002f )
				continue;

			const float         progress = overlay::ease_out( shape.m_tween );
			const std::uint32_t colour   = mix( shape.m_from, shape.m_colour, progress );
			const std::uint32_t colour_b = mix( shape.m_from_b, shape.m_colour_b, progress );
			switch( shape.m_kind ) {
			case shape_kind_t::line:
				line( shape.m_a, shape.m_b, weight, scale_alpha( colour, alpha ) );
				break;
			case shape_kind_t::label: {
				screen_point_t at{ };
				if( !world_to_screen( view, shape.m_a, width, height, at.m_x, at.m_y, at.m_w ) || at.m_w < near ||
				    label_count >= screen_frame_t::view_label_capacity )
					break;
				const float opacity = alpha * label_fade( at.m_w ) * label_shade( area.m_x + at.m_x, screen_width, dp );
				if( opacity <= 0.004f )
					break;
				// a split-screen view's labels keyed apart from the other's.
				const std::uint32_t key = ( ( shape.m_key ? shape.m_key : text_key( shape.m_text ) ) ^
				                            static_cast< std::uint32_t >( shape.m_layer ) ) +
				                          tag * 0x9E3779B9u;
				screen_label_t& label = labels[ label_count++ ];
				label                 = { at.m_x, at.m_y, at.m_w, opacity, colour, key, shape.m_focus, { }, tag, area };
				copy_text( label.m_text, shape.m_text );
				break;
			}
			case shape_kind_t::box: {
				float       x = 0, y = 0, w = 0;
				const float fade = alpha * ( world_to_screen( view, shape.m_a, width, height, x, y, w ) ? box_fade( w )
				                                                                                        : 1.0f );
				const float filled = shape.m_focus ? focus_fill : 1.0f;
				// faces toward the camera a little lighter as well as more
				// opaque, as a lit volume.
				const std::uint32_t front = scale_alpha( mix( colour, colour | 0x00FFFFFFu, front_lighten ),
				                                         front_alpha * filled * fade );
				const std::uint32_t back  = scale_alpha( colour, back_alpha * filled * fade );
				vector_t            faces[ 6 ][ 4 ], normals[ 6 ];
				box_faces( shape.m_a, shape.m_b, shape.m_yaw, faces, normals );
				for( int face = 0; face < 6; ++face ) {
					const vector_t& corner = faces[ face ][ 0 ];
					const bool      toward = has_camera && normals[ face ].m_x * ( camera.m_x - corner.m_x ) +
					                                          normals[ face ].m_y * ( camera.m_y - corner.m_y ) +
					                                          normals[ face ].m_z * ( camera.m_z - corner.m_z ) >
					                                      0.0f;
					screen_point_t    points[ max_polygon + 1 ];
					const std::size_t count  = polygon_to_screen( view, faces[ face ], 4, width, height, near, points );
					const std::uint32_t fill = toward ? front : back;
					for( std::size_t point = 1; point + 1 < count && sink.room( 1 ); ++point )
						sink.add( vertex( points[ 0 ], fill ), vertex( points[ point ], fill ),
						          vertex( points[ point + 1 ], fill ) );
				}
				vector_t edges[ 12 ][ 2 ];
				box_edges( shape.m_a, shape.m_b, shape.m_yaw, edges );
				const float         edge_weight_px = shape.m_focus ? std::fmax( focus_weight * dp, 2.0f ) : weight;
				const std::uint32_t edge_colour = scale_alpha( colour, ( shape.m_focus ? 1.0f : edge_alpha ) * fade );
				for( const auto& edge : edges )
					line( edge[ 0 ], edge[ 1 ], edge_weight_px, edge_colour );
				break;
			}
			case shape_kind_t::dot: {
				screen_point_t at{ };
				if( !world_to_screen( view, shape.m_a, width, height, at.m_x, at.m_y, at.m_w ) || at.m_w < near )
					break;
				overlay::edge_point_t outline[ dot_points ];
				overlay::circle_outline( at.m_x, at.m_y, std::fmax( shape.m_size_a * dp, 2.5f ), outline, dot_points );
				overlay::add_shape( sink, outline, dot_points, scale_alpha( colour, alpha ),
				                    scale_alpha( colour_b, alpha ), std::fmax( 1.5f * dp, 1.0f ), depth( at.m_w ) );
				break;
			}
			case shape_kind_t::capsule: {
				screen_circle_t a{ }, b{ };
				if( circle( shape.m_a, shape.m_size_a, a ) && circle( shape.m_b, shape.m_size_a, b ) )
					add_capsule_triangles( sink, a, b, scale_alpha( colour, alpha ), scale_alpha( colour_b, alpha ) );
				break;
			}
			case shape_kind_t::screen_rect: {
				// pixels from the centre the game uses; depth 0, the near
				// plane: nothing in the scene is in front of it. one kept to a
				// slot shows in that slot's view only. A side between whole
				// pixels gives the pixels it covers in part as much of
				// its colour as it covers: up to nine pieces, each on whole
				// pixels; a rect on whole pixels is the one piece.
				if( shape.m_slot != every_slot && shape.m_slot != m_slot )
					break;
				const float left = std::floor( width * 0.5f ) + shape.m_a.m_x,
				            top  = std::floor( height * 0.5f ) + shape.m_a.m_y;
				cover_span_t      columns[ 3 ], rows[ 3 ];
				const std::size_t column_count = cover_spans( left, left + shape.m_b.m_x, columns ),
				                  row_count    = cover_spans( top, top + shape.m_b.m_y, rows );
				if( !sink.room( column_count * row_count * 2 ) )
					break;
				for( std::size_t row = 0; row < row_count; ++row ) {
					for( std::size_t column = 0; column < column_count; ++column ) {
						const std::uint32_t fill =
						    scale_alpha( colour, alpha * columns[ column ].m_cover * rows[ row ].m_cover );
						const float x0 = columns[ column ].m_from, x1 = columns[ column ].m_to, y0 = rows[ row ].m_from,
						            y1 = rows[ row ].m_to;
						const shape_vertex_t a{ x0, y0, 0.0f, fill, 0.0f, 0.0f }, b{ x1, y0, 0.0f, fill, 0.0f, 0.0f };
						const shape_vertex_t c{ x1, y1, 0.0f, fill, 0.0f, 0.0f }, d{ x0, y1, 0.0f, fill, 0.0f, 0.0f };
						sink.add( a, b, c );
						sink.add( a, c, d );
					}
				}
				break;
			}
			case shape_kind_t::ribbon: {
				// half its width either side of the middle, at least a pixel,
				// across the way it runs on the screen.
				screen_circle_t from{ }, to{ };
				if( !sink.room( 4 ) || !circle( shape.m_a, shape.m_size_a * 0.5f, from ) ||
				    !circle( shape.m_b, shape.m_size_b * 0.5f, to ) )
					break;
				const float dx = to.m_x - from.m_x, dy = to.m_y - from.m_y;
				const float length = std::sqrt( dx * dx + dy * dy );
				if( length < 0.01f )
					break;
				const float          from_half = std::fmax( from.m_radius, 1.0f );
				const float          to_half   = std::fmax( to.m_radius, 1.0f );
				const float          nx = -dy / length, ny = dx / length;
				const std::uint32_t  start = scale_alpha( colour, alpha ), end = scale_alpha( colour_b, alpha );
				const shape_vertex_t corners[ 6 ]{
				    { from.m_x + nx * from_half, from.m_y + ny * from_half, from.m_depth, start & 0x00FFFFFFu, 0.0f,
				      0.0f },
				    { from.m_x, from.m_y, from.m_depth, start, 0.0f, 0.0f },
				    { from.m_x - nx * from_half, from.m_y - ny * from_half, from.m_depth, start & 0x00FFFFFFu, 0.0f,
				      0.0f },
				    { to.m_x + nx * to_half, to.m_y + ny * to_half, to.m_depth, end & 0x00FFFFFFu, 0.0f, 0.0f },
				    { to.m_x, to.m_y, to.m_depth, end, 0.0f, 0.0f },
				    { to.m_x - nx * to_half, to.m_y - ny * to_half, to.m_depth, end & 0x00FFFFFFu, 0.0f, 0.0f },
				};
				static constexpr std::uint8_t order[ 4 ][ 3 ]{ { 0, 1, 4 }, { 0, 4, 3 }, { 1, 2, 5 }, { 1, 5, 4 } };
				for( const auto& triangle : order )
					sink.add( corners[ triangle[ 0 ] ], corners[ triangle[ 1 ] ], corners[ triangle[ 2 ] ] );
				break;
			}
			}
		}
		// a view off the screen's corner: everything moves with it.
		if( area.m_x != 0.0f || area.m_y != 0.0f ) {
			for( std::size_t corner = 0; corner < sink.m_count * 3; ++corner ) {
				out.m_vertices[ corner ].m_x += area.m_x;
				out.m_vertices[ corner ].m_y += area.m_y;
			}
			for( std::size_t label = 0; label < label_count; ++label ) {
				labels[ label ].m_x += area.m_x;
				labels[ label ].m_y += area.m_y;
			}
		}
		out.m_triangles   = sink.m_count;
		out.m_label_count = label_count;
		m_showing         = sink.m_count != 0 || label_count != 0;
	}

	std::size_t cover_spans( float from, float to, cover_span_t ( &out )[ 3 ] ) noexcept {
		if( !( to > from ) )
			return 0;
		const float first = std::floor( from ), last = std::ceil( to );
		// within one pixel: that pixel, as much as it covers.
		if( last - first <= 1.0f ) {
			out[ 0 ] = { first, last, to - from };
			return 1;
		}
		const float inner_from = std::ceil( from ), inner_to = std::floor( to );
		std::size_t count = 0;
		if( inner_from > from )
			out[ count++ ] = { first, inner_from, inner_from - from };
		if( inner_to > inner_from )
			out[ count++ ] = { inner_from, inner_to, 1.0f };
		if( to > inner_to )
			out[ count++ ] = { inner_to, last, to - inner_to };
		return count;
	}

	bool view_centre( const screen_view_t& area, float screen_width, float screen_height, std::int32_t& x,
	                  std::int32_t& y ) noexcept {
		if( area.m_x < 0.0f || area.m_y < 0.0f || area.m_width < 2.0f || area.m_height < 2.0f ||
		    area.m_x + area.m_width > screen_width || area.m_y + area.m_height > screen_height )
			return false;
		x = static_cast< std::int32_t >( area.m_x + std::floor( area.m_width * 0.5f ) -
		                                 std::floor( screen_width * 0.5f ) );
		y = static_cast< std::int32_t >( area.m_y + std::floor( area.m_height * 0.5f ) -
		                                 std::floor( screen_height * 0.5f ) );
		return true;
	}
}
