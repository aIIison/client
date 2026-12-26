#include "run_path.h"

#include "maths.h"
#include "run_demo.h"

#include <algorithm>
#include <cmath>

// where the run's player was, looked and pressed at any tick, between its ticks too, and where a player of
// ours is placed for it.
namespace p2sr::recorded_partner {
	// -- views --

	float view_apart( const vector_t& one, const vector_t& other ) noexcept {
		const float pitch = std::fabs( one.m_x - other.m_x );
		const float yaw   = std::fabs( std::remainder( one.m_y - other.m_y, 360.0f ) );

		return std::max( pitch, yaw );
	}

	vector_t facing( const vector_t& from, const vector_t& to ) noexcept {
		const float x = to.m_x - from.m_x;
		const float y = to.m_y - from.m_y;
		const float z = to.m_z - from.m_z;

		return { -std::atan2( z, std::sqrt( x * x + y * y ) ) * degrees_per_radian,
		         std::atan2( y, x ) * degrees_per_radian, 0.0f };
	}

	vector_t turned_toward( const vector_t& from, const vector_t& to, float most ) noexcept {
		const float pitch = std::clamp( to.m_x - from.m_x, -most, most );
		const float yaw   = std::clamp( std::remainder( to.m_y - from.m_y, 360.0f ), -most, most );

		return { from.m_x + pitch, std::remainder( from.m_y + yaw, 360.0f ), from.m_z };
	}

	vector_t view_between( const vector_t& from, const vector_t& to, float part ) noexcept {
		const float yaw = std::remainder( to.m_y - from.m_y, 360.0f );
		return { from.m_x + ( to.m_x - from.m_x ) * part, from.m_y + yaw * part,
		         from.m_z + ( to.m_z - from.m_z ) * part };
	}

	namespace {
		// the velocity of the step between two moments.
		vector_t step_velocity( const demos::demo_moment_t& from, const demos::demo_moment_t& to ) noexcept {
			const float per_second = ticks_per_second / static_cast< float >( to.m_tick - from.m_tick );

			return { ( to.m_position.m_x - from.m_position.m_x ) * per_second,
			         ( to.m_position.m_y - from.m_position.m_y ) * per_second,
			         ( to.m_position.m_z - from.m_position.m_z ) * per_second };
		}
	}

	std::int32_t run_tick_for( std::int32_t server_tick, std::int32_t start_tick, std::int32_t run_start ) noexcept {
		return run_start + ( server_tick - start_tick );
	}

	// -- where the run was --

	bool drawn_step( const demos::demo_moment_t& from, const demos::demo_moment_t& to ) noexcept {
		const std::int32_t ticks = to.m_tick - from.m_tick;

		if( ticks <= 0 || ticks > max_moment_gap || to.m_portal )
			return false;

		// no faster than a player can move.
		return apart( to.m_position, from.m_position ) * ticks_per_second <
		       fastest_player * static_cast< float >( ticks );
	}

	vector_t moment_velocity( const std::vector< demos::demo_moment_t >& moments, std::size_t index ) noexcept {
		const demos::demo_moment_t& moment = moments[ index ];
		const bool                  before = index > 0 && drawn_step( moments[ index - 1 ], moment );
		const bool                  after  = index + 1 < moments.size( ) && drawn_step( moment, moments[ index + 1 ] );

		if( before && after )
			return step_velocity( moments[ index - 1 ], moments[ index + 1 ] );

		if( after )
			return step_velocity( moment, moments[ index + 1 ] );

		if( before )
			return step_velocity( moments[ index - 1 ], moment );

		return moment.m_velocity;
	}

	namespace {
		// how much each end's place and velocity count at a point of the curve between two moments.
		struct curve_t {
			float m_from;
			float m_start;
			float m_to;
			float m_end;
		};

		// one axis of that point, no further than either end.
		float on_curve( const curve_t& curve, float from, float start, float to, float end ) noexcept {
			const float place = from * curve.m_from + start * curve.m_start + to * curve.m_to + end * curve.m_end;

			return std::clamp( place, std::min( from, to ), std::max( from, to ) );
		}
	}

	bool path_at( const std::vector< demos::demo_moment_t >& moments, std::int32_t tick, path_t& path ) noexcept {
		if( moments.empty( ) )
			return false;

		const auto after = std::upper_bound(
		    moments.begin( ), moments.end( ), tick,
		    []( std::int32_t wanted, const demos::demo_moment_t& moment ) { return wanted < moment.m_tick; } );

		// before the first moment, or after the last.
		if( after == moments.begin( ) || after == moments.end( ) ) {
			const demos::demo_moment_t& moment = after == moments.begin( ) ? moments.front( ) : moments.back( );
			path                               = { moment.m_position, moment.m_velocity, moment.m_angles, false };
			return true;
		}

		// the moments' ticks differ: after is the first past tick.
		const auto                  index = static_cast< std::size_t >( after - moments.begin( ) ) - 1;
		const demos::demo_moment_t& from  = moments[ index ];
		const demos::demo_moment_t& to    = *after;
		const vector_t              start = moment_velocity( moments, index );

		path = { from.m_position, start, from.m_angles, false };

		// nothing was sent in between.
		if( to.m_tick - from.m_tick > max_moment_gap )
			return true;

		const bool portal = !drawn_step( from, to );
		path.m_portal     = portal;

		if( tick == from.m_tick )
			return true;

		// how far on is it, as a part of the step and in seconds?
		const vector_t end    = moment_velocity( moments, index + 1 );
		const float    ticks  = static_cast< float >( to.m_tick - from.m_tick );
		const float    part   = static_cast< float >( tick - from.m_tick ) / ticks;
		const float    span   = ticks / ticks_per_second;
		const float    passed = static_cast< float >( tick - from.m_tick ) / ticks_per_second;

		if( portal ) {
			// through a portal: the near side's velocity up to half the step.
			if( part < 0.5f ) {
				path.m_position = offset_by( from.m_position, start, passed );
				return true;
			}

			// then the far side's, back from where it came out.
			const float left = span - passed;
			path.m_position  = offset_by( to.m_position, end, -left );
			path.m_velocity  = end;
			return true;
		}

		// a cubic through both moments with both velocities (Hermite), on each axis no further than either: past
		// one that stopped at a wall or a floor it would go into it, and what carries the player is held up and
		// crushes them (Gel Maze's orange at 1084).
		const float two   = part * part;
		const float three = two * part;

		curve_t curve{ };
		curve.m_from  = 2.0f * three - 3.0f * two + 1.0f;
		curve.m_start = ( three - 2.0f * two + part ) * span;
		curve.m_to    = -2.0f * three + 3.0f * two;
		curve.m_end   = ( three - two ) * span;

		path.m_position = { on_curve( curve, from.m_position.m_x, start.m_x, to.m_position.m_x, end.m_x ),
		                    on_curve( curve, from.m_position.m_y, start.m_y, to.m_position.m_y, end.m_y ),
		                    on_curve( curve, from.m_position.m_z, start.m_z, to.m_position.m_z, end.m_z ) };
		path.m_velocity = { start.m_x + ( end.m_x - start.m_x ) * part, start.m_y + ( end.m_y - start.m_y ) * part,
		                    start.m_z + ( end.m_z - start.m_z ) * part };

		return true;
	}

	bool path_at( const std::vector< demos::demo_moment_t >& moments, double tick, path_t& path ) noexcept {
		const auto whole = static_cast< std::int32_t >( std::floor( tick ) );
		path_t     next{ };

		if( !path_at( moments, whole, path ) )
			return false;

		if( path.m_portal || !path_at( moments, whole + 1, next ) )
			return true;

		const auto part = static_cast< float >( tick - static_cast< double >( whole ) );
		path.m_position = { path.m_position.m_x + ( next.m_position.m_x - path.m_position.m_x ) * part,
		                    path.m_position.m_y + ( next.m_position.m_y - path.m_position.m_y ) * part,
		                    path.m_position.m_z + ( next.m_position.m_z - path.m_position.m_z ) * part };

		return true;
	}

	void give_rise( path_t& path, const path_t& before ) noexcept {
		const float rise = ( path.m_position.m_z - before.m_position.m_z ) * ticks_per_second;

		if( !path.m_portal && rise > path.m_velocity.m_z && rise < jump_reach * ticks_per_second )
			path.m_velocity.m_z = rise;
	}

	// -- placing a player --

	namespace {
		// how far two players are in each other on each axis; none unless on all.
		struct overlap_t {
			float m_x;
			float m_y;
			float m_z;
			bool  m_any;
		};

		overlap_t overlap_of( const vector_t& position, float height, const player_state_t& other ) noexcept {
			const vector_t& them         = other.m_position;
			const float     their_height = other.m_ducked ? ducked_height : player_height;
			overlap_t       in{ };

			in.m_x = player_width - std::fabs( position.m_x - them.m_x );
			in.m_y = player_width - std::fabs( position.m_y - them.m_y );
			in.m_z = std::min( position.m_z + height, them.m_z + their_height ) - std::max( position.m_z, them.m_z );

			const bool across = in.m_x > 0.0f && in.m_y > 0.0f;
			in.m_any          = other.m_known && across && in.m_z > 0.0f;

			return in;
		}

		// a hair more than in them, as the game's movement keeps off what it
		// runs into.
		constexpr float gap = 0.05f;

		float away_from( float position, float them, float distance ) noexcept {
			return position + ( position >= them ? distance : -distance );
		}
	}

	vector_t clear_of( const vector_t& position, bool ducked, const player_state_t& other ) noexcept {
		const float     own = ducked ? ducked_height : player_height;
		const overlap_t in  = overlap_of( position, own, other );
		vector_t        out = position;

		if( !in.m_any )
			return out;

		const vector_t& them = other.m_position;

		// the shortest way out: across, or up or down.
		if( in.m_x <= in.m_y && in.m_x <= in.m_z )
			out.m_x = away_from( out.m_x, them.m_x, in.m_x + gap );
		else if( in.m_y <= in.m_z )
			out.m_y = away_from( out.m_y, them.m_y, in.m_y + gap );
		else {
			const float theirs = other.m_ducked ? ducked_height : player_height;
			const bool  over   = position.m_z + 0.5f * own >= them.m_z + 0.5f * theirs;

			out.m_z += ( over ? 1.0f : -1.0f ) * ( in.m_z + gap );
		}

		return out;
	}

	vector_t beside( const vector_t& position, bool ducked, const player_state_t& other ) noexcept {
		const overlap_t in  = overlap_of( position, ducked ? ducked_height : player_height, other );
		vector_t        out = position;

		const float least = std::min( in.m_x, in.m_y );

		// it stands on them, or they on it.
		if( !in.m_any || in.m_z < least )
			return out;

		const float push = std::min( least, hull_half - body_half ) + gap;

		if( in.m_x <= in.m_y )
			out.m_x = away_from( out.m_x, other.m_position.m_x, push );
		else
			out.m_y = away_from( out.m_y, other.m_position.m_y, push );

		return out;
	}

	// -- a recorded command --

	bool fires( const demos::usercmd_t& command, const demos::usercmd_t* before ) noexcept {
		const std::uint32_t held = before ? before->m_buttons : 0u;

		return ( command.m_buttons & ~held & fire_buttons ) != 0;
	}

	void command_from( const demos::usercmd_t& recorded, player_command_t& command ) noexcept {
		command           = { };
		command.m_angles  = recorded.m_angles;
		command.m_forward = recorded.m_forward;
		command.m_side    = recorded.m_side;
		command.m_up      = recorded.m_up;
		command.m_buttons = recorded.m_buttons;
		command.m_impulse = recorded.m_impulse;
		command.m_mouse_x = recorded.m_mouse_x;
		command.m_mouse_y = recorded.m_mouse_y;
	}

	// -- what the run saw --

	bool view_at( const std::vector< demos::demo_usercmd_t >& commands,
	              const std::vector< demos::demo_moment_t >& moments, std::int32_t moments_lag, std::int32_t tick,
	              vector_t& angles ) noexcept {
		const demos::demo_usercmd_t* command = demos::usercmd_at( commands, tick );

		if( !command )
			return false;

		// the packet after it has the view, else the command.
		const std::int32_t moment_tick = tick - moments_lag;
		const auto         moment      = std::lower_bound(
            moments.begin( ), moments.end( ), moment_tick,
            []( const demos::demo_moment_t& one, std::int32_t wanted ) { return one.m_tick < wanted; } );

		angles = moment != moments.end( ) && moment->m_tick == moment_tick ? moment->m_angles
		                                                                   : command->m_command.m_angles;

		return true;
	}

	bool view_at( const std::vector< demos::demo_usercmd_t >& commands,
	              const std::vector< demos::demo_moment_t >& moments, std::int32_t moments_lag, double tick,
	              vector_t& angles ) noexcept {
		const auto whole = static_cast< std::int32_t >( std::floor( tick ) );
		vector_t   next{ };

		if( !view_at( commands, moments, moments_lag, whole, angles ) )
			return false;

		// the packets either side of it.
		const double wanted = tick - static_cast< double >( moments_lag );
		const auto   after  = std::upper_bound( moments.begin( ), moments.end( ), wanted,
		                                        []( double at, const demos::demo_moment_t& moment ) {
                                                 return at < static_cast< double >( moment.m_tick );
                                             } );

		// a server step apart, the way from one's view to the other's: a command's angles between them are a tick
		// off the packets', so going through them held the view half the step.
		if( after != moments.begin( ) && after != moments.end( ) &&
		    after->m_tick - ( after - 1 )->m_tick <= max_step ) {
			const demos::demo_moment_t& from = *( after - 1 );
			path_t                      step{ };
			const double                part = ( wanted - static_cast< double >( from.m_tick ) ) /
			                    static_cast< double >( after->m_tick - from.m_tick );

			// across a portal, the next's at once.
			if( path_at( moments, from.m_tick, step ) && step.m_portal )
				angles = part > 0.0 ? after->m_angles : from.m_angles;
			else
				angles = view_between( from.m_angles, after->m_angles, static_cast< float >( part ) );

			return true;
		}

		// else from this tick's view to the next's.
		if( view_at( commands, moments, moments_lag, whole + 1, next ) )
			angles = view_between( angles, next, static_cast< float >( tick - static_cast< double >( whole ) ) );

		return true;
	}

	double drawn_tick( std::int32_t newest, std::int32_t step, float since ) noexcept {
		const double into = std::min( static_cast< double >( since ) * static_cast< double >( ticks_per_second ),
		                              static_cast< double >( step ) );

		return static_cast< double >( newest - step ) + into;
	}

	// -- on the ground --

	bool grounded( const replay_demo_t& demo, std::size_t index ) noexcept {
		if( !demo.m_on_ground.empty( ) )
			return demo.m_on_ground[ static_cast< std::size_t >( demo.m_moments[ index ].m_tick ) ];

		// without its robot's track, by the motion.
		const float z = moment_velocity( demo.m_moments, index ).m_z;

		if( std::fabs( z ) <= standing_speed )
			return true;

		// a fall that ends there.
		return index > 0 && moment_velocity( demo.m_moments, index - 1 ).m_z < 0.0f && z >= 0.0f;
	}

	std::int32_t standing_tick( const replay_demo_t& demo, std::int32_t earliest, std::int32_t latest ) noexcept {
		if( latest < earliest )
			return -1;

		for( std::size_t index = demo.m_moments.size( ); index-- > 0 && demo.m_moments[ index ].m_tick >= earliest; ) {
			if( demo.m_moments[ index ].m_tick <= latest && grounded( demo, index ) )
				return demo.m_moments[ index ].m_tick;
		}

		return latest;
	}
}
