#pragma once

#include "math_types.h"

#include <array>

// whether a camera's view and another volume can overlap, computed without the renderer.
namespace p2sr::frustum {

	// the eight corners of a volume. a corner's index has bit 0 for x, bit 1 for y and bit 2 for z (near or far).
	using frustum_t = std::array< vec3_t, 8 >;

	// a camera, as the engine's view setup has it.
	struct camera_view_t {
		vec3_t m_origin;
		vec3_t m_angles;
		float  m_near_z{ };
		float  m_far_z{ };
		float  m_fov{ };
		float  m_aspect_ratio{ };
	};

	// the camera's view as a convex volume in the world; false when its values make none.
	bool camera_frustum( const camera_view_t& view, frustum_t& output ) noexcept;

	// an axis-aligned box, to test against a frustum with frusta_intersect.
	frustum_t box( const vec3_t& minimum, const vec3_t& maximum ) noexcept;

	// whether two convex volumes touch, or come within a small margin of it.
	bool frusta_intersect( const frustum_t& left, const frustum_t& right ) noexcept;

}
