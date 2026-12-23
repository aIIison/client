#pragma once

#include "game_state.h"

#include <cstddef>

// projecting between the world and the screen with the engine's world-to-screen matrix
// (IVEngineClient::WorldToScreenMatrix). pure maths: the tests check it with a known matrix.
namespace p2sr {
	// a 4x4 matrix in the engine's VMatrix order: rows, applied to (x, y, z, 1).
	struct view_matrix_t {
		float m[ 4 ][ 4 ];
	};

	// a point on the screen, in pixels from the top left, and its depth: how far in front of the camera it is, along
	// the view (the clip w; units with the engine's perspective).
	struct screen_point_t {
		float m_x;
		float m_y;
		float m_w;
	};

	// where a world point is on the screen; false when it is behind the camera.
	bool world_to_screen( const view_matrix_t& matrix, const vector_t& point, float width, float height,
	                      screen_point_t& on_screen ) noexcept;
	bool world_to_screen( const view_matrix_t& matrix, const vector_t& point, float width, float height, float& x,
	                      float& y ) noexcept;

	// pixels per unit across the view at depth 1: a length across the view at depth d is length * pixel_scale / d
	// pixels long on the screen.
	float pixel_scale( const view_matrix_t& matrix, float width, float height ) noexcept;

	// a world segment on the screen, cut where it passes nearer than the depth near; false when all of it is nearer.
	bool segment_to_screen( const view_matrix_t& matrix, const vector_t& from, const vector_t& to, float width,
	                        float height, float near, screen_point_t& a, screen_point_t& b ) noexcept;

	inline constexpr std::size_t max_polygon{ 4 };

	// a convex world polygon of up to max_polygon points on the screen, cut the same way. how many points are left of
	// it: up to one more than it had, 0 when all of it is nearer.
	std::size_t polygon_to_screen( const view_matrix_t& matrix, const vector_t* points, std::size_t count, float width,
	                               float height, float near, screen_point_t ( &out )[ max_polygon + 1 ] ) noexcept;

	// how the view's depth buffer holds a point at depth w: the projection's depth row is a * w + b, so the
	// buffer keeps a + b / w (0 at the near plane, 1 at the far one).
	struct depth_map_t {
		float m_a;
		float m_b;
	};

	depth_map_t depth_mapping( const view_matrix_t& matrix ) noexcept;

	// the near plane's depth (the nearest the view draws); 1 when the matrix has no perspective depth.
	float near_depth( const depth_map_t& map ) noexcept;

	// where the camera is; false for a matrix that can't be inverted.
	bool camera_position( const view_matrix_t& matrix, vector_t& position ) noexcept;

	// where the camera is, and where it looks as the engine's angles: pitch (down is positive), yaw and no roll, in
	// degrees. false for a matrix that can't be inverted.
	bool view_from_matrix( const view_matrix_t& matrix, vector_t& position, vector_t& angles ) noexcept;

	// the world ray under a screen point: its origin on the near plane, its direction toward the far plane and of unit
	// length. false for a matrix that can't be inverted.
	bool screen_ray( const view_matrix_t& matrix, float x, float y, float width, float height, vector_t& origin,
	                 vector_t& direction ) noexcept;

	// the inverse of matrix; false when it is singular.
	bool invert( const view_matrix_t& matrix, view_matrix_t& out ) noexcept;
}
