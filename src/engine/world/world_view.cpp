#include "world_view.h"

#include <cmath>

namespace p2sr {
	namespace {
		// a point in clip coordinates: x, y, z, w.
		using clip_t = float[ 4 ];

		// (x, y, z, w) of matrix times (point, 1).
		void transform( const view_matrix_t& matrix, float x, float y, float z, float w, float out[ 4 ] ) noexcept {
			for( int row = 0; row < 4; ++row )
				out[ row ] = matrix.m[ row ][ 0 ] * x + matrix.m[ row ][ 1 ] * y + matrix.m[ row ][ 2 ] * z +
				             matrix.m[ row ][ 3 ] * w;
		}
	}

	bool world_to_screen( const view_matrix_t& matrix, const vector_t& point, float width, float height, float& x,
	                      float& y ) noexcept {
		float depth;
		return world_to_screen( matrix, point, width, height, x, y, depth );
	}

	bool world_to_screen( const view_matrix_t& matrix, const vector_t& point, float width, float height, float& x,
	                      float& y, float& depth ) noexcept {
		float clip[ 4 ];
		transform( matrix, point.m_x, point.m_y, point.m_z, 1.0f, clip );

		if( clip[ 3 ] < 0.001f )
			return false;

		// normalized device coordinates, -1..1, y up; the screen's y goes down.
		x     = ( 0.5f + 0.5f * clip[ 0 ] / clip[ 3 ] ) * width;
		y     = ( 0.5f - 0.5f * clip[ 1 ] / clip[ 3 ] ) * height;
		depth = clip[ 3 ];

		return true;
	}

	float pixel_scale( const view_matrix_t& matrix, float width, float height ) noexcept {
		// the first two rows are the camera's right and up, scaled by the
		// projection; their lengths are the focal scales across and up.
		const auto length = [ & ]( int row ) {
			return std::sqrt( matrix.m[ row ][ 0 ] * matrix.m[ row ][ 0 ] +
			                  matrix.m[ row ][ 1 ] * matrix.m[ row ][ 1 ] +
			                  matrix.m[ row ][ 2 ] * matrix.m[ row ][ 2 ] );
		};

		return 0.25f * ( length( 0 ) * width + length( 1 ) * height );
	}

	namespace {
		// clip coordinates on the screen.
		screen_point_t to_screen( const clip_t& clip, float width, float height ) noexcept {
			return { ( 0.5f + 0.5f * clip[ 0 ] / clip[ 3 ] ) * width, ( 0.5f - 0.5f * clip[ 1 ] / clip[ 3 ] ) * height,
			         clip[ 3 ] };
		}

		// clip coordinates are linear along a segment: the point between a
		// and b where w is near.
		void cut( const clip_t& a, const clip_t& b, float near, clip_t& out ) noexcept {
			const float t = ( near - a[ 3 ] ) / ( b[ 3 ] - a[ 3 ] );

			for( int index = 0; index < 4; ++index )
				out[ index ] = a[ index ] + ( b[ index ] - a[ index ] ) * t;
		}
	}

	bool segment_to_screen( const view_matrix_t& matrix, const vector_t& from, const vector_t& to, float width,
	                        float height, float near, screen_point_t& a, screen_point_t& b ) noexcept {
		clip_t start, end;
		transform( matrix, from.m_x, from.m_y, from.m_z, 1.0f, start );
		transform( matrix, to.m_x, to.m_y, to.m_z, 1.0f, end );

		if( start[ 3 ] < near && end[ 3 ] < near )
			return false;

		clip_t cut_point;

		if( start[ 3 ] < near ) {
			cut( start, end, near, cut_point );
			a = to_screen( cut_point, width, height );
		}
		else
			a = to_screen( start, width, height );

		if( end[ 3 ] < near ) {
			cut( end, start, near, cut_point );
			b = to_screen( cut_point, width, height );
		}
		else
			b = to_screen( end, width, height );

		return true;
	}

	std::size_t polygon_to_screen( const view_matrix_t& matrix, const vector_t* points, std::size_t count, float width,
	                               float height, float near, screen_point_t ( &out )[ max_polygon + 1 ] ) noexcept {
		if( !points || count < 2 || count > max_polygon )
			return 0;

		clip_t clips[ max_polygon ];

		for( std::size_t index = 0; index < count; ++index )
			transform( matrix, points[ index ].m_x, points[ index ].m_y, points[ index ].m_z, 1.0f, clips[ index ] );

		// one plane of Sutherland-Hodgman: the points in front, and a cut
		// point wherever an edge crosses the near depth. a convex polygon
		// crosses it at most twice, so one point more at most.
		std::size_t kept = 0;

		for( std::size_t index = 0; index < count; ++index ) {
			const clip_t& point = clips[ index ];
			const clip_t& next  = clips[ ( index + 1 ) % count ];

			const bool inside = point[ 3 ] >= near;
			if( inside && kept <= max_polygon )
				out[ kept++ ] = to_screen( point, width, height );

			if( inside != ( next[ 3 ] >= near ) && kept <= max_polygon ) {
				clip_t cut_point;
				cut( point, next, near, cut_point );
				out[ kept++ ] = to_screen( cut_point, width, height );
			}
		}

		return kept;
	}

	depth_map_t depth_mapping( const view_matrix_t& matrix ) noexcept {
		// the depth row is a times the w row, plus b in the constant: a from
		// how their direction parts compare.
		const float* depth = matrix.m[ 2 ];
		const float* w     = matrix.m[ 3 ];

		const float w_length = w[ 0 ] * w[ 0 ] + w[ 1 ] * w[ 1 ] + w[ 2 ] * w[ 2 ];
		if( w_length < 1e-12f )
			return { 0.0f, 0.0f };

		const float a = ( depth[ 0 ] * w[ 0 ] + depth[ 1 ] * w[ 1 ] + depth[ 2 ] * w[ 2 ] ) / w_length;
		return { a, depth[ 3 ] - a * w[ 3 ] };
	}

	float near_depth( const depth_map_t& map ) noexcept {
		// the buffer holds 0 where a * w + b is 0.
		if( map.m_a <= 0.0f || map.m_b >= 0.0f )
			return 1.0f;

		return -map.m_b / map.m_a;
	}

	bool camera_position( const view_matrix_t& matrix, vector_t& position ) noexcept {
		// the camera is where x, y and w are all 0: the inverse takes the
		// clip point ( 0, 0, 1, 0 ) back to it, up to scale.
		view_matrix_t inverse;

		if( !invert( matrix, inverse ) )
			return false;

		float point[ 4 ];
		transform( inverse, 0.0f, 0.0f, 1.0f, 0.0f, point );

		if( std::fabs( point[ 3 ] ) < 1e-12f )
			return false;

		position = { point[ 0 ] / point[ 3 ], point[ 1 ] / point[ 3 ], point[ 2 ] / point[ 3 ] };
		return true;
	}

	bool view_from_matrix( const view_matrix_t& matrix, vector_t& position, vector_t& angles ) noexcept {
		// the depth row is the view's forward direction, scaled.
		const float x = matrix.m[ 3 ][ 0 ], y = matrix.m[ 3 ][ 1 ], z = matrix.m[ 3 ][ 2 ];
		const float length = std::sqrt( x * x + y * y + z * z );
		if( length < 1e-12f || !camera_position( matrix, position ) )
			return false;

		constexpr float degrees = 57.29577951308232f;
		angles                  = { -std::asin( z / length ) * degrees, std::atan2( y, x ) * degrees, 0.0f };

		return true;
	}

	bool invert( const view_matrix_t& matrix, view_matrix_t& out ) noexcept {
		// Gauss-Jordan with partial pivoting on [ matrix | identity ].
		double work[ 4 ][ 8 ];

		for( int row = 0; row < 4; ++row ) {
			for( int column = 0; column < 4; ++column ) {
				work[ row ][ column ]     = matrix.m[ row ][ column ];
				work[ row ][ column + 4 ] = row == column ? 1.0 : 0.0;
			}
		}

		for( int column = 0; column < 4; ++column ) {
			int pivot = column;

			for( int row = column + 1; row < 4; ++row ) {
				if( std::fabs( work[ row ][ column ] ) > std::fabs( work[ pivot ][ column ] ) )
					pivot = row;
			}

			if( std::fabs( work[ pivot ][ column ] ) < 1e-12 )
				return false;

			if( pivot != column ) {
				for( int index = 0; index < 8; ++index ) {
					const double swap       = work[ column ][ index ];
					work[ column ][ index ] = work[ pivot ][ index ];
					work[ pivot ][ index ]  = swap;
				}
			}

			const double scale = work[ column ][ column ];

			for( int index = 0; index < 8; ++index )
				work[ column ][ index ] /= scale;

			for( int row = 0; row < 4; ++row ) {
				if( row == column )
					continue;

				const double factor = work[ row ][ column ];

				for( int index = 0; index < 8; ++index )
					work[ row ][ index ] -= factor * work[ column ][ index ];
			}
		}

		for( int row = 0; row < 4; ++row ) {
			for( int column = 0; column < 4; ++column )
				out.m[ row ][ column ] = static_cast< float >( work[ row ][ column + 4 ] );
		}

		return true;
	}

	bool screen_ray( const view_matrix_t& matrix, float x, float y, float width, float height, vector_t& origin,
	                 vector_t& direction ) noexcept {
		view_matrix_t inverse;

		if( width <= 0.0f || height <= 0.0f || !invert( matrix, inverse ) )
			return false;

		// the screen point back to device coordinates, on the near (0) and far (1) planes.
		const float ndc_x = x / width * 2.0f - 1.0f;
		const float ndc_y = 1.0f - y / height * 2.0f;
		float       near_point[ 4 ], far_point[ 4 ];
		transform( inverse, ndc_x, ndc_y, 0.0f, 1.0f, near_point );
		transform( inverse, ndc_x, ndc_y, 1.0f, 1.0f, far_point );

		if( std::fabs( near_point[ 3 ] ) < 1e-9f || std::fabs( far_point[ 3 ] ) < 1e-9f )
			return false;

		origin = { near_point[ 0 ] / near_point[ 3 ], near_point[ 1 ] / near_point[ 3 ],
		           near_point[ 2 ] / near_point[ 3 ] };
		const vector_t far_world{ far_point[ 0 ] / far_point[ 3 ], far_point[ 1 ] / far_point[ 3 ],
		                          far_point[ 2 ] / far_point[ 3 ] };
		direction = { far_world.m_x - origin.m_x, far_world.m_y - origin.m_y, far_world.m_z - origin.m_z };

		const float length =
		    std::sqrt( direction.m_x * direction.m_x + direction.m_y * direction.m_y + direction.m_z * direction.m_z );
		if( length < 1e-9f )
			return false;

		direction = { direction.m_x / length, direction.m_y / length, direction.m_z / length };
		return true;
	}
}
