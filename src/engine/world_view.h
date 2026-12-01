#pragma once

#include "game_state.h"

// projecting between the world and the screen with the engine's
// world-to-screen matrix (IVEngineClient::WorldToScreenMatrix, #91). Pure
// maths: the tests check it with a known matrix.
namespace p2sr {
	// a 4x4 matrix in the engine's VMatrix order: rows, applied to (x, y, z, 1).
	struct view_matrix_t {
		float m[ 4 ][ 4 ];
	};

	// the screen point (pixels, origin top left) of a world point; false when
	// it is behind the camera.
	bool world_to_screen( const view_matrix_t& matrix, const vector_t& point, float width, float height, float& x, float& y ) noexcept;

	// the same with its depth: how far in front of the camera the point is,
	// along the view (the clip w; units with the engine's perspective).
	bool world_to_screen( const view_matrix_t& matrix, const vector_t& point, float width, float height, float& x, float& y, float& depth ) noexcept;

	// pixels per unit across the view at depth 1: a length across the view
	// at depth d is length * pixel_scale / d pixels long on the screen.
	float pixel_scale( const view_matrix_t& matrix, float width, float height ) noexcept;

	// a world segment on the screen, cut where it passes behind the camera;
	// false when all of it is behind.
	bool segment_to_screen( const view_matrix_t& matrix, const vector_t& from, const vector_t& to, float width, float height, float& x0, float& y0, float& x1, float& y1 ) noexcept;

	// the world ray under a screen point: origin on the near plane, direction
	// normalized toward the far plane. false for a matrix that can't be
	// inverted.
	bool screen_ray( const view_matrix_t& matrix, float x, float y, float width, float height, vector_t& origin, vector_t& direction ) noexcept;

	// the inverse of matrix; false when it is singular.
	bool invert( const view_matrix_t& matrix, view_matrix_t& out ) noexcept;
}
