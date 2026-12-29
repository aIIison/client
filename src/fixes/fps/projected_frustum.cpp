#include "projected_frustum.h"

#include "maths.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>

namespace p2sr::frustum {

	namespace {
		using edge_t = std::array< std::size_t, 2 >;
		using face_t = std::array< std::size_t, 3 >;

		// the corners at both ends of each edge.
		constexpr std::array< edge_t, 12 > frustum_edges{ {
		    { 0, 1 },
		    { 0, 2 },
		    { 1, 3 },
		    { 2, 3 },
		    { 4, 5 },
		    { 4, 6 },
		    { 5, 7 },
		    { 6, 7 },
		    { 0, 4 },
		    { 1, 5 },
		    { 2, 6 },
		    { 3, 7 },
		} };

		// three corners of each face, enough for its normal.
		constexpr std::array< face_t, 6 > frustum_faces{ {
		    { 0, 2, 3 },
		    { 4, 5, 7 },
		    { 0, 4, 6 },
		    { 1, 3, 7 },
		    { 0, 1, 5 },
		    { 2, 6, 7 },
		} };

		// an axis shorter than this (squared) has no direction to test along.
		constexpr float axis_epsilon{ 1.0e-8f };

		// volumes closer than this, in units, count as touching.
		constexpr float separation_margin{ 0.25f };

		// a volume's extent along an axis.
		struct extent_t {
			float m_min{ ( std::numeric_limits< float >::max )( ) };
			float m_max{ ( std::numeric_limits< float >::lowest )( ) };
		};

		extent_t extent_along( const frustum_t& volume, const vec3_t& axis ) noexcept {
			extent_t extent{ };

			for( const vec3_t& corner : volume ) {
				const float projection = corner.dot( axis );

				extent.m_min = std::min( extent.m_min, projection );
				extent.m_max = std::max( extent.m_max, projection );
			}

			return extent;
		}

		bool separated_on_axis( const frustum_t& left, const frustum_t& right, vec3_t axis ) noexcept {
			// an axis without a direction separates nothing.
			const float length_squared = axis.dot( axis );
			if( !std::isfinite( length_squared ) || length_squared < axis_epsilon )
				return false;

			axis = axis * ( 1.0f / std::sqrt( length_squared ) );

			// is there a gap between the two along it?
			const extent_t left_extent  = extent_along( left, axis );
			const extent_t right_extent = extent_along( right, axis );

			return left_extent.m_max + separation_margin < right_extent.m_min ||
			       right_extent.m_max + separation_margin < left_extent.m_min;
		}

		vec3_t face_normal( const frustum_t& volume, const face_t& face ) noexcept {
			const vec3_t& corner = volume[ face[ 0 ] ];
			return ( volume[ face[ 1 ] ] - corner ).cross( volume[ face[ 2 ] ] - corner );
		}

		vec3_t edge_direction( const frustum_t& volume, const edge_t& edge ) noexcept {
			return volume[ edge[ 1 ] ] - volume[ edge[ 0 ] ];
		}

		// a camera whose values make a finite perspective view.
		bool usable( const camera_view_t& view ) noexcept {
			if( !view.m_origin.finite( ) || !view.m_angles.finite( ) )
				return false;

			if( !std::isfinite( view.m_near_z ) || !std::isfinite( view.m_far_z ) )
				return false;

			if( !std::isfinite( view.m_fov ) || !std::isfinite( view.m_aspect_ratio ) )
				return false;

			if( view.m_near_z <= 0.0f || view.m_far_z <= view.m_near_z )
				return false;

			return view.m_fov > 0.0f && view.m_fov < 179.0f && view.m_aspect_ratio > 0.0f;
		}
	}

	bool camera_frustum( const camera_view_t& view, frustum_t& output ) noexcept {
		if( !usable( view ) )
			return false;

		// how the camera is turned; remote views have roll too.
		const float pitch        = view.m_angles.x * pi / 180.0f;
		const float yaw          = view.m_angles.y * pi / 180.0f;
		const float roll         = view.m_angles.z * pi / 180.0f;
		const float sine_pitch   = std::sin( pitch );
		const float cosine_pitch = std::cos( pitch );
		const float sine_yaw     = std::sin( yaw );
		const float cosine_yaw   = std::cos( yaw );
		const float sine_roll    = std::sin( roll );
		const float cosine_roll  = std::cos( roll );

		// its directions, as Source's AngleVectors gives them.
		const vec3_t forward{
		    cosine_pitch * cosine_yaw,
		    cosine_pitch * sine_yaw,
		    -sine_pitch,
		};

		const vec3_t right{
		    -sine_roll * sine_pitch * cosine_yaw + cosine_roll * sine_yaw,
		    -sine_roll * sine_pitch * sine_yaw - cosine_roll * cosine_yaw,
		    -sine_roll * cosine_pitch,
		};

		const vec3_t up{
		    cosine_roll * sine_pitch * cosine_yaw + sine_roll * sine_yaw,
		    cosine_roll * sine_pitch * sine_yaw - sine_roll * cosine_yaw,
		    cosine_roll * cosine_pitch,
		};

		// how far the view opens to each side, per unit of distance.
		const float tangent_x = std::tan( view.m_fov * pi / 360.0f );
		const float tangent_y = tangent_x / view.m_aspect_ratio;
		if( !std::isfinite( tangent_x ) || !std::isfinite( tangent_y ) )
			return false;

		// the four corners of the near plane, then the far plane's.
		for( std::size_t z_index = 0; z_index < 2; ++z_index ) {
			const float  distance = z_index == 0 ? view.m_near_z : view.m_far_z;
			const vec3_t center   = view.m_origin + forward * distance;

			for( std::size_t y_index = 0; y_index < 2; ++y_index ) {
				const float y_scale = y_index == 0 ? -distance * tangent_y : distance * tangent_y;

				// left to right in each row.
				for( std::size_t x_index = 0; x_index < 2; ++x_index ) {
					const float x_scale = x_index == 0 ? -distance * tangent_x : distance * tangent_x;

					output[ z_index * 4 + y_index * 2 + x_index ] = center + right * x_scale + up * y_scale;
				}
			}
		}

		return true;
	}

	frustum_t box( const vec3_t& minimum, const vec3_t& maximum ) noexcept {
		frustum_t output{ };

		for( std::size_t index = 0; index < output.size( ); ++index ) {
			vec3_t& corner = output[ index ];

			corner.x = ( index & 1 ) ? maximum.x : minimum.x;
			corner.y = ( index & 2 ) ? maximum.y : minimum.y;
			corner.z = ( index & 4 ) ? maximum.z : minimum.z;
		}

		return output;
	}

	// two convex volumes are apart exactly when one of these axes separates them: a face normal of either, or the
	// cross product of an edge of each.
	bool frusta_intersect( const frustum_t& left, const frustum_t& right ) noexcept {
		// the faces of the left one.
		for( const face_t& face : frustum_faces )
			if( separated_on_axis( left, right, face_normal( left, face ) ) )
				return false;

		// the faces of the right one.
		for( const face_t& face : frustum_faces )
			if( separated_on_axis( left, right, face_normal( right, face ) ) )
				return false;

		// every pair of edges.
		for( const edge_t& left_edge : frustum_edges ) {
			const vec3_t left_direction = edge_direction( left, left_edge );

			for( const edge_t& right_edge : frustum_edges ) {
				const vec3_t axis = left_direction.cross( edge_direction( right, right_edge ) );
				if( separated_on_axis( left, right, axis ) )
					return false;
			}
		}

		return true;
	}

}
