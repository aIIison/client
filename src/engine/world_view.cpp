#include "world_view.h"

#include <cmath>

namespace p2sr {
	namespace {
		// a point in clip coordinates: x, y, z, w.
		using clip_t = float[ 4 ];

		// (x, y, z, w) of matrix times (point, 1).
		void transform( const view_matrix_t& matrix, float x, float y, float z, float w, float out[ 4 ] ) noexcept {
			for( int row = 0; row < 4; ++row )
				out[ row ] = matrix.m[ row ][ 0 ] * x + matrix.m[ row ][ 1 ] * y + matrix.m[ row ][ 2 ] * z + matrix.m[ row ][ 3 ] * w;
		}
	}

	bool world_to_screen( const view_matrix_t& matrix, const vector_t& point, float width, float height, float& x, float& y ) noexcept {
		float depth;
		return world_to_screen( matrix, point, width, height, x, y, depth );
	}

	bool world_to_screen( const view_matrix_t& matrix, const vector_t& point, float width, float height, float& x, float& y, float& depth ) noexcept {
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
			return std::sqrt( matrix.m[ row ][ 0 ] * matrix.m[ row ][ 0 ] + matrix.m[ row ][ 1 ] * matrix.m[ row ][ 1 ] + matrix.m[ row ][ 2 ] * matrix.m[ row ][ 2 ] );
		};
		return 0.25f * ( length( 0 ) * width + length( 1 ) * height );
	}

	bool segment_to_screen( const view_matrix_t& matrix, const vector_t& from, const vector_t& to, float width, float height, float& x0, float& y0, float& x1, float& y1 ) noexcept {
		constexpr float near_w{ 0.001f };
		clip_t          a, b;
		transform( matrix, from.m_x, from.m_y, from.m_z, 1.0f, a );
		transform( matrix, to.m_x, to.m_y, to.m_z, 1.0f, b );
		if( a[ 3 ] < near_w && b[ 3 ] < near_w )
			return false;

		// clip coordinates are linear along the segment: move the end behind
		// the camera to where w reaches the near limit.
		const auto cut = [ & ]( clip_t& behind, const clip_t& front ) {
			const float t = ( near_w - behind[ 3 ] ) / ( front[ 3 ] - behind[ 3 ] );
			for( int index = 0; index < 4; ++index )
				behind[ index ] += ( front[ index ] - behind[ index ] ) * t;
		};
		if( a[ 3 ] < near_w )
			cut( a, b );
		else if( b[ 3 ] < near_w )
			cut( b, a );

		x0 = ( 0.5f + 0.5f * a[ 0 ] / a[ 3 ] ) * width;
		y0 = ( 0.5f - 0.5f * a[ 1 ] / a[ 3 ] ) * height;
		x1 = ( 0.5f + 0.5f * b[ 0 ] / b[ 3 ] ) * width;
		y1 = ( 0.5f - 0.5f * b[ 1 ] / b[ 3 ] ) * height;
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

	bool screen_ray( const view_matrix_t& matrix, float x, float y, float width, float height, vector_t& origin, vector_t& direction ) noexcept {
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

		origin = { near_point[ 0 ] / near_point[ 3 ], near_point[ 1 ] / near_point[ 3 ], near_point[ 2 ] / near_point[ 3 ] };
		const vector_t far_world{ far_point[ 0 ] / far_point[ 3 ], far_point[ 1 ] / far_point[ 3 ], far_point[ 2 ] / far_point[ 3 ] };
		direction          = { far_world.m_x - origin.m_x, far_world.m_y - origin.m_y, far_world.m_z - origin.m_z };
		const float length = std::sqrt( direction.m_x * direction.m_x + direction.m_y * direction.m_y + direction.m_z * direction.m_z );
		if( length < 1e-9f )
			return false;
		direction = { direction.m_x / length, direction.m_y / length, direction.m_z / length };
		return true;
	}
}
