#include "world_draw.h"

#include "text.h"
#include "vector_maths.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace p2sr {
	namespace {
		// the look (docs/style.md, World overlay). sizes are in dp, the UI's units: a 900 pixel high window has one
		// pixel per dp.
		constexpr float       edge_weight{ 1.5f };     // a zone's edges and lines
		constexpr float       focus_weight{ 2.25f };   // the focused zone's edges
		constexpr float       edge_alpha{ 0.9f };      // a zone's edges, of its colour
		constexpr float       front_alpha{ 0.16f };    // its faces toward the camera
		constexpr float       back_alpha{ 0.07f };     // and away from it
		constexpr float       front_lighten{ 0.25f };  // faces toward the camera, toward white
		constexpr float       focus_fill{ 1.6f };      // the focused zone's faces, times as opaque
		constexpr std::size_t dot_points{ 16 };        // a handle's outline

		// a ribbon is gone this far in front of the camera, in units, and whole from there: one that runs through the
		// player's eyes would cover the screen.
		constexpr float ribbon_gone{ 24.0f };
		constexpr float ribbon_whole{ 72.0f };

		// how shapes fade with distance: a zone goes down to half its strength at 5000 units, a label is gone there (a
		// chamber is a few thousand across).
		float box_fade( float depth ) noexcept {
			return 1.0f - 0.5f * overlay::smooth( 2500.0f, 5000.0f, depth );
		}

		float label_fade( float depth ) noexcept {
			return 1.0f - overlay::smooth( 2500.0f, 5000.0f, depth );
		}

		double clock_seconds( ) noexcept {
			return std::chrono::duration< double >( std::chrono::steady_clock::now( ).time_since_epoch( ) ).count( );
		}

		shape_vertex_t flat_vertex( float x, float y, float depth, std::uint32_t colour ) noexcept {
			return { x, y, depth, colour, 0.0f, 0.0f };
		}

		// a ribbon's colour at a distance in front of the camera.
		std::uint32_t near_colour( std::uint32_t colour, float distance ) noexcept {
			const float strength = ( distance - ribbon_gone ) / ( ribbon_whole - ribbon_gone );
			return scale_alpha( colour, std::clamp( strength, 0.0f, 1.0f ) );
		}

		// how far a world point is in front of the camera: the view matrix's last row times the point.
		float in_front( const view_matrix_t& view, const vector_t& at ) noexcept {
			const float( &row )[ 4 ] = view.m[ 3 ];
			return row[ 0 ] * at.m_x + row[ 1 ] * at.m_y + row[ 2 ] * at.m_z + row[ 3 ];
		}
	}

	// -- adding shapes --

	void WorldDraw::drop_cleared( draw_layer_t layer ) noexcept {
		std::size_t kept = 0;

		for( std::size_t index = 0; index < m_count; ++index ) {
			const shape_t& shape = m_shapes[ index ];
			if( !shape.m_cleared || shape.m_layer != layer )
				m_shapes[ kept++ ] = shape;
		}

		m_count = kept;
	}

	void WorldDraw::replace_cleared( shape_t& shape ) noexcept {
		// the n-th shape drawn with this key takes the place of the n-th cleared one.
		std::size_t place = 0;

		for( std::size_t index = 0; index < m_count; ++index ) {
			const shape_t& other = m_shapes[ index ];
			if( !other.m_cleared && other.same_as( shape ) )
				++place;
		}

		std::size_t found = 0;

		for( ; found < m_count; ++found ) {
			const shape_t& other = m_shapes[ found ];
			if( other.m_cleared && other.same_as( shape ) && place-- == 0 )
				break;
		}

		if( found == m_count )
			return;

		const shape_t& old = m_shapes[ found ];
		shape.m_shown      = old.m_shown;

		// a new colour tweens from the one on the screen now; the same colour goes on with its tween.
		if( shape.m_colour != old.m_colour || shape.m_colour_b != old.m_colour_b ) {
			const float progress = overlay::ease_out( old.m_tween );
			shape.m_from         = mix_colour( old.m_from, old.m_colour, progress );
			shape.m_from_b       = mix_colour( old.m_from_b, old.m_colour_b, progress );
			shape.m_tween        = 0.0f;
		}
		else {
			shape.m_from   = old.m_from;
			shape.m_from_b = old.m_from_b;
			shape.m_tween  = old.m_tween;
		}

		// the old one leaves the list.
		for( std::size_t after = found + 1; after < m_count; ++after )
			m_shapes[ after - 1 ] = m_shapes[ after ];

		--m_count;
	}

	WorldDraw::shape_t* WorldDraw::add( shape_kind_t kind, draw_layer_t layer, std::uint32_t key, std::uint32_t colour,
	                                    std::uint32_t colour_b, std::uint8_t slot ) noexcept {
		// a full list first lets go of the layer's cleared shapes.
		if( m_count >= max_shapes )
			drop_cleared( layer );

		if( m_count >= max_shapes )
			return nullptr;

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

		// a new keyed shape in a layer that shows fades in; anything else shows with its layer.
		const bool fades_in = key != 0 && m_layer_shown[ static_cast< std::size_t >( layer ) ] > 0.0f;
		shape.m_shown       = fades_in ? 0.0f : 1.0f;

		if( key != 0 )
			replace_cleared( shape );

		m_shapes[ m_count ] = shape;
		return &m_shapes[ m_count++ ];
	}

	bool WorldDraw::add_box( draw_layer_t layer, const world_box_t& box, std::uint32_t colour, std::uint32_t key,
	                         bool focus ) noexcept {
		shape_t* shape = add( shape_kind_t::box, layer, key, colour, 0 );
		if( !shape )
			return false;

		shape->m_a     = box.m_centre;
		shape->m_b     = box.m_size;
		shape->m_yaw   = box.m_yaw;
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

	bool WorldDraw::add_screen_rect( draw_layer_t layer, const screen_rect_t& rect, std::uint32_t colour,
	                                 std::uint32_t key, std::uint8_t slot ) noexcept {
		if( !( rect.m_width > 0.0f ) || !( rect.m_height > 0.0f ) )
			return false;

		shape_t* shape = add( shape_kind_t::screen_rect, layer, key, colour, colour, slot );
		if( !shape )
			return false;

		shape->m_a = { rect.m_x, rect.m_y, 0.0f };
		shape->m_b = { rect.m_width, rect.m_height, 0.0f };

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
	                            float to_width, std::uint32_t from_colour, std::uint32_t to_colour,
	                            std::uint8_t slot ) noexcept {
		shape_t* shape = add( shape_kind_t::ribbon, layer, 0, from_colour, to_colour, slot );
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

	// -- fading --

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

		// a panel on the left: dimmed up to its edge, less and less from there on.
		if( m_shade_amount[ 0 ] > 0.0f ) {
			const float edge = m_shade_width[ 0 ] * dp;
			kept -= ( 1.0f - label_shade_alpha ) * overlay::ease_out( m_shade_amount[ 0 ] ) *
			        ( 1.0f - overlay::smooth( edge, edge + ramp * dp, x ) );
		}

		// and one on the right.
		if( m_shade_amount[ 1 ] > 0.0f ) {
			const float edge = width - m_shade_width[ 1 ] * dp;
			kept -= ( 1.0f - label_shade_alpha ) * overlay::ease_out( m_shade_amount[ 1 ] ) *
			        overlay::smooth( edge - ramp * dp, edge, x );
		}

		return std::max( kept, label_shade_alpha );
	}

	void WorldDraw::advance_label_shade( float step ) noexcept {
		for( std::size_t side = 0; side < 2; ++side ) {
			// the side set dims in, the other fades out.
			const bool on          = m_shade_side == ( side == 0 ? shade_side_t::left : shade_side_t::right );
			m_shade_amount[ side ] = std::clamp( m_shade_amount[ side ] + ( on ? step : -step ), 0.0f, 1.0f );
			if( !on )
				continue;

			// its width eases to the one set.
			const float gap = m_shade_target - m_shade_width[ side ];
			if( std::fabs( gap ) < 0.5f || step >= 1.0f )
				m_shade_width[ side ] = m_shade_target;
			else
				m_shade_width[ side ] = m_shade_width[ side ] + gap * step;
		}
	}

	float WorldDraw::fade_step( double now ) noexcept {
		// after a pause (or at the first frame) one frame's worth, so nothing jumps.
		double elapsed = m_last_frame < 0.0 ? 0.0 : now - m_last_frame;
		if( elapsed < 0.0 || elapsed > 0.25 )
			elapsed = 1.0 / 60.0;

		m_last_frame = now;
		return static_cast< float >( elapsed ) / overlay::fade_seconds;
	}

	void WorldDraw::advance( float step ) noexcept {
		advance_label_shade( step );

		// a layer with anything drawn in it fades in, the others out.
		constexpr std::size_t layers = static_cast< std::size_t >( draw_layer_t::count );
		bool                  live[ layers ]{ };

		for( std::size_t index = 0; index < m_count; ++index )
			live[ static_cast< std::size_t >( m_shapes[ index ].m_layer ) ] |= !m_shapes[ index ].m_cleared;

		for( std::size_t layer = 0; layer < layers; ++layer )
			m_layer_shown[ layer ] = std::clamp( m_layer_shown[ layer ] + ( live[ layer ] ? step : -step ), 0.0f,
			                                     1.0f );

		// a cleared shape in a layer that draws again is replaced: a keyed one fades out on its own, the others go now.
		// a layer with nothing drawn again keeps its shapes until it has faded out.
		std::size_t kept = 0;

		for( std::size_t index = 0; index < m_count; ++index ) {
			shape_t&          shape = m_shapes[ index ];
			const std::size_t layer = static_cast< std::size_t >( shape.m_layer );
			bool              keep  = true;

			if( !shape.m_cleared ) {
				shape.m_shown = std::min( shape.m_shown + step, 1.0f );
				shape.m_tween = std::min( shape.m_tween + step, 1.0f );
			}
			else if( live[ layer ] ) {
				shape.m_shown -= step;
				keep = shape.m_key != 0 && shape.m_shown > 0.0f;
			}
			else
				keep = m_layer_shown[ layer ] > 0.0f;

			if( keep )
				m_shapes[ kept++ ] = shape;
		}

		m_count = kept;
	}

	// -- drawing one view --

	void WorldDraw::frame( screen_frame_t& out, const view_matrix_t& view, float width, float height ) noexcept {
		frame( out, view, width, height, clock_seconds( ) );
	}

	void WorldDraw::frame( screen_frame_t& out, const view_matrix_t& view, float width, float height,
	                       double now ) noexcept {
		project( out, view, { { 0.0f, 0.0f, width, height }, 0, width, height }, now );
	}

	void WorldDraw::frame_view( screen_frame_t& out, const view_matrix_t& view, const screen_view_t& area,
	                            std::uint8_t index, float screen_width, float screen_height ) noexcept {
		frame_view( out, view, area, index, screen_width, screen_height, clock_seconds( ) );
	}

	void WorldDraw::frame_view( screen_frame_t& out, const view_matrix_t& view, const screen_view_t& area,
	                            std::uint8_t index, float screen_width, float screen_height, double now ) noexcept {
		const auto tag = static_cast< std::uint8_t >( index + 1 );
		project( out, view, { area, tag, screen_width, screen_height }, now );
	}

	// one view being drawn: where it is on the screen, what its matrix says about depth, and where its triangles and
	// labels go. shapes are projected into the view's rect from its corner; move_to_area( ) moves them there.
	struct WorldDraw::projection_t {
		projection_t( screen_frame_t& out, const view_matrix_t& view, const view_place_t& place ) noexcept
		    : m_view{ view }, m_area{ place.m_area }, m_tag{ place.m_tag }, m_screen_width{ place.m_screen_width },
		      m_dp{ place.m_screen_height > 0.0f ? place.m_screen_height / 900.0f : 1.0f },
		      m_scale{ pixel_scale( view, m_area.m_width, m_area.m_height ) }, m_map{ depth_mapping( view ) },
		      m_near{ std::fmax( near_depth( m_map ), 1.0f ) }, m_has_camera{ camera_position( view, m_camera ) },
		      m_weight{ std::fmax( edge_weight * m_dp, 1.25f ) },
		      m_sink{ out.m_vertices.data( ), 0, screen_frame_t::triangle_capacity }, m_labels{ out.m_labels.data( ) } {
		}

		// the depth buffer's value for something w in front of the camera.
		float depth( float w ) const noexcept {
			return scene_depth( m_map, w, m_near );
		}

		shape_vertex_t vertex( const screen_point_t& point, std::uint32_t colour ) const noexcept {
			return flat_vertex( point.m_x, point.m_y, depth( point.m_w ), colour );
		}

		// a world point on the screen; false when it isn't in front of the near plane.
		bool point( const vector_t& at, screen_point_t& on_screen ) const noexcept {
			return world_to_screen( m_view, at, m_area.m_width, m_area.m_height, on_screen ) &&
			       !( on_screen.m_w < m_near );
		}

		// a world ball on the screen; false when it isn't wholly in front.
		bool circle( const vector_t& centre, float radius, screen_circle_t& on_screen ) const noexcept;

		// a ribbon's part in front of the camera; false when there is none.
		bool ribbon_part( const shape_t& shape, ribbon_part_t& part ) const noexcept;

		// one shape in its colours now, at alpha.
		void add_line( const vector_t& from, const vector_t& to, float line_weight, std::uint32_t colour ) noexcept;
		void add_label( const WorldDraw& owner, const shape_t& shape, std::uint32_t colour, float alpha ) noexcept;
		void add_box( const shape_t& shape, std::uint32_t colour, float alpha ) noexcept;
		void add_faces( const world_box_t& box, std::uint32_t front, std::uint32_t back ) noexcept;
		void add_dot( const shape_t& shape, std::uint32_t fill, std::uint32_t rim ) noexcept;
		void add_capsule( const shape_t& shape, std::uint32_t fill, std::uint32_t rim ) noexcept;
		void add_screen_rect( const shape_t& shape, std::uint32_t colour, float alpha ) noexcept;
		void add_ribbon( const shape_t& shape, const shape_t* before, const shape_t* after, std::uint32_t start,
		                 std::uint32_t end ) noexcept;

		// moves everything from the screen's corner to the view's.
		void move_to_area( ) noexcept;

		const view_matrix_t&     m_view;
		const screen_view_t&     m_area;
		std::uint8_t             m_tag;
		float                    m_screen_width;
		float                    m_dp;
		float                    m_scale;
		depth_map_t              m_map;
		float                    m_near;
		vector_t                 m_camera{ };
		bool                     m_has_camera;
		float                    m_weight;
		overlay::triangle_sink_t m_sink;
		screen_label_t*          m_labels;
		std::size_t              m_label_count{ };
	};

	bool WorldDraw::projection_t::circle( const vector_t& centre, float radius,
	                                      screen_circle_t& on_screen ) const noexcept {
		screen_point_t middle{ };
		if( !point( centre, middle ) || middle.m_w < radius )
			return false;

		on_screen.m_x      = middle.m_x;
		on_screen.m_y      = middle.m_y;
		on_screen.m_radius = radius * m_scale / middle.m_w;
		on_screen.m_depth  = depth( middle.m_w - radius );

		return true;
	}

	void WorldDraw::projection_t::add_line( const vector_t& from, const vector_t& to, float line_weight,
	                                        std::uint32_t colour ) noexcept {
		screen_point_t a{ };
		screen_point_t b{ };
		if( !segment_to_screen( m_view, from, to, m_area.m_width, m_area.m_height, m_near, a, b ) )
			return;

		const overlay::line_depth_t ends{ depth( a.m_w ), depth( b.m_w ) };
		overlay::add_line( m_sink, { a.m_x, a.m_y, b.m_x, b.m_y, line_weight, colour, &ends } );
	}

	void WorldDraw::projection_t::add_label( const WorldDraw& owner, const shape_t& shape, std::uint32_t colour,
	                                         float alpha ) noexcept {
		screen_point_t at{ };
		if( !point( shape.m_a, at ) || m_label_count >= screen_frame_t::view_label_capacity )
			return;

		// weaker with distance and under a panel.
		const float shade   = owner.label_shade( m_area.m_x + at.m_x, m_screen_width, m_dp );
		const float opacity = alpha * label_fade( at.m_w ) * shade;
		if( opacity <= 0.004f )
			return;

		// each layer's labels are keyed apart, and so are the two split-screen views'.
		const std::uint32_t own_key = shape.m_key ? shape.m_key : text_key( shape.m_text );
		const std::uint32_t key     = ( own_key ^ static_cast< std::uint32_t >( shape.m_layer ) ) + m_tag * 0x9E3779B9u;

		screen_label_t& label = m_labels[ m_label_count++ ];
		label                 = { };
		label.m_x             = at.m_x;
		label.m_y             = at.m_y;
		label.m_depth         = at.m_w;
		label.m_opacity       = opacity;
		label.m_colour        = colour;
		label.m_key           = key;
		label.m_focus         = shape.m_focus;
		label.m_view          = m_tag;
		label.m_area          = m_area;
		copy_text( label.m_text, shape.m_text );
	}

	void WorldDraw::projection_t::add_box( const shape_t& shape, std::uint32_t colour, float alpha ) noexcept {
		const world_box_t box{ shape.m_a, shape.m_b, shape.m_yaw };

		// weaker with distance; whole when its centre is behind the camera.
		screen_point_t centre{ };
		const bool     ahead = world_to_screen( m_view, box.m_centre, m_area.m_width, m_area.m_height, centre );
		const float    fade  = alpha * ( ahead ? box_fade( centre.m_w ) : 1.0f );

		// faces toward the camera are a little lighter as well as more opaque, as a lit volume.
		const float         filled  = shape.m_focus ? focus_fill : 1.0f;
		const std::uint32_t lighter = mix_colour( colour, colour | 0x00FFFFFFu, front_lighten );
		const std::uint32_t front   = scale_alpha( lighter, front_alpha * filled * fade );
		const std::uint32_t back    = scale_alpha( colour, back_alpha * filled * fade );
		add_faces( box, front, back );

		// the edges over them.
		vector_t edges[ 12 ][ 2 ];
		box_edges( box, edges );

		const float         edge_width  = shape.m_focus ? std::fmax( focus_weight * m_dp, 2.0f ) : m_weight;
		const std::uint32_t edge_colour = scale_alpha( colour, ( shape.m_focus ? 1.0f : edge_alpha ) * fade );

		for( const auto& edge : edges )
			add_line( edge[ 0 ], edge[ 1 ], edge_width, edge_colour );
	}

	void WorldDraw::projection_t::add_faces( const world_box_t& box, std::uint32_t front,
	                                         std::uint32_t back ) noexcept {
		vector_t faces[ 6 ][ 4 ];
		vector_t normals[ 6 ];
		box_faces( box, faces, normals );

		for( int face = 0; face < 6; ++face ) {
			// does it face the camera?
			const vector_t& corner = faces[ face ][ 0 ];
			const vector_t& normal = normals[ face ];
			const float     facing = normal.m_x * ( m_camera.m_x - corner.m_x ) +
			                     normal.m_y * ( m_camera.m_y - corner.m_y ) +
			                     normal.m_z * ( m_camera.m_z - corner.m_z );
			const std::uint32_t fill = m_has_camera && facing > 0.0f ? front : back;

			// the part of it in front of the near plane, as a fan of triangles.
			screen_point_t    points[ max_polygon + 1 ];
			const std::size_t count = polygon_to_screen( m_view, faces[ face ], 4, m_area.m_width, m_area.m_height,
			                                             m_near, points );

			for( std::size_t point = 1; point + 1 < count && m_sink.room( 1 ); ++point )
				m_sink.add( vertex( points[ 0 ], fill ), vertex( points[ point ], fill ),
				            vertex( points[ point + 1 ], fill ) );
		}
	}

	void WorldDraw::projection_t::add_dot( const shape_t& shape, std::uint32_t fill, std::uint32_t rim ) noexcept {
		screen_point_t at{ };
		if( !point( shape.m_a, at ) )
			return;

		overlay::edge_point_t outline[ dot_points ];
		const float           radius    = std::fmax( shape.m_size_a * m_dp, 2.5f );
		const float           rim_width = std::fmax( 1.5f * m_dp, 1.0f );
		overlay::circle_outline( at.m_x, at.m_y, radius, outline, dot_points );
		overlay::add_shape( m_sink, outline, dot_points, { fill, rim, rim_width, depth( at.m_w ) } );
	}

	void WorldDraw::projection_t::add_capsule( const shape_t& shape, std::uint32_t fill, std::uint32_t rim ) noexcept {
		screen_circle_t a{ };
		screen_circle_t b{ };
		if( circle( shape.m_a, shape.m_size_a, a ) && circle( shape.m_b, shape.m_size_a, b ) )
			add_capsule_triangles( m_sink, a, b, fill, rim );
	}

	void WorldDraw::projection_t::add_screen_rect( const shape_t& shape, std::uint32_t colour, float alpha ) noexcept {
		// measured from the centre the game uses.
		const float left = std::floor( m_area.m_width * 0.5f ) + shape.m_a.m_x;
		const float top  = std::floor( m_area.m_height * 0.5f ) + shape.m_a.m_y;

		// up to nine pieces, each on whole pixels: a side between two pixels makes pieces of the pixels it covers in
		// part. a rect on whole pixels is one piece.
		cover_span_t      columns[ 3 ];
		cover_span_t      rows[ 3 ];
		const std::size_t column_count = cover_spans( left, left + shape.m_b.m_x, columns );
		const std::size_t row_count    = cover_spans( top, top + shape.m_b.m_y, rows );
		if( !m_sink.room( column_count * row_count * 2 ) )
			return;

		for( std::size_t row = 0; row < row_count; ++row ) {
			for( std::size_t column = 0; column < column_count; ++column ) {
				// each piece takes as much of the colour as the rect covers of it.
				const cover_span_t& across = columns[ column ];
				const cover_span_t& down   = rows[ row ];
				const std::uint32_t fill   = scale_alpha( colour, alpha * across.m_cover * down.m_cover );

				// two triangles at depth 0, the near plane: nothing in the scene is in front of them.
				const shape_vertex_t top_left     = flat_vertex( across.m_from, down.m_from, 0.0f, fill );
				const shape_vertex_t top_right    = flat_vertex( across.m_to, down.m_from, 0.0f, fill );
				const shape_vertex_t bottom_right = flat_vertex( across.m_to, down.m_to, 0.0f, fill );
				const shape_vertex_t bottom_left  = flat_vertex( across.m_from, down.m_to, 0.0f, fill );
				m_sink.add( top_left, top_right, bottom_right );
				m_sink.add( top_left, bottom_right, bottom_left );
			}
		}
	}

	bool WorldDraw::projection_t::ribbon_part( const shape_t& shape, ribbon_part_t& part ) const noexcept {
		const float from_half = shape.m_size_a * 0.5f;
		const float to_half   = shape.m_size_b * 0.5f;

		// its ends' depths, and how near the camera one may be: a little more than circle( ) needs.
		const float from    = in_front( m_view, shape.m_a );
		const float to      = in_front( m_view, shape.m_b );
		const float nearest = std::fmax( std::fmax( m_near, ribbon_gone ), std::fmax( from_half, to_half ) ) * 1.01f;
		if( from < nearest && to < nearest )
			return false;

		// an end that is nearer moves along it to there.
		const float cut = from == to ? 0.0f : ( nearest - from ) / ( to - from );
		part.m_first    = from < nearest ? cut : 0.0f;
		part.m_last     = to < nearest ? cut : 1.0f;

		const vector_t first = between( shape.m_a, shape.m_b, part.m_first );
		const vector_t last  = between( shape.m_a, shape.m_b, part.m_last );
		if( !circle( first, from_half + ( to_half - from_half ) * part.m_first, part.m_from ) ||
		    !circle( last, from_half + ( to_half - from_half ) * part.m_last, part.m_to ) )
			return false;

		return find_way( part );
	}

	void WorldDraw::projection_t::add_ribbon( const shape_t& shape, const shape_t* before, const shape_t* after,
	                                          std::uint32_t start, std::uint32_t end ) noexcept {
		ribbon_part_t part{ };
		if( !ribbon_part( shape, part ) )
			return;

		// the ribbons it joins.
		ribbon_part_t previous{ };
		ribbon_part_t next{ };
		const bool    joins_previous = before && ribbon_part( *before, previous );
		const bool    joins_next     = after && ribbon_part( *after, next );

		const ribbon_part_t* joins_from = joins_previous ? &previous : nullptr;
		const ribbon_part_t* joins_to   = joins_next ? &next : nullptr;

		// its colours at its shown part's ends.
		const float         from_depth = in_front( m_view, shape.m_a );
		const float         to_depth   = in_front( m_view, shape.m_b );
		const std::uint32_t from       = near_colour( mix_colour( start, end, part.m_first ),
		                                              from_depth + ( to_depth - from_depth ) * part.m_first );
		const std::uint32_t to         = near_colour( mix_colour( start, end, part.m_last ),
		                                              from_depth + ( to_depth - from_depth ) * part.m_last );

		// where along it it gets whole, if it does.
		const float     whole = from_depth == to_depth ? 0.0f : ( ribbon_whole - from_depth ) / ( to_depth - from_depth );
		screen_circle_t middle{ };
		const float     half = ( shape.m_size_a + ( shape.m_size_b - shape.m_size_a ) * whole ) * 0.5f;
		if( whole <= part.m_first || whole >= part.m_last ||
		    !circle( between( shape.m_a, shape.m_b, whole ), half, middle ) ) {
			add_ribbon_triangles( m_sink, part, joins_from, joins_to, from, to );
			return;
		}

		// in two there, so that only the near one is weaker.
		const std::uint32_t whole_colour = mix_colour( start, end, whole );
		ribbon_part_t       rest         = part;
		part.m_to                        = middle;
		rest.m_from                      = middle;
		add_ribbon_triangles( m_sink, part, joins_from, nullptr, from, whole_colour );
		add_ribbon_triangles( m_sink, rest, nullptr, joins_to, whole_colour, to );
	}

	void WorldDraw::projection_t::move_to_area( ) noexcept {
		if( m_area.m_x == 0.0f && m_area.m_y == 0.0f )
			return;

		// the triangles, then the labels.
		for( std::size_t corner = 0; corner < m_sink.m_count * 3; ++corner ) {
			m_sink.m_vertices[ corner ].m_x += m_area.m_x;
			m_sink.m_vertices[ corner ].m_y += m_area.m_y;
		}

		for( std::size_t label = 0; label < m_label_count; ++label ) {
			m_labels[ label ].m_x += m_area.m_x;
			m_labels[ label ].m_y += m_area.m_y;
		}
	}

	void WorldDraw::project( screen_frame_t& out, const view_matrix_t& view, const view_place_t& place,
	                         double now ) noexcept {
		out.m_triangles   = 0;
		out.m_label_count = 0;
		out.m_area        = place.m_area;
		out.m_view        = place.m_tag;

		if( !busy( ) )
			return;

		// the fades move with the clock.
		advance( fade_step( now ) );

		// every shape, in the order added.
		projection_t to{ out, view, place };

		for( std::size_t index = 0; index < m_count; ++index )
			draw( to, index );

		to.move_to_area( );

		out.m_triangles   = to.m_sink.m_count;
		out.m_label_count = to.m_label_count;
		m_showing         = to.m_sink.m_count != 0 || to.m_label_count != 0;
	}

	bool WorldDraw::joined( std::size_t index ) const noexcept {
		if( index + 1 >= m_count )
			return false;

		// both ribbons, of the same layer?
		const shape_t& shape = m_shapes[ index ];
		const shape_t& after = m_shapes[ index + 1 ];
		if( shape.m_kind != shape_kind_t::ribbon || !after.same_as( shape ) )
			return false;

		return apart( shape.m_b, after.m_a ) < 0.01f;
	}

	void WorldDraw::draw( projection_t& to, std::size_t index ) const noexcept {
		// one kept to a slot shows in that slot's view only.
		const shape_t& shape = m_shapes[ index ];
		if( shape.m_slot != every_slot && shape.m_slot != m_slot )
			return;

		// its own fade within its layer's.
		const float alpha = overlay::ease_out( shape.m_shown ) *
		                    overlay::ease_out( m_layer_shown[ static_cast< std::size_t >( shape.m_layer ) ] );
		if( alpha <= 0.002f )
			return;

		// its colours, on their way from the old ones.
		const float         progress = overlay::ease_out( shape.m_tween );
		const std::uint32_t colour   = mix_colour( shape.m_from, shape.m_colour, progress );
		const std::uint32_t colour_b = mix_colour( shape.m_from_b, shape.m_colour_b, progress );
		const std::uint32_t faded    = scale_alpha( colour, alpha );
		const std::uint32_t faded_b  = scale_alpha( colour_b, alpha );

		switch( shape.m_kind ) {
		case shape_kind_t::line:
			to.add_line( shape.m_a, shape.m_b, to.m_weight, faded );
			break;
		case shape_kind_t::label:
			to.add_label( *this, shape, colour, alpha );
			break;
		case shape_kind_t::box:
			to.add_box( shape, colour, alpha );
			break;
		case shape_kind_t::dot:
			to.add_dot( shape, faded, faded_b );
			break;
		case shape_kind_t::capsule:
			to.add_capsule( shape, faded, faded_b );
			break;
		case shape_kind_t::screen_rect:
			to.add_screen_rect( shape, colour, alpha );
			break;
		case shape_kind_t::ribbon:
			to.add_ribbon( shape, index > 0 && joined( index - 1 ) ? &m_shapes[ index - 1 ] : nullptr,
			               joined( index ) ? &m_shapes[ index + 1 ] : nullptr, faded, faded_b );
			break;
		}
	}
}
