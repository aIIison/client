#include "tests.h"
#include "bridge/coop_logic.h"
#include "savestates/arena.h"
#include "world/world_draw.h"
#include "world/world_view.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>

namespace p2sr::tests {
	namespace {
		// a camera at (10, 20, 30) looking along +x with a 90 degree field of
		// view: Source's view axes (x forward, y left, z up) to the device's
		// (x right, y up), then a perspective with near 4 and far 4096.
		view_matrix_t test_view( ) {
			const float near_plane = 4.0f, far_plane = 4096.0f;
			const float a = far_plane / ( far_plane - near_plane ),
			            b = -near_plane * far_plane / ( far_plane - near_plane );

			// rows: right = -y, up = z, depth = x; translated by -camera.
			return { { { 0, -1, 0, 20 }, { 0, 0, 1, -30 }, { a, 0, 0, -10 * a + b }, { 1, 0, 0, -10 } } };
		}

		// projecting and casting back agree, the centre looks straight ahead, and behind the camera there is no screen
		// point.
		bool test_world_view( ) {
			// a point straight ahead is at the centre of the screen.
			const view_matrix_t view = test_view( );
			float               x = 0, y = 0;
			if( !world_to_screen( view, { 110, 20, 30 }, 1280, 720, x, y ) || std::fabs( x - 640 ) > 0.01f ||
			    std::fabs( y - 360 ) > 0.01f )
				return false;

			// one behind the camera has no screen point.
			if( world_to_screen( view, { -50, 20, 30 }, 1280, 720, x, y ) )
				return false;

			// cast a ray back through another point's screen place.
			const vector_t point{ 300, -40, 75 };
			if( !world_to_screen( view, point, 1280, 720, x, y ) )
				return false;

			vector_t origin{ }, direction{ };
			if( !screen_ray( view, x, y, 1280, 720, origin, direction ) )
				return false;

			// the point lies on the ray: its offset from the origin is parallel to the direction.
			const vector_t offset{ point.m_x - origin.m_x, point.m_y - origin.m_y, point.m_z - origin.m_z };
			const float    along = offset.m_x * direction.m_x + offset.m_y * direction.m_y + offset.m_z * direction.m_z;
			const vector_t miss{ offset.m_x - along * direction.m_x, offset.m_y - along * direction.m_y,
			                     offset.m_z - along * direction.m_z };
			const float    distance = std::sqrt( miss.m_x * miss.m_x + miss.m_y * miss.m_y + miss.m_z * miss.m_z );

			// and the centre's ray starts near the camera, along +x.
			vector_t      centre_origin{ }, centre_direction{ };
			const bool    centre = screen_ray( view, 640, 360, 1280, 720, centre_origin, centre_direction );
			view_matrix_t singular{ };
			view_matrix_t inverse{ };

			return along > 0 && distance < 0.05f && centre && std::fabs( centre_origin.m_x - 14 ) < 0.01f &&
			       std::fabs( centre_origin.m_y - 20 ) < 0.01f && std::fabs( centre_direction.m_x - 1 ) < 0.0001f &&
			       !invert( singular, inverse ) && !screen_ray( singular, 1, 1, 2, 2, centre_origin, centre_direction );
		}

		// the test view's near plane and the camera's place; a polygon or
		// segment through the near plane is cut there.
		bool test_world_depth( ) {
			// the near plane and the camera come out of the matrix.
			const view_matrix_t view  = test_view( );
			const depth_map_t   depth = depth_mapping( view );

			vector_t camera{ };
			if( std::fabs( near_depth( depth ) - 4.0f ) > 0.01f || !camera_position( view, camera ) ||
			    std::fabs( camera.m_x - 10 ) > 0.01f || std::fabs( camera.m_y - 20 ) > 0.01f ||
			    std::fabs( camera.m_z - 30 ) > 0.01f )
				return false;

			// in front: as it is; across the near plane: cut, every point at
			// least near deep; behind: nothing.
			screen_point_t points[ max_polygon + 1 ];
			const vector_t ahead[ 4 ]{ { 110, 0, 20 }, { 110, 40, 20 }, { 110, 40, 40 }, { 110, 0, 40 } };
			const vector_t across[ 4 ]{ { 0, 0, 20 }, { 110, 0, 20 }, { 110, 0, 40 }, { 0, 0, 40 } };
			const vector_t behind[ 4 ]{ { 0, 0, 20 }, { 5, 0, 20 }, { 5, 0, 40 }, { 0, 0, 40 } };

			const std::size_t whole = polygon_to_screen( view, ahead, 4, 1280, 720, 4.0f, points );
			if( whole != 4 || std::fabs( points[ 0 ].m_w - 100 ) > 0.01f )
				return false;

			const std::size_t cut  = polygon_to_screen( view, across, 4, 1280, 720, 4.0f, points );
			bool              deep = cut == 4;

			for( std::size_t index = 0; index < cut; ++index )
				deep = deep && points[ index ].m_w >= 4.0f - 0.001f;

			// the depth a shape is tested at: a little nearer than the
			// point, in the buffer's 0 to 1, never nearer than the near plane.
			const float true_depth = depth.m_a + depth.m_b / 100.0f;
			const float tested     = scene_depth( depth, 100.0f, 4.0f );
			if( !( tested < true_depth ) || !( tested > depth.m_a + depth.m_b / 98.0f ) ||
			    std::fabs( scene_depth( depth, 4.5f, 4.0f ) ) > 0.0001f || scene_depth( depth, 1e30f, 4.0f ) > 1.0f )
				return false;

			// segments: one behind the near plane is dropped, one through it is cut there.
			screen_point_t a{ }, b{ };
			return deep && polygon_to_screen( view, behind, 4, 1280, 720, 4.0f, points ) == 0 &&
			       !segment_to_screen( view, { -10, 20, 30 }, { 0, 20, 30 }, 1280, 720, 4.0f, a, b ) &&
			       segment_to_screen( view, { 0, 20, 30 }, { 110, 20, 30 }, 1280, 720, 4.0f, a, b ) &&
			       std::fabs( a.m_w - 4 ) < 0.001f && std::fabs( b.m_x - 640 ) < 0.01f &&
			       std::fabs( b.m_y - 360 ) < 0.01f;
		}

		// a line is a band with an opaque core and a clear feather; a point draws nothing and a full sink refuses.
		bool check_line_shapes( ) {
			shape_vertex_t           vertices[ 64 * 3 ]{ };
			overlay::triangle_sink_t sink{ vertices, 0, 64 };
			if( !overlay::add_line( sink, { 10, 10, 110, 10, 2.0f, 0xFF102030u } ) ||
			    sink.m_count != overlay::line_triangles )
				return false;

			float top = 1e9f, bottom = -1e9f;

			for( std::size_t index = 0; index < sink.m_count * 3; ++index ) {
				const shape_vertex_t& vertex = vertices[ index ];
				top                          = std::fmin( top, vertex.m_y );
				bottom                       = std::fmax( bottom, vertex.m_y );

				// the core is opaque, the feather's edge clear.
				const float offset = std::fabs( vertex.m_y - 10 );
				if( !( ( offset > 1.5f ? ( vertex.m_colour >> 24 ) == 0 : vertex.m_colour == 0xFF102030u ) &&
				       vertex.m_u == 0.0f && vertex.m_v == 0.0f ) )
					return false;
			}

			if( std::fabs( top - 8 ) > 0.001f || std::fabs( bottom - 12 ) > 0.001f )
				return false;

			// nothing for a point; no room, no line.
			sink.m_count = 0;
			if( !overlay::add_line( sink, { 5, 5, 5, 5, 2, 1 } ) || sink.m_count != 0 )
				return false;

			overlay::triangle_sink_t full{ vertices, 60, 64 };
			if( overlay::add_line( full, { 0, 0, 10, 0, 1, 1 } ) || full.m_count != 60 )
				return false;

			// a world edge: each end has its depth, u counts the pixels
			// along it (its caps too), v marks it.
			const overlay::line_depth_t ends{ 0.25f, 0.75f };
			if( !overlay::add_line( sink, { 10, 10, 110, 10, 2.0f, 0xFF102030u, &ends } ) ||
			    sink.m_count != overlay::line_triangles )
				return false;

			for( std::size_t index = 0; index < sink.m_count * 3; ++index ) {
				const shape_vertex_t& vertex = vertices[ index ];
				const bool            start  = vertex.m_x < 60;
				if( !( vertex.m_z == ( start ? 0.25f : 0.75f ) && vertex.m_u == ( start ? 0.0f : 102.0f ) &&
				       vertex.m_v == 1.0f && std::fabs( vertex.m_x - ( start ? 9 : 111 ) ) < 0.001f ) )
					return false;
			}

			return true;
		}

		// a rounded rectangle's outline stays in its box and faces out; a filled shape takes its triangles.
		bool check_rounded_shapes( ) {
			overlay::edge_point_t outline[ overlay::rounded_points ];
			overlay::rounded_outline( 100, 50, 180, 76, 8, outline );

			for( const overlay::edge_point_t& point : outline ) {
				if( !( point.m_x >= 99.999f && point.m_x <= 180.001f && point.m_y >= 49.999f && point.m_y <= 76.001f &&
				       std::fabs( std::hypot( point.m_nx, point.m_ny ) - 1 ) < 0.001f &&
				       ( point.m_x - 140 ) * point.m_nx + ( point.m_y - 63 ) * point.m_ny > 0 ) )
					return false;
			}

			// room for exactly one shape: it fills it, and a second is refused.
			shape_vertex_t           vertices[ overlay::shape_triangles( overlay::rounded_points, true ) * 3 ]{ };
			overlay::triangle_sink_t shapes{ vertices, 0, overlay::shape_triangles( overlay::rounded_points, true ) };

			return overlay::add_shape( shapes, outline, overlay::rounded_points, { 0xA80C0D0Fu, 0xFF5B9DFFu, 1.5f } ) &&
			       shapes.m_count == shapes.m_capacity &&
			       !overlay::add_shape( shapes, outline, overlay::rounded_points, { 1, 1, 1 } ) &&
			       vertices[ 0 ].m_colour == 0xA80C0D0Fu;
		}

		// is one label box at least 4 pixels clear of the other, after their shifts?
		bool labels_clear( const overlay::label_box_t& a, const overlay::label_box_t& b ) {
			const float a_top = a.m_y - a.m_shift, b_top = b.m_y - b.m_shift;
			return a_top + a.m_height + 4 <= b_top + 0.001f || b_top + b.m_height + 4 <= a_top + 0.001f ||
			       a.m_x + a.m_width + 4 <= b.m_x || b.m_x + b.m_width + 4 <= a.m_x;
		}

		// three pills at one spot and one apart: the second and third stack
		// up 4 pixels clear; a fourth would go too far; the one apart stays.
		bool check_label_stacking( ) {
			overlay::label_box_t boxes[ 5 ]{
			    { 100, 100, 80, 26, 0, false },
			    { 110, 104, 60, 26, 0, false },
			    { 90, 98, 100, 26, 0, false },
			    { 300, 100, 80, 26, 0, false },
			    { 100, 100, 80, 26, 0, false },
			};

			overlay::layout_labels( boxes, 5, 4, 70 );

			return boxes[ 0 ].m_placed && boxes[ 0 ].m_shift == 0 && boxes[ 1 ].m_placed &&
			       std::fabs( boxes[ 1 ].m_shift - 34 ) < 0.001f && boxes[ 2 ].m_placed &&
			       std::fabs( boxes[ 2 ].m_y - boxes[ 2 ].m_shift - 40 ) < 0.001f && boxes[ 3 ].m_placed &&
			       boxes[ 3 ].m_shift == 0 && !boxes[ 4 ].m_placed && labels_clear( boxes[ 0 ], boxes[ 1 ] ) &&
			       labels_clear( boxes[ 0 ], boxes[ 2 ] ) && labels_clear( boxes[ 1 ], boxes[ 2 ] ) &&
			       labels_clear( boxes[ 0 ], boxes[ 3 ] );
		}

		// the flat shapes: a line is a feathered band, a rounded rectangle's outline stays in its box and faces out, a
		// filled shape takes its triangles, colours blend, and labels stack clear of each other or aren't placed.
		bool test_overlay_shapes( ) {
			if( !check_line_shapes( ) || !check_rounded_shapes( ) )
				return false;

			// colours: over an opaque ground stays opaque; alpha scales.
			const std::uint32_t mixed = overlay::over( 0x80FFFFFFu, 0xFF000000u );
			if( ( mixed >> 24 ) != 0xFF || ( mixed & 0xFF ) < 0x7F || ( mixed & 0xFF ) > 0x81 ||
			    overlay::over( 0, 0 ) != 0 || overlay::over( 0xFF123456u, 0x80FFFFFFu ) != 0xFF123456u ||
			    scale_alpha( 0x80FF0000u, 0.5f ) != 0x40FF0000u || scale_alpha( 0x80FF0000u, 2.0f ) != 0x80FF0000u ||
			    scale_alpha( 0x80FF0000u, -1.0f ) != 0x00FF0000u || overlay::ease_out( 0 ) != 0 ||
			    overlay::ease_out( 1 ) != 1 || !( overlay::ease_out( 0.5f ) > 0.5f ) || overlay::ease_out( 2 ) != 1 )
				return false;

			return check_label_stacking( );
		}

		// a box's twelve edges and six faces, turned as asked.
		bool check_box_shapes( ) {
			// count the edges of each length: four along each axis.
			vector_t edges[ 12 ][ 2 ];
			box_edges( { { 0, 0, 0 }, { 2, 4, 6 }, 0.0f }, edges );
			int lengths[ 3 ]{ };

			for( const auto& edge : edges ) {
				const float dx = edge[ 1 ].m_x - edge[ 0 ].m_x, dy = edge[ 1 ].m_y - edge[ 0 ].m_y,
				            dz     = edge[ 1 ].m_z - edge[ 0 ].m_z;
				const float length = std::sqrt( dx * dx + dy * dy + dz * dz );
				lengths[ 0 ] += std::fabs( length - 2 ) < 0.001f;
				lengths[ 1 ] += std::fabs( length - 4 ) < 0.001f;
				lengths[ 2 ] += std::fabs( length - 6 ) < 0.001f;
			}

			if( lengths[ 0 ] != 4 || lengths[ 1 ] != 4 || lengths[ 2 ] != 4 )
				return false;

			// a quarter turn swaps the box's x and y extents.
			box_edges( { { 0, 0, 0 }, { 2, 4, 6 }, 90.0f }, edges );
			float largest_x = 0;

			for( const auto& edge : edges )
				largest_x = std::fmax( largest_x, std::fabs( edge[ 0 ].m_x ) );

			if( std::fabs( largest_x - 2 ) > 0.001f )
				return false;

			// each face's corners lie half the box out along its normal.
			vector_t faces[ 6 ][ 4 ], normals[ 6 ];
			box_faces( { { 1, 2, 3 }, { 2, 4, 6 }, 30.0f }, faces, normals );
			const float halves[ 3 ]{ 1, 2, 3 };

			for( int face = 0; face < 6; ++face ) {
				for( const vector_t& corner : faces[ face ] ) {
					const float out = ( corner.m_x - 1 ) * normals[ face ].m_x +
					                  ( corner.m_y - 2 ) * normals[ face ].m_y +
					                  ( corner.m_z - 3 ) * normals[ face ].m_z;
					if( std::fabs( out - halves[ face / 2 ] ) > 0.001f )
						return false;
				}
			}

			return true;
		}

		// three shapes on an empty frame fade in, projected, lit and with a depth.
		bool check_shapes_fade_in( WorldDraw& draw, screen_frame_t& frame ) {
			const view_matrix_t view = test_view( );
			std::size_t         triangles{ };
			std::size_t         labels{ };

			// a box, a line and a label.
			if( !draw.add_box( draw_layer_t::triggers, { { 200, 20, 30 }, { 32, 32, 32 }, 0 }, 0xFF00FFFFu ) ||
			    !draw.add_line( draw_layer_t::triggers, { 100, 0, 30 }, { -100, 0, 30 }, 0xFFFFFFFFu ) ||
			    !draw.add_label( draw_layer_t::triggers, { 200, 20, 46 }, "Portal Entry", 0xFF7FD1B9u ) )
				return false;

			// the first frame starts the fade: nothing shows yet.
			draw.frame( frame, view, 1280, 720, 1.0 );
			triangles = frame.m_triangles;
			if( triangles != 0 || !draw.busy( ) )
				return false;

			// faded in: the box's faces (two triangles each) and twelve edges,
			// the line cut at the near plane, the label above the box.
			draw.frame( frame, view, 1280, 720, 1.2 );
			triangles                   = frame.m_triangles;
			const shape_vertex_t* drawn = frame.m_vertices.data( );
			labels                      = frame.m_label_count;
			const screen_label_t* label = frame.m_labels.data( );

			if( triangles != 6 * 2 + 12 * overlay::line_triangles + overlay::line_triangles || labels != 1 ||
			    std::strcmp( label->m_text, "Portal Entry" ) != 0 || label->m_y > 360 ||
			    std::fabs( label->m_x - 640 ) > 0.01f || label->m_opacity != 1.0f || label->m_key == 0 ||
			    draw.count( ) != 3 )
				return false;

			// faces toward the camera lighter and more opaque than the far ones.
			const std::uint32_t front = drawn[ 0 ].m_colour, back = drawn[ 6 * 3 ].m_colour;
			bool                in_depth = true;  // every corner has a depth in the buffer's range

			for( std::size_t index = 0; index < triangles * 3; ++index )
				in_depth = in_depth && drawn[ index ].m_z >= 0.0f && drawn[ index ].m_z < 1.0f;

			if( front == back || !in_depth )
				return false;

			return true;
		}

		// clearing a layer fades out only its own shapes.
		bool check_layers_clear( WorldDraw& draw, screen_frame_t& frame ) {
			const view_matrix_t   view = test_view( );
			std::size_t           triangles{ };
			const shape_vertex_t* drawn = frame.m_vertices.data( );

			// each layer clears only its own shapes; the cleared layer fades out.
			if( !draw.add_line( draw_layer_t::ghost, { 100, 0, 0 }, { 110, 0, 0 }, 0xFFFFA040u ) )
				return false;

			draw.clear( draw_layer_t::triggers );
			draw.frame( frame, view, 1280, 720, 1.25 );

			triangles = frame.m_triangles;
			if( draw.count( ) != 1 || triangles <= overlay::line_triangles )
				return false;

			draw.frame( frame, view, 1280, 720, 1.45 );
			triangles = frame.m_triangles;
			if( triangles != overlay::line_triangles || drawn[ 1 ].m_colour != 0xFFFFA040u )
				return false;

			draw.clear( draw_layer_t::ghost );
			draw.frame( frame, view, 1280, 720, 1.5 );
			draw.frame( frame, view, 1280, 720, 1.7 );

			triangles = frame.m_triangles;
			if( triangles != 0 || draw.busy( ) )
				return false;

			return true;
		}

		// a keyed shape drawn again tweens; a new key fades in.
		bool check_keyed_shapes( WorldDraw& draw, screen_frame_t& frame ) {
			const view_matrix_t   view = test_view( );
			std::size_t           triangles{ };
			const shape_vertex_t* drawn = frame.m_vertices.data( );

			// keyed: drawn again in another colour, it keeps its fade and
			// tweens; a new key in a layer that shows fades in.
			draw.add_line( draw_layer_t::triggers, { 200, 0, 0 }, { 200, 10, 0 }, 0xFF000000u, 7 );
			draw.frame( frame, view, 1280, 720, 2.0 );
			draw.frame( frame, view, 1280, 720, 2.2 );
			draw.clear( draw_layer_t::triggers );
			draw.add_line( draw_layer_t::triggers, { 200, 0, 0 }, { 200, 10, 0 }, 0xFF0000FFu, 7 );
			draw.add_line( draw_layer_t::triggers, { 200, 0, 0 }, { 200, 10, 0 }, 0xFFFF0000u, 8 );
			draw.frame( frame, view, 1280, 720, 2.26 );
			triangles = frame.m_triangles;

			const std::uint32_t tweening  = drawn[ 1 ].m_colour,
			                    appearing = drawn[ overlay::line_triangles * 3 + 1 ].m_colour;
			if( triangles != 2 * overlay::line_triangles || ( tweening >> 24 ) != 0xFF || ( tweening & 0xFF ) == 0 ||
			    ( tweening & 0xFF ) == 0xFF || ( appearing >> 24 ) == 0 || ( appearing >> 24 ) == 0xFF ||
			    draw.count( ) != 2 )
				return false;

			// clear the layer and let it fade out, for the next check.
			draw.clear( draw_layer_t::triggers );
			draw.frame( frame, view, 1280, 720, 2.5 );
			draw.frame( frame, view, 1280, 720, 2.7 );

			return true;
		}

		// a panel's shade dims the labels under it, and lets them go again.
		bool check_label_shade( WorldDraw& draw, screen_frame_t& frame ) {
			const view_matrix_t view = test_view( );

			// a panel over the screen's right dims the labels under it, fading
			// in; moved to the left, away from the label, it fades out.
			draw.add_label( draw_layer_t::triggers, { 200, 20, 46 }, "Portal Entry", 0xFF7FD1B9u );
			draw.frame( frame, view, 1280, 720, 3.0 );
			draw.frame( frame, view, 1280, 720, 3.2 );
			draw.set_label_shade( shade_side_t::right, 900.0f );
			draw.frame( frame, view, 1280, 720, 3.26 );
			const float dimming = frame.m_labels[ 0 ].m_opacity;
			draw.frame( frame, view, 1280, 720, 3.4 );
			const float dimmed = frame.m_labels[ 0 ].m_opacity;
			draw.set_label_shade( shade_side_t::left, 100.0f );
			draw.frame( frame, view, 1280, 720, 3.6 );

			if( frame.m_label_count != 1 || !( dimming < 1.0f && dimming > dimmed ) ||
			    std::fabs( dimmed - WorldDraw::label_shade_alpha ) > 0.01f || frame.m_labels[ 0 ].m_opacity != 1.0f )
				return false;

			draw.set_label_shade( shade_side_t::none, 0.0f );
			draw.clear( draw_layer_t::triggers );
			draw.frame( frame, view, 1280, 720, 3.8 );
			draw.frame( frame, view, 1280, 720, 4.0 );

			return true;
		}

		// a box's edges and faces; shapes reach the screen through the triple buffer and fade in and out; a keyed shape
		// redrawn keeps its fade and tweens; clearing publishes one empty frame, then frames cost nothing.
		bool test_world_draw( ) {
			// the shapes themselves.
			if( !check_box_shapes( ) )
				return false;

			// an empty drawing gives an empty frame.
			auto frame         = std::make_unique< screen_frame_t >( );
			auto draw          = std::make_unique< WorldDraw >( );
			frame->m_triangles = 99;
			draw->frame( *frame, test_view( ), 1280, 720, 0.0 );

			if( frame->m_triangles != 0 )
				return false;

			// one drawing, frame after frame.
			if( !check_shapes_fade_in( *draw, *frame ) || !check_layers_clear( *draw, *frame ) ||
			    !check_keyed_shapes( *draw, *frame ) || !check_label_shade( *draw, *frame ) )
				return false;

			// a full list refuses more.
			for( std::size_t index = 0; index < WorldDraw::max_shapes; ++index )
				draw->add_line( draw_layer_t::triggers, { 100, 0, 0 }, { 110, 0, 0 }, 0 );

			// and keys differ by text, never zero.
			return !draw->add_line( draw_layer_t::ghost, { 100, 0, 0 }, { 110, 0, 0 }, 0 ) &&
			       text_key( "a" ) != text_key( "b" ) && text_key( "" ) != 0;
		}

		// a published world frame shows at every present until a newer one; one drawn against the scene's depth shows
		// at the next present only, and one that couldn't is drawn over everything; with every frame in use there is
		// none.
		bool test_screen_lines( ) {
			// nothing to show before the first frame.
			auto lines    = std::make_unique< ScreenLines >( );
			bool in_scene = true;
			if( lines->pending( ) || lines->present( in_scene ) || in_scene )
				return false;

			// publish two frames: the newer one is shown, again and again.
			screen_frame_t* first = lines->begin( );
			first->m_triangles    = 1;
			lines->publish( first );

			screen_frame_t* second = lines->begin( );
			if( !second || second == first )
				return false;

			second->m_triangles = 2;
			lines->publish( second );

			if( !lines->pending( ) || lines->present( in_scene ) != second || in_scene ||
			    lines->present( in_scene ) != second || !lines->pending( ) )
				return false;

			// one drawn against the scene's depth shows once.
			screen_frame_t* scene = lines->begin( );
			scene->m_triangles    = 3;
			lines->show( scene, true );

			if( !lines->pending( ) || lines->present( in_scene ) != scene || !in_scene || lines->pending( ) ||
			    lines->present( in_scene ) || in_scene )
				return false;

			// one that couldn't use the depth is drawn over everything.
			screen_frame_t* whole = lines->begin( );
			lines->show( whole, false );

			if( lines->present( in_scene ) != whole || in_scene )
				return false;

			// one published just before the 3D view came back never shows after it.
			screen_frame_t* paused = lines->begin( );
			paused->m_triangles    = 4;
			lines->publish( paused );
			whole = lines->begin( );
			lines->show( whole, true );

			if( lines->present( in_scene ) != whole || !in_scene || lines->pending( ) || lines->present( in_scene ) )
				return false;

			// whole is held; the rest can be filled, then none.
			screen_frame_t* taken[ ScreenLines::frame_count ]{ };
			std::size_t     count = 0;
			while( count < ScreenLines::frame_count && ( taken[ count ] = lines->begin( ) ) != nullptr )
				++count;

			if( count != ScreenLines::frame_count - 1 || lines->begin( ) )
				return false;

			lines->release( taken[ 1 ] );
			return lines->begin( ) == taken[ 1 ] && lines->index_of( whole ) < ScreenLines::frame_count &&
			       lines->index_of( nullptr ) >= ScreenLines::frame_count;
		}

		// the right half of a screen split side by side: projected as a
		// 640 x 720 view, then moved 640 across.
		bool check_right_half( const screen_frame_t& left, const screen_frame_t& right ) {
			const screen_label_t& on_left  = left.m_labels[ 0 ];
			const screen_label_t& on_right = right.m_labels[ 0 ];

			// each frame and label is tagged and placed by its view.
			if( left.m_view != 1 || right.m_view != 2 || left.m_label_count != 1 || right.m_label_count != 1 ||
			    std::fabs( on_left.m_x - 320 ) > 0.01f || std::fabs( on_right.m_x - 960 ) > 0.01f ||
			    on_right.m_view != 2 || on_right.m_area.m_x != 640 || on_left.m_key == on_right.m_key ||
			    right.m_triangles == 0 || right.m_triangles != left.m_triangles )
				return false;

			// the same triangles, 640 pixels across.
			for( std::size_t vertex = 0; vertex < right.m_triangles * 3; ++vertex ) {
				if( std::fabs( right.m_vertices[ vertex ].m_x - left.m_vertices[ vertex ].m_x - 640 ) > 0.01f ||
				    right.m_vertices[ vertex ].m_y != left.m_vertices[ vertex ].m_y )
					return false;
			}

			return true;
		}

		// split screen: each view's frame is projected with its own rect and matrix, labels tagged and keyed per view;
		// the second view's frame joins the first's at the next present, and labels of two views never push each other.
		bool test_world_draw_split( ) {
			auto                draw  = std::make_unique< WorldDraw >( );
			auto                whole = std::make_unique< screen_frame_t >( );
			const view_matrix_t view  = test_view( );

			if( !draw->add_label( draw_layer_t::debug, { 200, 20, 46 }, "Split", 0xFF7FD1B9u ) ||
			    !draw->add_line( draw_layer_t::debug, { 100, 0, 30 }, { -100, 0, 30 }, 0xFFFFFFFFu ) )
				return false;

			// without a split the frame is view 0 over the whole screen.
			draw->frame( *whole, view, 1280, 720, 0.0 );
			draw->frame( *whole, view, 1280, 720, 0.2 );

			if( whole->m_label_count != 1 || whole->m_view != 0 || whole->m_labels[ 0 ].m_view != 0 ||
			    whole->m_area.m_width != 1280 )
				return false;

			// draw the left and the right view.
			auto                lines = std::make_unique< ScreenLines >( );
			screen_frame_t*     left  = lines->begin( );
			screen_frame_t*     right = lines->begin( );
			const screen_view_t right_area{ 640, 0, 640, 720 };
			draw->frame_view( *left, view, { 0, 0, 640, 720 }, 0, 1280, 720, 0.21 );
			draw->frame_view( *right, view, right_area, 1, 1280, 720, 0.21 );

			if( !check_right_half( *left, *right ) )
				return false;

			// the left view drew nothing: the right's frame is kept, with both labels.
			left->m_triangles = 0;
			lines->show( left, true );
			lines->show( right, true );
			bool in_scene = false;

			const screen_frame_t* shown = lines->present( in_scene );
			if( shown != right || !in_scene || shown->m_label_count != 2 || shown->m_labels[ 1 ].m_view != 1 ||
			    lines->pending( ) )
				return false;

			// the left frame went back: every frame but the one held can be filled.
			std::size_t free = 0;
			while( lines->begin( ) )
				++free;

			if( free != ScreenLines::frame_count - 1 )
				return false;

			// two pills at one spot in different views both stay put.
			overlay::label_box_t boxes[ 2 ]{ { 100, 100, 80, 26, 0, false, 1 }, { 100, 100, 80, 26, 0, false, 2 } };
			overlay::layout_labels( boxes, 2, 4, 70 );

			return boxes[ 0 ].m_placed && boxes[ 1 ].m_placed && boxes[ 1 ].m_shift == 0;
		}

		// draws one slot's view: its triangles, and the colour other than white it shows (all ones for two).
		std::size_t draw_slot( WorldDraw& draw, screen_frame_t& frame, std::uint8_t slot, double& now,
		                       std::uint32_t& other ) {
			draw.set_slot( slot );
			draw.frame_view( frame, test_view( ), { 0, 0, 640, 720 }, slot, 1280, 720, now );
			now += 0.2;
			other = 0;

			for( std::size_t vertex = 0; vertex < frame.m_triangles * 3; ++vertex ) {
				const std::uint32_t colour = frame.m_vertices[ vertex ].m_colour & 0xFFFFFFu;
				if( colour != 0xFFFFFFu )
					other = other && other != colour ? 0xFFFFFFFFu : colour;
			}

			return frame.m_triangles;
		}

		// whether a view's centre is there from the screen's.
		bool centred( const screen_view_t& area, float width, float height, std::int32_t want_x, std::int32_t want_y ) {
			std::int32_t x{ }, y{ };
			return view_centre( area, width, height, x, y ) && x == want_x && y == want_y;
		}

		// split screen: a screen rect kept to a slot shows in that slot's view only and replaces only its own slot's. a
		// view's slot is the engine's active one while drawing, else slot 0 and the local player.
		bool test_world_draw_slots( ) {
			// a white rect for every slot, and one each in blue and orange for slots 0 and 1.
			auto                    draw  = std::make_unique< WorldDraw >( );
			auto                    frame = std::make_unique< screen_frame_t >( );
			constexpr std::uint32_t white{ 0xFFFFFFu }, blue{ 0x0000FFu }, orange{ 0xFF8000u };

			if( !draw->add_screen_rect( draw_layer_t::crosshair, { -1, -1, 2, 2 }, 0xFF000000u | white, 1 ) ||
			    !draw->add_screen_rect( draw_layer_t::crosshair, { -20, 0, 4, 4 }, 0xFF000000u | blue, 2, 0 ) ||
			    !draw->add_screen_rect( draw_layer_t::crosshair, { 16, 0, 4, 4 }, 0xFF000000u | orange, 2, 1 ) )
				return false;

			// draw until slot 0's rects have faded in; slot 1 then shows its own colour.
			double now = 0.0;

			std::uint32_t other{ };

			for( int fade = 0; fade < 4; ++fade )
				draw_slot( *draw, *frame, 0, now, other );

			if( draw_slot( *draw, *frame, 0, now, other ) != 4 || other != blue ||
			    draw_slot( *draw, *frame, 1, now, other ) != 4 || other != orange )
				return false;

			// built again with slot 1's first: each takes its own slot's place,
			// so neither tweens from the other's colour.
			draw->clear( draw_layer_t::crosshair );

			if( !draw->add_screen_rect( draw_layer_t::crosshair, { -1, -1, 2, 2 }, 0xFF000000u | white, 1 ) ||
			    !draw->add_screen_rect( draw_layer_t::crosshair, { 16, 0, 4, 4 }, 0xFF000000u | orange, 2, 1 ) ||
			    !draw->add_screen_rect( draw_layer_t::crosshair, { -20, 0, 4, 4 }, 0xFF000000u | blue, 2, 0 ) ||
			    draw->count( ) != 3 || draw_slot( *draw, *frame, 0, now, other ) != 4 || other != blue ||
			    draw_slot( *draw, *frame, 1, now, other ) != 4 || other != orange )
				return false;

			// the engine's active slot counts only while drawing, and the player follows the slot.
			if( !( view_slot( true, 0 ) == 0 && view_slot( true, 1 ) == 1 && view_slot( false, 1 ) == 0 &&
			       view_slot( true, -1 ) == 0 && slot_player( true, 0, 7 ) == 1 && slot_player( true, 1, 7 ) == 2 &&
			       slot_player( false, 1, 2 ) == 2 && slot_player( false, 0, 1 ) == 1 ) )
				return false;

			// a view's centre from the screen's, where its crosshair is drawn: split halves, an odd width, the whole
			// screen; the 1 by 1 view past the corner isn't on the screen.
			std::int32_t x{ }, y{ };

			return centred( { 0, 0, 1280, 360 }, 1280, 720, 0, -180 ) &&
			       centred( { 0, 360, 1280, 360 }, 1280, 720, 0, 180 ) &&
			       centred( { 0, 0, 640, 720 }, 1281, 720, -320, 0 ) &&
			       centred( { 0, 0, 1280, 720 }, 1280, 720, 0, 0 ) &&
			       !view_centre( { 1280, 720, 1, 1 }, 1280, 720, x, y ) &&
			       !view_centre( { 0, 0, 1280, 720 }, 640, 360, x, y );
		}

		// a screen rect's sides between whole pixels: the pixels
		// covered in part get as much as they're covered; whole sides give
		// the one span, as before.
		bool test_cover_spans( ) {
			cover_span_t spans[ 3 ];
			const auto   is = [ & ]( std::size_t index, float from, float to, float cover ) {
                return spans[ index ].m_from == from && spans[ index ].m_to == to && spans[ index ].m_cover == cover;
			};

			// whole sides: one full span.
			if( !( cover_spans( 2.0f, 6.0f, spans ) == 1 && is( 0, 2.0f, 6.0f, 1.0f ) ) )
				return false;

			// part pixels at both ends.
			if( !( cover_spans( 1.5f, 4.25f, spans ) == 3 && is( 0, 1.0f, 2.0f, 0.5f ) && is( 1, 2.0f, 4.0f, 1.0f ) &&
			       is( 2, 4.0f, 5.0f, 0.25f ) ) )
				return false;

			// inside one pixel, and across zero.
			if( !( cover_spans( 0.25f, 0.75f, spans ) == 1 && is( 0, 0.0f, 1.0f, 0.5f ) ) )
				return false;

			if( !( cover_spans( -0.5f, 0.5f, spans ) == 2 && is( 0, -1.0f, 0.0f, 0.5f ) && is( 1, 0.0f, 1.0f, 0.5f ) ) )
				return false;

			// no width, no span.
			return cover_spans( 3.0f, 3.0f, spans ) == 0;
		}

		// circles of 10 and 20 pixels, 100 apart: every point on its circle,
		// the bigger one owning more of the outline, facing outward.
		bool check_capsule_outline( ) {
			outline_point_t outline[ outline_points ];
			capsule_outline( { 100, 100, 10, 0 }, { 200, 100, 20, 0 }, outline );
			std::size_t on_b = 0, switches = 0;
			bool        hugs = true;

			for( std::size_t index = 0; index < outline_points; ++index ) {
				const outline_point_t& point  = outline[ index ];
				const float            cx     = point.m_on_b ? 200.0f : 100.0f;
				const float            radius = point.m_on_b ? 20.0f : 10.0f;

				hugs = hugs && std::fabs( std::hypot( point.m_x - cx, point.m_y - 100.0f ) - radius ) < 0.01f &&
				       ( point.m_x - cx ) * point.m_nx + ( point.m_y - 100.0f ) * point.m_ny > 0;
				on_b += point.m_on_b ? 1 : 0;
				switches += point.m_on_b != outline[ ( index + 1 ) % outline_points ].m_on_b ? 1 : 0;
			}

			return hugs && on_b > outline_points / 2 && switches == 2;
		}

		// 200 units ahead: a capsule, a ribbon, a line, a handle; a capsule
		// around the camera and a ribbon behind it draw nothing.
		bool add_soft_shapes( WorldDraw& draw ) {
			return draw.add_capsule( draw_layer_t::ghost, { 210, 20, 20 }, { 210, 20, 40 }, 10, 0x665B9DFFu,
			                         0xE6ADCEFFu ) &&
			       draw.add_ribbon( draw_layer_t::ghost, { 210, 0, 30 }, { 210, 40, 30 }, 8, 0, 0x805B9DFFu,
			                        0x005B9DFFu ) &&
			       draw.add_line( draw_layer_t::ghost, { 210, 0, 0 }, { 210, 10, 0 }, 0xFFFFFFFFu ) &&
			       draw.add_capsule( draw_layer_t::ghost, { 12, 20, 30 }, { 12, 20, 30 }, 10, 1, 1 ) &&
			       draw.add_ribbon( draw_layer_t::ghost, { -50, 0, 30 }, { -10, 0, 30 }, 8, 8, 1, 1 ) &&
			       !draw.add_capsule( draw_layer_t::ghost, { }, { }, 0.0f, 1, 1 ) &&
			       draw.add_dot( draw_layer_t::ghost, { 210, 20, 30 }, 4.5f, 0xFFECEDEFu, 0xFF5B9DFFu ) &&
			       !draw.add_dot( draw_layer_t::ghost, { }, 0.0f, 1, 1 );
		}

		// the soft shapes: a capsule's outline hugs its two circles; its triangles and a ribbon's reach the screen; one
		// the camera is in or behind draws nothing; clearing fades out, then publishes one empty frame.
		bool test_world_draw_shapes( ) {
			// a point 100 ahead projects with its depth and pixel scale.
			const view_matrix_t view = test_view( );
			screen_point_t      ahead{ };
			const bool          projected = world_to_screen( view, { 110, 20, 30 }, 1280, 720, ahead ) &&
			                       std::fabs( ahead.m_w - 100 ) < 0.01f &&
			                       std::fabs( pixel_scale( view, 1280, 720 ) - 500 ) < 0.01f;

			if( !projected || !check_capsule_outline( ) )
				return false;

			auto frame = std::make_unique< screen_frame_t >( );
			auto draw  = std::make_unique< WorldDraw >( );

			if( !add_soft_shapes( *draw ) )
				return false;

			// faded in: only the visible shapes' triangles, the first one faint.
			draw->frame( *frame, view, 1280, 720, 0.0 );
			draw->frame( *frame, view, 1280, 720, 0.2 );
			std::size_t           triangles = frame->m_triangles;
			const shape_vertex_t* vertices  = frame->m_vertices.data( );
			const bool            drawn     = triangles == outline_points * 7 + 2 + 4 + overlay::line_triangles +
			                                    overlay::shape_triangles( 16, true ) &&
			                   vertices[ 0 ].m_colour == 0x1A5B9DFFu;

			// cleared: still there while fading, then gone.
			draw->clear( draw_layer_t::ghost );
			draw->frame( *frame, view, 1280, 720, 0.25 );
			triangles         = frame->m_triangles;
			const bool fading = triangles != 0 && draw->busy( );
			draw->frame( *frame, view, 1280, 720, 0.45 );
			triangles = frame->m_triangles;

			return drawn && fading && triangles == 0 && !draw->busy( );
		}

		// whether two corners are at the same place on the screen.
		bool same( const shape_vertex_t& one, const shape_vertex_t& other ) {
			return std::fabs( one.m_x - other.m_x ) < 0.01f && std::fabs( one.m_y - other.m_y ) < 0.01f;
		}

		// the triangles of the ribbons in draw, faded in.
		std::size_t draw_ribbons( WorldDraw& draw, screen_frame_t& frame ) {
			draw.frame( frame, test_view( ), 1280, 720, 0.0 );
			draw.frame( frame, test_view( ), 1280, 720, 0.2 );

			return frame.m_triangles;
		}

		// a ribbon past the camera fades out in front of it, one kept to a slot shows there only, and two that join
		// share the sides at the bend.
		bool test_world_draw_ribbons( ) {
			constexpr std::uint32_t colour{ 0xFF5B9DFFu };

			// one along the view past the camera, whole at both its ends: nothing of it is near the camera, it is
			// weak right in front and has its whole colour further on.
			auto frame = std::make_unique< screen_frame_t >( );
			auto cut   = std::make_unique< WorldDraw >( );
			cut->add_ribbon( draw_layer_t::route, { -300, 20, 0 }, { 310, 20, 0 }, 6, 6, colour, colour );
			cut->add_ribbon( draw_layer_t::route, { -100, 20, 0 }, { -50, 20, 0 }, 6, 6, colour, colour );
			if( draw_ribbons( *cut, *frame ) != 8 )
				return false;

			const std::uint32_t nearest = frame->m_vertices[ 1 ].m_colour >> 24;
			const std::uint32_t whole   = frame->m_vertices[ 2 ].m_colour >> 24;
			const bool          fades   = nearest < 8 && whole > 250;

			// one beside the camera, all of it nearer than that, isn't drawn.
			auto beside = std::make_unique< WorldDraw >( );
			beside->add_ribbon( draw_layer_t::route, { 20, 20, 300 }, { 20, 20, -300 }, 6, 6, colour, colour );
			const bool gone = draw_ribbons( *beside, *frame ) == 0;

			// split screen: only the view of its slot has it.
			auto slots = std::make_unique< WorldDraw >( );
			slots->add_ribbon( draw_layer_t::route, { 110, 60, 30 }, { 110, 20, 30 }, 6, 6, colour, colour, 1 );
			const bool other = draw_ribbons( *slots, *frame ) == 0;
			slots->set_slot( 1 );
			const bool own = draw_ribbons( *slots, *frame ) == 4;

			// a bend: the first ribbon's sides at its end are the second's at its start.
			auto bend = std::make_unique< WorldDraw >( );
			bend->add_ribbon( draw_layer_t::route, { 110, 60, 30 }, { 110, 20, 30 }, 6, 6, colour, colour );
			bend->add_ribbon( draw_layer_t::route, { 110, 20, 30 }, { 110, 20, 70 }, 6, 6, colour, colour );
			if( draw_ribbons( *bend, *frame ) != 8 )
				return false;

			// a ribbon's triangles are its corners 0 1 4, 0 4 3, 1 2 5, 1 5 4.
			const shape_vertex_t* first  = frame->m_vertices.data( );
			const shape_vertex_t* second = first + 12;

			return fades && gone && other && own && same( first[ 5 ], second[ 0 ] ) &&
			       same( first[ 8 ], second[ 7 ] ) && std::fabs( first[ 5 ].m_x - first[ 2 ].m_x ) > 10.0f;
		}

		constexpr test_t tests[]{
		    { "world_view", test_world_view },
		    { "world_depth", test_world_depth },
		    { "overlay_shapes", test_overlay_shapes },
		    { "screen_lines", test_screen_lines },
		    { "world_draw", test_world_draw },
		    { "world_draw_split", test_world_draw_split },
		    { "world_draw_slots", test_world_draw_slots },
		    { "world_draw_cover_spans", test_cover_spans },
		    { "world_draw shapes", test_world_draw_shapes },
		    { "world_draw ribbons", test_world_draw_ribbons },
		};
	}

	test_table_t world_draw_tests( ) noexcept {
		return make_table( tests );
	}
}
