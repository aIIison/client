#include "portal_spots.h"

#include "maths.h"
#include "run_path.h"
#include "server/entities.h"
#include "vector_maths.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

// portals as surfaces: whether one of ours serves for one of the run's, how far
// beside it stands, and where another can be placed.
namespace p2sr::recorded_partner {
	namespace {
		// a unit forward, to the left and up from a view.
		struct view_basis_t {
			vector_t m_forward;
			vector_t m_left;
			vector_t m_up;
		};

		// a view's axes from its pitch and yaw (no roll).
		view_basis_t view_basis( const vector_t& angles ) noexcept {
			const float pitch     = angles.m_x * radians_per_degree;
			const float cos_pitch = std::cos( pitch );
			const float sin_pitch = std::sin( pitch );

			const float yaw     = angles.m_y * radians_per_degree;
			const float cos_yaw = std::cos( yaw );
			const float sin_yaw = std::sin( yaw );

			return { { cos_pitch * cos_yaw, cos_pitch * sin_yaw, -sin_pitch },
			         { -sin_yaw, cos_yaw, 0.0f },
			         { sin_pitch * cos_yaw, sin_pitch * sin_yaw, cos_pitch } };
		}

		// from a gate's middle to a place.
		vector_t away_from( const demos::gate_t& gate, const vector_t& position ) noexcept {
			return { position.m_x - gate.m_position.m_x, position.m_y - gate.m_position.m_y,
			         position.m_z - gate.m_position.m_z };
		}
	}

	std::int32_t portal_owner( robot_t robot ) noexcept {
		switch( robot ) {
		case robot_t::blue:
			return 1;
		case robot_t::orange:
			return 2;
		default:
			return 0;
		}
	}

	vector_t forward_of( const vector_t& angles ) noexcept {
		return view_basis( angles ).m_forward;
	}

	bool serves( const demos::gate_t& gate, const vector_t& position ) noexcept {
		const view_basis_t axes = view_basis( gate.m_angles );
		const vector_t     away = away_from( gate, position );

		return std::fabs( dot( away, axes.m_forward ) ) <= portal_surface_reach &&
		       std::fabs( dot( away, axes.m_left ) ) < sdk::portal_width &&
		       std::fabs( dot( away, axes.m_up ) ) < sdk::portal_height;
	}

	std::array< vector_t, 9 > portal_spots( const vector_t& place, const vector_t& angles ) noexcept {
		// a unit in from its edges.
		constexpr float half_width{ sdk::portal_width * 0.5f - 1.0f };
		constexpr float half_height{ sdk::portal_height * 0.5f - 1.0f };

		const view_basis_t        axes = view_basis( angles );
		std::array< vector_t, 9 > spots{ };

		// three rows of three, from one corner to the other.
		for( std::size_t index = 0; index < spots.size( ); ++index ) {
			const float    column = static_cast< float >( index % 3 ) - 1.0f;
			const float    row    = static_cast< float >( index / 3 ) - 1.0f;
			const vector_t aside  = offset_by( place, axes.m_left, half_width * column );

			spots[ index ] = offset_by( aside, axes.m_up, half_height * row );
		}

		return spots;
	}

	namespace {
		// the portals up, and how near a surface's own axes one more may come to them.
		struct portal_room_t {
			const std::vector< vector_t >& m_live;
			const view_basis_t&            m_axes;
			float                          m_wide;
			float                          m_high;

			bool touches( const vector_t& one, const vector_t& at ) const noexcept {
				const vector_t away = offset_by( one, at, -1.0f );

				return std::fabs( dot( away, m_axes.m_forward ) ) <= portal_surface_reach &&
				       std::fabs( dot( away, m_axes.m_left ) ) < m_wide &&
				       std::fabs( dot( away, m_axes.m_up ) ) < m_high;
			}

			bool clear( const vector_t& at ) const noexcept {
				return std::none_of( m_live.begin( ), m_live.end( ),
				                     [ & ]( const vector_t& one ) { return touches( one, at ); } );
			}
		};

		portal_room_t room_among( const std::vector< vector_t >& live, const view_basis_t& axes ) noexcept {
			// on a floor or a ceiling the other is turned any way.
			const bool  flat   = std::fabs( axes.m_forward.m_z ) >= 0.99f;
			const float turned = std::hypot( sdk::portal_width, sdk::portal_height ) * 0.5f;

			return { live, axes, flat ? sdk::portal_width * 0.5f + turned : sdk::portal_width,
			         flat ? sdk::portal_height * 0.5f + turned : sdk::portal_height };
		}

		// goes over the places on the run's portal's surface and keeps the nearest one that is free.
		struct nearest_free_t {
			const demos::gate_t& m_gate;
			const portal_room_t& m_room;
			usable_fn_t          m_usable;
			void*                m_context;
			float                m_moved{ -1.0f };  // how far from the run's place; negative for none
			vector_t             m_place{ };

			// the place that far from the run's along one of the surface's axes.
			void consider( const vector_t& axis, float move ) {
				const vector_t at     = offset_by( m_gate.m_position, axis, move );
				const bool     nearer = m_moved < 0.0f || std::fabs( move ) < m_moved;

				if( nearer && m_room.clear( at ) && m_usable( m_context, at ) ) {
					m_moved = std::fabs( move );
					m_place = at;
				}
			}
		};
	}

	bool place_free( const demos::gate_t& gate, const std::vector< vector_t >& live ) noexcept {
		const view_basis_t axes = view_basis( gate.m_angles );

		return room_among( live, axes ).clear( gate.m_position );
	}

	bool place_clear( const demos::gate_t& gate, const std::vector< vector_t >& live, usable_fn_t usable, void* context,
	                  vector_t& place ) {
		// a unit apart, so that rounding makes none of them touch.
		constexpr float     apart_by{ 1.0f };
		const view_basis_t  axes = view_basis( gate.m_angles );
		const portal_room_t room = room_among( live, axes );

		// is the run's own place free?
		place = gate.m_position;

		if( room.clear( place ) )
			return true;

		// else the nearest place right beside, over or under one of them.
		nearest_free_t nearest{ gate, room, usable, context };

		for( const vector_t& one : live ) {
			if( !serves( gate, one ) )
				continue;

			const vector_t away = away_from( gate, one );

			for( const float side : { -1.0f, 1.0f } ) {
				nearest.consider( axes.m_left, dot( away, axes.m_left ) + side * ( room.m_wide + apart_by ) );
				nearest.consider( axes.m_up, dot( away, axes.m_up ) + side * ( room.m_high + apart_by ) );
			}
		}

		if( nearest.m_moved < 0.0f )
			return false;

		place = nearest.m_place;
		return true;
	}

	bool portal_shift( const demos::gate_t& gate, const vector_t& position, vector_t& shift ) noexcept {
		shift = { };

		if( serves( gate, position ) )
			return true;

		const view_basis_t axes  = view_basis( gate.m_angles );
		const vector_t     away  = away_from( gate, position );
		const float        slope = std::fabs( axes.m_forward.m_z );

		// is it on the same surface?
		if( std::fabs( dot( away, axes.m_forward ) ) > portal_surface_reach )
			return false;

		// on a floor or a ceiling, any way across it.
		if( slope >= 0.99f ) {
			shift = { away.m_x, away.m_y, 0.0f };
			return true;
		}

		// on a wall, only along it.
		if( slope > 0.01f || std::fabs( dot( away, axes.m_up ) ) >= sdk::portal_height )
			return false;

		const float along = dot( away, axes.m_left );
		shift             = { axes.m_left.m_x * along, axes.m_left.m_y * along, 0.0f };

		return true;
	}
}
