#include "portal_spots.h"

#include "run_path.h"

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
			constexpr float radians = 0.017453292519943295f;
			const float     pitch = angles.m_x * radians, yaw = angles.m_y * radians;
			const float     cp = std::cos( pitch ), sp = std::sin( pitch ), cy = std::cos( yaw ), sy = std::sin( yaw );

			return { { cp * cy, cp * sy, -sp }, { -sy, cy, 0.0f }, { sp * cy, sp * sy, cp } };
		}

		float dot( const vector_t& one, const vector_t& other ) noexcept {
			return one.m_x * other.m_x + one.m_y * other.m_y + one.m_z * other.m_z;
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
		       std::fabs( dot( away, axes.m_left ) ) < portal_width &&
		       std::fabs( dot( away, axes.m_up ) ) < portal_height;
	}

	std::array< vector_t, 9 > portal_spots( const vector_t& place, const vector_t& angles ) noexcept {
		// a unit in from its edges.
		constexpr float           across{ portal_width * 0.5f - 1.0f }, up{ portal_height * 0.5f - 1.0f };
		const view_basis_t        axes = view_basis( angles );
		std::array< vector_t, 9 > spots{ };

		// three rows of three, from one corner to the other.
		for( std::size_t index = 0; index < spots.size( ); ++index ) {
			const float    column = static_cast< float >( index % 3 ) - 1.0f;
			const float    row    = static_cast< float >( index / 3 ) - 1.0f;
			const vector_t aside  = offset_by( place, axes.m_left, across * column );

			spots[ index ] = offset_by( aside, axes.m_up, up * row );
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
	}

	bool place_clear( const demos::gate_t& gate, const std::vector< vector_t >& live,
	                  const std::function< bool( const vector_t& ) >& usable, vector_t& place ) {
		// a unit apart, so that rounding makes none of them touch.
		constexpr float    apart_by{ 1.0f };
		const view_basis_t axes = view_basis( gate.m_angles );

		// on a floor or a ceiling the other is turned any way.
		const bool          flat   = std::fabs( axes.m_forward.m_z ) >= 0.99f;
		const float         turned = std::hypot( portal_width, portal_height ) * 0.5f;
		const float         wide   = flat ? portal_width * 0.5f + turned : portal_width;
		const float         high   = flat ? portal_height * 0.5f + turned : portal_height;
		const portal_room_t room{ live, axes, wide, high };

		// is the run's own place free?
		place = gate.m_position;

		if( room.clear( place ) )
			return true;

		// else the nearest place right beside, over or under one of them.
		float best{ -1.0f };

		for( const vector_t& one : live ) {
			if( !serves( gate, one ) )
				continue;

			const vector_t away = away_from( gate, one );

			for( const float side : { -1.0f, 1.0f } ) {
				for( const bool across : { true, false } ) {
					const vector_t& axis = across ? axes.m_left : axes.m_up;
					const float     move = dot( away, axis ) + side * ( ( across ? wide : high ) + apart_by );
					const vector_t  at   = offset_by( gate.m_position, axis, move );

					const bool nearer = best < 0.0f || std::fabs( move ) < best;

					if( nearer && room.clear( at ) && usable( at ) ) {
						best  = std::fabs( move );
						place = at;
					}
				}
			}
		}

		return best >= 0.0f;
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
		if( slope > 0.01f || std::fabs( dot( away, axes.m_up ) ) >= portal_height )
			return false;

		const float along = dot( away, axes.m_left );
		shift             = { axes.m_left.m_x * along, axes.m_left.m_y * along, 0.0f };

		return true;
	}
}
