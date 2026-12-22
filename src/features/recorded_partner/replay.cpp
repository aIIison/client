#include "replay.h"

#include "console.h"
#include "demos/demos.h"
#include "files.h"
#include "falls.h"
#include "press_ticks.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <limits>
#include <utility>

namespace p2sr::recorded_partner {
	namespace {
		// the largest demo read: hours of coop.
		constexpr std::size_t max_demo_bytes{ 256u * 1024u * 1024u };

		// which robot's demo saw a gate change.
		std::uint8_t seen_by( robot_t robot ) noexcept {
			return robot == robot_t::blue ? demos::seen_by_blue : robot == robot_t::orange ? demos::seen_by_orange : 0;
		}

		// the demo's pings, countdowns and taunts as the player's console
		// lines, on the run's clock (a signal's tick is the server's, as the
		// commands'). a ping without a place looks along the run's view at its
		// tick.
		void load_signals( const std::uint8_t* data, std::size_t size, std::int32_t slot,
		                   const std::vector< demos::demo_usercmd_t >& commands,
		                   std::vector< partner_signal_t >&            signals ) {
			std::vector< demos::demo_signal_t > read;
			demos::read_signals( data, size, read );
			for( const demos::demo_signal_t& one : read ) {
				vector_t angles{ };
				if( one.m_kind == demos::signal_kind_t::point ) {
					const demos::demo_usercmd_t* command = demos::usercmd_at( commands, one.m_tick );
					if( !command )
						continue;
					angles = command->m_command.m_angles;
				}
				partner_signal_t signal{ one.m_tick, {} };
				if( signal_command( one, slot, angles, signal.m_command ) )
					signals.push_back( std::move( signal ) );
			}
		}

		// the velocity of the step between two moments.
		vector_t step_velocity( const demos::demo_moment_t& from, const demos::demo_moment_t& to ) noexcept {
			const float per_second = ticks_per_second / static_cast< float >( to.m_tick - from.m_tick );
			return { ( to.m_position.m_x - from.m_position.m_x ) * per_second,
			         ( to.m_position.m_y - from.m_position.m_y ) * per_second,
			         ( to.m_position.m_z - from.m_position.m_z ) * per_second };
		}
	}

	bool drawn_step( const demos::demo_moment_t& from, const demos::demo_moment_t& to ) noexcept {
		const std::int32_t ticks = to.m_tick - from.m_tick;
		return ticks > 0 && ticks <= max_moment_gap && !to.m_portal &&
		       apart( to.m_position, from.m_position ) * ticks_per_second < fastest * static_cast< float >( ticks );
	}

	std::int32_t run_start_tick( const std::vector< demos::server_tick_t >& ticks, std::int32_t final_ticks,
	                             bool guest ) noexcept {
		if( ticks.empty( ) )
			return -1;

		const std::int32_t first = ticks.front( ).m_server;
		if( final_ticks <= 0 )
			return first;
		const std::int32_t start = ticks.back( ).m_server - demo_tail - final_ticks;
		return guest && start > first + same_run_ticks ? first : std::max( first, start );
	}

	std::int32_t run_tick_for( std::int32_t server_tick, std::int32_t start_tick, std::int32_t run_start ) noexcept {
		return run_start + ( server_tick - start_tick );
	}

	void to_run_clock( std::vector< demos::demo_usercmd_t >& commands, std::vector< demos::demo_moment_t >& moments,
	                   std::int32_t lag ) {
		std::size_t kept{ };
		for( const demos::demo_usercmd_t& command : commands ) {
			if( command.m_slot == 0 && command.m_command.m_tick > 0 )
				commands[ kept++ ] = { command.m_command.m_tick + lag, command.m_slot, command.m_command };
		}
		commands.resize( kept );
		std::stable_sort( commands.begin( ), commands.end( ),
		                  []( const demos::demo_usercmd_t& left, const demos::demo_usercmd_t& right ) {
			                  return left.m_tick < right.m_tick;
		                  } );

		kept = 0;
		for( demos::demo_moment_t moment : moments ) {
			if( moment.m_command_tick <= 0 )
				continue;
			moment.m_tick     = moment.m_command_tick;
			moments[ kept++ ] = moment;
		}
		moments.resize( kept );
		std::stable_sort( moments.begin( ), moments.end( ),
		                  []( const demos::demo_moment_t& left, const demos::demo_moment_t& right ) {
			                  return left.m_tick < right.m_tick;
		                  } );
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
		// the count also goes up for the other robot's trips (Buttons): only a step
		// no player makes, or one that is shorter through a pair, is the robot's own.
		template < typename moment_t, typename mark_t >
		void mark_trips( std::vector< moment_t >& moments, const std::vector< std::int32_t >& trips,
		                 const std::vector< demos::gate_t >& gates, const mark_t& mark ) {
			for( const std::int32_t trip : trips ) {
				// the trip's tick is its entity packet's, a tick or so from the moments'.
				for( std::size_t index = 1; index < moments.size( ); ++index ) {
					const moment_t& from = moments[ index - 1 ];
					moment_t&       to   = moments[ index ];
					if( to.m_tick < trip - max_step || from.m_tick > trip + max_step || to.m_tick <= from.m_tick )
						continue;
					const demos::gate_t* entry = nullptr;
					const demos::gate_t* exit  = nullptr;
					// placed between two packets, a portal is only up at the later.
					for( const std::int32_t tick : { from.m_tick, to.m_tick } ) {
						if( !entry )
							use_distance( gates, tick, raised( from.m_position, middle_height ),
							              raised( to.m_position, middle_height ), &entry, &exit );
					}
					if( entry || apart( to.m_position, from.m_position ) >
					                 jump_reach * static_cast< float >( to.m_tick - from.m_tick ) )
						mark( from, to, entry, exit );
				}
			}
		}
	}

	void mark_trips( std::vector< demos::demo_moment_t >& moments, const std::vector< std::int32_t >& trips,
	                 const std::vector< demos::gate_t >& gates ) noexcept {
		mark_trips( moments, trips, gates,
		            []( const demos::demo_moment_t&, demos::demo_moment_t& to, const demos::gate_t*,
		                const demos::gate_t* ) { to.m_portal = true; } );
	}

	void mark_trips( demos::robot_track_t& track, const std::vector< demos::gate_t >& gates ) noexcept {
		mark_trips( track.m_moments, track.m_trips, gates,
		            []( const demos::track_moment_t& from, demos::track_moment_t& to, const demos::gate_t* entry,
		                const demos::gate_t* exit ) {
			            to.m_trip  = true;
			            to.m_entry = entry ? raised( entry->m_position, -middle_height ) : from.m_position;
			            to.m_exit  = exit ? raised( exit->m_position, -middle_height ) : to.m_position;
		            } );
	}

	bool path_at( const std::vector< demos::demo_moment_t >& moments, std::int32_t tick, path_t& path ) noexcept {
		if( moments.empty( ) )
			return false;

		const auto after = std::upper_bound(
		    moments.begin( ), moments.end( ), tick,
		    []( std::int32_t wanted, const demos::demo_moment_t& moment ) { return wanted < moment.m_tick; } );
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
		path                              = { from.m_position, start, from.m_angles, false };
		if( to.m_tick - from.m_tick > max_moment_gap )
			return true;
		const bool portal = !drawn_step( from, to );
		path.m_portal     = portal;
		if( tick == from.m_tick )
			return true;

		const vector_t end    = moment_velocity( moments, index + 1 );
		const float    ticks  = static_cast< float >( to.m_tick - from.m_tick );
		const float    part   = static_cast< float >( tick - from.m_tick ) / ticks;
		const float    span   = ticks / ticks_per_second;
		const float    passed = static_cast< float >( tick - from.m_tick ) / ticks_per_second;
		if( portal ) {
			// through a portal: the near side's velocity up to half the
			// step, then the far side's back from where it came out.
			if( part < 0.5f ) {
				path.m_position = { from.m_position.m_x + start.m_x * passed, from.m_position.m_y + start.m_y * passed,
				                    from.m_position.m_z + start.m_z * passed };
				return true;
			}
			const float left = span - passed;
			path.m_position  = { to.m_position.m_x - end.m_x * left, to.m_position.m_y - end.m_y * left,
			                     to.m_position.m_z - end.m_z * left };
			path.m_velocity  = end;
			return true;
		}

		// a cubic through both moments with both velocities (Hermite), on each
		// axis no further than either: past one that stopped at a wall or a
		// floor it would go into it, and what carries the player is held up and
		// crushes them (Gel Maze's orange at 1084).
		const float two = part * part, three = two * part;
		const float from_part = 2.0f * three - 3.0f * two + 1.0f, start_part = ( three - 2.0f * two + part ) * span;
		const float to_part = -2.0f * three + 3.0f * two, end_part = ( three - two ) * span;
		const auto  curve = [ & ]( float one, float first, float other, float last ) {
            return std::clamp( one * from_part + first * start_part + other * to_part + last * end_part,
			                    std::min( one, other ), std::max( one, other ) );
		};
		path.m_position = { curve( from.m_position.m_x, start.m_x, to.m_position.m_x, end.m_x ),
		                    curve( from.m_position.m_y, start.m_y, to.m_position.m_y, end.m_y ),
		                    curve( from.m_position.m_z, start.m_z, to.m_position.m_z, end.m_z ) };
		path.m_velocity = { start.m_x + ( end.m_x - start.m_x ) * part, start.m_y + ( end.m_y - start.m_y ) * part,
		                    start.m_z + ( end.m_z - start.m_z ) * part };
		return true;
	}

	void give_rise( path_t& path, const path_t& before ) noexcept {
		const float rise = ( path.m_position.m_z - before.m_position.m_z ) * ticks_per_second;
		if( !path.m_portal && rise > path.m_velocity.m_z && rise < jump_reach * ticks_per_second )
			path.m_velocity.m_z = rise;
	}

	namespace {
		// how far two players are in each other on each axis; none unless on all.
		struct overlap_t {
			float m_x;
			float m_y;
			float m_z;
			bool  m_any;
		};
		overlap_t overlap_of( const vector_t& position, float height, const player_state_t& other ) noexcept {
			const vector_t& them = other.m_position;
			overlap_t       in{
                player_width - std::fabs( position.m_x - them.m_x ),
                player_width - std::fabs( position.m_y - them.m_y ),
                std::min( position.m_z + height, them.m_z + ( other.m_ducked ? ducked_height : player_height ) ) -
                    std::max( position.m_z, them.m_z ),
                false };
			in.m_any = other.m_known && in.m_x > 0.0f && in.m_y > 0.0f && in.m_z > 0.0f;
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
		if( in.m_x <= in.m_y && in.m_x <= in.m_z )
			out.m_x = away_from( out.m_x, them.m_x, in.m_x + gap );
		else if( in.m_y <= in.m_z )
			out.m_y = away_from( out.m_y, them.m_y, in.m_y + gap );
		else
			out.m_z +=
			    ( position.m_z + 0.5f * own >= them.m_z + 0.5f * ( other.m_ducked ? ducked_height : player_height )
			          ? 1.0f
			          : -1.0f ) *
			    ( in.m_z + gap );
		return out;
	}

	vector_t beside( const vector_t& position, bool ducked, const player_state_t& other ) noexcept {
		const overlap_t in  = overlap_of( position, ducked ? ducked_height : player_height, other );
		vector_t        out = position;
		if( !in.m_any || in.m_z < std::min( in.m_x, in.m_y ) )
			return out;
		const float push = std::min( std::min( in.m_x, in.m_y ), hull_half - body_half ) + gap;
		if( in.m_x <= in.m_y )
			out.m_x = away_from( out.m_x, other.m_position.m_x, push );
		else
			out.m_y = away_from( out.m_y, other.m_position.m_y, push );
		return out;
	}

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

	bool view_at( const std::vector< demos::demo_usercmd_t >& commands,
	              const std::vector< demos::demo_moment_t >& moments, std::int32_t moments_lag, std::int32_t tick,
	              vector_t& angles ) noexcept {
		const demos::demo_usercmd_t* command = demos::usercmd_at( commands, tick );
		if( !command )
			return false;

		const std::int32_t moment_tick = tick - moments_lag;
		const auto         moment      = std::lower_bound(
            moments.begin( ), moments.end( ), moment_tick,
            []( const demos::demo_moment_t& one, std::int32_t wanted ) { return one.m_tick < wanted; } );
		angles = moment != moments.end( ) && moment->m_tick == moment_tick ? moment->m_angles
		                                                                   : command->m_command.m_angles;
		return true;
	}

	float view_apart( const vector_t& one, const vector_t& other ) noexcept {
		const float pitch = std::fabs( one.m_x - other.m_x );
		const float yaw   = std::fabs( std::remainder( one.m_y - other.m_y, 360.0f ) );
		return std::max( pitch, yaw );
	}

	vector_t facing( const vector_t& from, const vector_t& to ) noexcept {
		constexpr float degrees = 57.29577951308232f;
		const float     x = to.m_x - from.m_x, y = to.m_y - from.m_y, z = to.m_z - from.m_z;
		return { -std::atan2( z, std::sqrt( x * x + y * y ) ) * degrees, std::atan2( y, x ) * degrees, 0.0f };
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

	bool view_at( const std::vector< demos::demo_usercmd_t >& commands,
	              const std::vector< demos::demo_moment_t >& moments, std::int32_t moments_lag, double tick,
	              vector_t& angles ) noexcept {
		const auto whole = static_cast< std::int32_t >( std::floor( tick ) );
		vector_t   next{ };
		if( !view_at( commands, moments, moments_lag, whole, angles ) )
			return false;

		// between two packets a server step apart, the way from one's view to
		// the other's: a command's angles between them are a tick off
		// the packets', so going through them held the view half the step.
		const double wanted = tick - static_cast< double >( moments_lag );
		const auto   after  = std::upper_bound( moments.begin( ), moments.end( ), wanted,
		                                        []( double at, const demos::demo_moment_t& moment ) {
                                                 return at < static_cast< double >( moment.m_tick );
                                             } );
		if( after != moments.begin( ) && after != moments.end( ) &&
		    after->m_tick - ( after - 1 )->m_tick <= max_step ) {
			const demos::demo_moment_t& from = *( after - 1 );
			path_t                      step{ };
			const double                part = ( wanted - static_cast< double >( from.m_tick ) ) /
			                    static_cast< double >( after->m_tick - from.m_tick );
			if( path_at( moments, from.m_tick, step ) && step.m_portal )
				angles = part > 0.0 ? after->m_angles : from.m_angles;
			else
				angles = view_between( from.m_angles, after->m_angles, static_cast< float >( part ) );
			return true;
		}
		if( view_at( commands, moments, moments_lag, whole + 1, next ) )
			angles = view_between( angles, next, static_cast< float >( tick - static_cast< double >( whole ) ) );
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

	double drawn_tick( std::int32_t newest, std::int32_t step, float since ) noexcept {
		const double into = std::min( static_cast< double >( since ) * static_cast< double >( ticks_per_second ),
		                              static_cast< double >( step ) );
		return static_cast< double >( newest - step ) + into;
	}

	bool signal_command( const demos::demo_signal_t& signal, std::int32_t slot, const vector_t& angles,
	                     std::string& command ) {
		command.clear( );
		if( ( slot != 0 && slot != 1 ) || !demos::signal_name( signal.m_name ) )
			return false;

		const int player = slot + 1;
		char      line[ 512 ];
		switch( signal.m_kind ) {
		case demos::signal_kind_t::taunt:
			std::snprintf( line, sizeof( line ), "cmd%d taunt %s", player, signal.m_name );
			command = line;
			return true;
		case demos::signal_kind_t::ping:
			std::snprintf( line, sizeof( line ), "cmd%d signify %s -1 %.2f %.2f %.2f %.2f %.3f %.3f %.3f", player,
			               signal.m_name, static_cast< double >( signal.m_delay ),
			               static_cast< double >( signal.m_position.m_x ),
			               static_cast< double >( signal.m_position.m_y ),
			               static_cast< double >( signal.m_position.m_z ), static_cast< double >( signal.m_normal.m_x ),
			               static_cast< double >( signal.m_normal.m_y ), static_cast< double >( signal.m_normal.m_z ) );
			command = line;
			return true;
		case demos::signal_kind_t::point:
			break;
		}

		// three rays from the eye: along the view, and a little to its side
		// and above, for the surface's normal (facing the eye). a script
		// statement ends at '}', not ';', which the console takes for its own.
		constexpr double degrees = 3.14159265358979323846 / 180.0;
		constexpr double side    = 16.0;
		const double     pitch   = static_cast< double >( angles.m_x ) * degrees,
		             yaw         = static_cast< double >( angles.m_y ) * degrees;
		const double reach       = static_cast< double >( point_reach );
		const double ahead[ 3 ]{ std::cos( pitch ) * std::cos( yaw ) * reach,
		                         std::cos( pitch ) * std::sin( yaw ) * reach, -std::sin( pitch ) * reach };
		const double right[ 3 ]{ -std::sin( yaw ) * side, std::cos( yaw ) * side, 0.0 };
		const double up[ 3 ]{ std::sin( pitch ) * std::cos( yaw ) * side, std::sin( pitch ) * std::sin( yaw ) * side,
		                      std::cos( pitch ) * side };
		const char*  partner = player_script( slot );
		std::snprintf( line, sizeof( line ),
		               "cmd1 script {::p2sr_e<-%s} {::p2sr_s<-p2sr_e.EyePosition()} {::p2sr_a<-Vector(%.2f,%.2f,%.2f)} "
		               "{::p2sr_b<-Vector(%.2f,%.2f,%.2f)} "
		               "{::p2sr_c<-Vector(%.2f,%.2f,%.2f)}\n",
		               partner, ahead[ 0 ], ahead[ 1 ], ahead[ 2 ], ahead[ 0 ] + right[ 0 ], ahead[ 1 ] + right[ 1 ],
		               ahead[ 2 ] + right[ 2 ], ahead[ 0 ] + up[ 0 ], ahead[ 1 ] + up[ 1 ], ahead[ 2 ] + up[ 2 ] );
		command = line;
		command += "cmd1 script {::p2sr_p<-p2sr_s+p2sr_a*TraceLine(p2sr_s,p2sr_s+p2sr_a,p2sr_e)} "
		           "{::p2sr_n<-(p2sr_s+p2sr_b*TraceLine(p2sr_s,p2sr_s+p2sr_b,p2sr_e)-p2sr_p).Cross(p2sr_s+p2sr_c*"
		           "TraceLine(p2sr_s,p2sr_s+p2sr_c,p2sr_e)-p2sr_p)}\n";
		// the ping goes back through a point_clientcommand aimed at the
		// player: the client doesn't know signify, so it passes the line on
		// to the server as that splitscreen player's (a cmd2 the server sends
		// is refused, docs/re/coop.md).
		std::snprintf(
		    line, sizeof( line ),
		    "cmd1 script {if(p2sr_n.Norm()<0.001)::p2sr_n=Vector(0,0,1)} {if(p2sr_n.Dot(p2sr_a)>0)::p2sr_n=p2sr_n*-1} "
		    R"({::p2sr_q<-Entities.CreateByClassname("point_clientcommand")} )"
		    R"({EntFireByHandle(p2sr_q,"Command","signify %s -1 0 "+p2sr_p.x+" "+p2sr_p.y+" "+p2sr_p.z+" "+p2sr_n.x+" "+p2sr_n.y+" "+p2sr_n.z,0,p2sr_e,p2sr_e)} )"
		    R"({EntFireByHandle(p2sr_q,"Kill","",0.1,null,null)})",
		    signal.m_name );
		command += line;
		return true;
	}

	const char* player_script( std::int32_t slot ) noexcept {
		return slot == 0 ? R"(Entities.FindByClassname(null,"player"))"
		                 : R"(Entities.FindByClassname(Entities.FindByClassname(null,"player"),"player"))";
	}

	std::size_t first_signal( const std::vector< partner_signal_t >& signals, std::int32_t tick ) noexcept {
		const auto found = std::lower_bound(
		    signals.begin( ), signals.end( ), tick,
		    []( const partner_signal_t& signal, std::int32_t wanted ) { return signal.m_tick < wanted; } );
		return static_cast< std::size_t >( found - signals.begin( ) );
	}

	bool carriable( const char* class_name ) noexcept {
		constexpr const char* classes[]{ "prop_weighted_cube", "prop_monster_box", "npc_portal_turret_floor",
		                                 "prop_glass_futbol", "prop_exploding_futbol" };
		if( !class_name )
			return false;
		if( std::strncmp( class_name, "prop_physics", 12 ) == 0 )
			return true;
		for( const char* carried : classes ) {
			if( std::strcmp( class_name, carried ) == 0 )
				return true;
		}
		return false;
	}

	void drops_from( const std::vector< demos::carried_t >& carried, std::vector< partner_drop_t >& drops ) {
		drops.clear( );
		for( auto one = carried.begin( ); one != carried.end( ); ++one ) {
			if( one->m_dropped < 0 || one->m_rest <= one->m_held )
				continue;
			// the path from the last packet in hand: the drop starts after it.
			const auto from = std::lower_bound(
			    one->m_path.begin( ), one->m_path.end( ), one->m_held,
			    []( const demos::demo_moment_t& point, std::int32_t tick ) { return point.m_tick < tick; } );
			if( from == one->m_path.end( ) || one->m_path.back( ).m_tick <= one->m_held )
				continue;
			// its rest is compared before the run's player takes it again.
			std::int32_t check  = one->m_rest + rest_check_ticks;
			const auto   picked = std::find_if( one + 1, carried.end( ), [ one ]( const demos::carried_t& next ) {
                return next.m_entity == one->m_entity;
            } );
			if( picked != carried.end( ) )
				check = std::max( one->m_rest + 1, std::min( check, picked->m_picked - pickup_margin ) );
			partner_drop_t drop{ one->m_entity, one->m_held + 1, one->m_rest, check, { from, one->m_path.end( ) } };
			drops.push_back( std::move( drop ) );
		}
	}

	void held_from( const std::vector< demos::carried_t >& carried, std::vector< partner_held_t >& held ) {
		held.clear( );
		for( const demos::carried_t& one : carried ) {
			partner_held_t span{ one.m_entity,
			                     one.m_picked,
			                     one.m_dropped >= 0 ? one.m_dropped : std::numeric_limits< std::int32_t >::max( ),
			                     {} };
			span.m_moved   = one.m_moved;
			span.m_coming  = one.m_coming;
			span.m_guessed = one.m_guessed;
			copy_text( span.m_name, sizeof( span.m_name ), one.m_name );
			for( const demos::demo_moment_t& point : one.m_path ) {
				if( point.m_tick <= one.m_held )
					span.m_path.push_back( point );
			}
			if( !span.m_path.empty( ) )
				held.push_back( std::move( span ) );
		}
	}

	void strikes_on_held( std::vector< demos::laser_strike_t >& strikes, const std::vector< partner_held_t >& held ) {
		strikes.erase( std::remove_if(
		                   strikes.begin( ), strikes.end( ),
		                   [ & ]( const demos::laser_strike_t& strike ) {
			                   return std::none_of( held.begin( ), held.end( ), [ & ]( const partner_held_t& span ) {
				                   path_t object{ };
				                   return !span.m_guessed && strike.m_tick >= span.m_from &&
				                          strike.m_tick <= span.m_to && path_at( span.m_path, strike.m_tick, object ) &&
				                          apart( object.m_position, strike.m_end ) <= laser_reach;
			                   } );
		                   } ),
		               strikes.end( ) );
		std::stable_sort( strikes.begin( ), strikes.end( ),
		                  []( const demos::laser_strike_t& left, const demos::laser_strike_t& right ) {
			                  return left.m_tick < right.m_tick;
		                  } );
	}

	namespace {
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
	}

	// the game holds an object along the view: only its distance from the
	// eye is the run's. a moment's angles can be past a portal its position
	// isn't yet (Bridge Testing's orange at 1527), so the run's view
	// at then isn't used.
	vector_t held_in_front( const path_t& then, const vector_t& object, const path_t& to ) noexcept {
		const float    distance = apart( object,
		                                 { then.m_position.m_x, then.m_position.m_y, then.m_position.m_z + eye_height } );
		const vector_t forward  = view_basis( to.m_angles ).m_forward;
		return { to.m_position.m_x + distance * forward.m_x, to.m_position.m_y + distance * forward.m_y,
		         to.m_position.m_z + eye_height + distance * forward.m_z };
	}

	std::int32_t match_entity( std::int32_t recorded, const vector_t& position, entity_fn_t entity, void* context,
	                           float reach ) {
		server_entity_t found{ };
		if( !entity )
			return -1;
		if( entity( context, recorded, found ) && carriable( found.m_class ) &&
		    apart( found.m_position, position ) <= std::max( reach, own_reach ) )
			return recorded;

		std::int32_t nearest{ -1 };
		float        nearest_distance{ reach };
		for( std::int32_t index = 1; index < max_entity_index; ++index ) {
			if( !entity( context, index, found ) || !carriable( found.m_class ) )
				continue;
			const float away = apart( found.m_position, position );
			if( away <= nearest_distance ) {
				nearest          = index;
				nearest_distance = away;
			}
		}
		return nearest;
	}

	std::size_t first_drop( const std::vector< partner_drop_t >& drops, std::int32_t tick ) noexcept {
		std::size_t index{ };
		while( index < drops.size( ) && drops[ index ].m_check < tick )
			++index;
		return index;
	}

	bool read_replay( const std::uint8_t* data, std::size_t size, std::int32_t slot, std::int32_t final_ticks,
	                  replay_demo_t& demo ) {
		std::vector< demos::server_tick_t > ticks;
		demos::demo_header_t                header{ };
		if( demos::parse_header( data, size, header ) ) {
			copy_text( demo.m_runner, sizeof( demo.m_runner ), header.m_client );
			copy_text( demo.m_map, sizeof( demo.m_map ), header.m_map );
		}
		demo.m_robot = demos::recorded_robot( data, size );
		demos::read_usercmds( data, size, demo.m_commands );
		demos::read_moments( data, size, demo.m_moments );
		demos::read_server_ticks( data, size, ticks );
		demos::read_runner( data, size, demo.m_runner_states );
		demo.m_lag = demos::command_lag( demo.m_commands, ticks );
		if( demo.m_lag > 0 ) {
			demos::read_server_ticks( data, size, demo.m_packets, true );
			demos::take_server_ticks( demo.m_moments, demo.m_packets );
		}
		to_run_clock( demo.m_commands, demo.m_moments, std::max( demo.m_lag, 0 ) );
		demo.m_timer_start = demos::timer_start_tick( demo.m_runner_states, 1.0f / ticks_per_second );
		demo.m_timer_seen  = demos::timer_last_tick( demo.m_runner_states );
		demo.m_run_start   = demo.m_timer_start >= 0 ? demo.m_timer_start
		                                             : run_start_tick( ticks, final_ticks, demo.m_lag > 0 );
		demo.m_last_server = demos::last_server_tick( data, size );
		load_signals( data, size, slot, demo.m_commands, demo.m_signals );
		std::vector< demos::carried_t > carried;
		demos::read_carried( data, size, carried, &demo.m_taken, &demo.m_objects );
		falls_from( demo.m_objects, { }, demo.m_falls );
		for( demos::carried_t& one : carried )
			guess_held_path( demo.m_moments, one );
		drops_from( carried, demo.m_drops );
		held_from( carried, demo.m_held );
		demos::read_gate_changes( data, size, seen_by( demo.m_robot ), demo.m_gate_changes );
		demo.m_gates = demos::gates_from( demo.m_gate_changes );
		demos::read_carriers( data, size, demo.m_carriers, demo.m_bridges );
		demos::read_laser_strikes( data, size, demo.m_strikes );
		demos::read_presses( data, size, demo.m_presses );
		outcomes_from( demo, nullptr, demo.m_outcomes );
		return !demo.m_commands.empty( ) && !demo.m_moments.empty( ) && demo.m_run_start >= 0;
	}

	bool same_run( std::int32_t last_command, std::int32_t other_last_command ) noexcept {
		return last_command >= 0 && other_last_command >= 0 &&
		       std::abs( last_command - other_last_command ) <= same_run_ticks;
	}

	bool take_timer( std::int32_t other_start, std::int32_t other_seen, std::int32_t other_last,
	                 replay_demo_t& demo ) noexcept {
		if( other_start < 0 || other_start == demo.m_timer_start || other_seen <= demo.m_timer_seen ||
		    !same_run( other_last, demo.m_last_server ) )
			return false;

		demo.m_timer_start  = other_start;
		demo.m_timer_seen   = other_seen;
		demo.m_run_start    = other_start;
		demo.m_shared_timer = true;
		return true;
	}

	bool share_timer( const std::uint8_t* other, std::size_t size, replay_demo_t& demo ) {
		// it had the timer to its end: the other one can't have had it later.
		if( demo.m_timer_seen >= 0 && demo.m_timer_seen >= demo.m_last_server )
			return false;

		std::vector< demos::runner_state_t > states;
		demos::read_runner( other, size, states );
		return take_timer( demos::timer_start_tick( states, 1.0f / ticks_per_second ), demos::timer_last_tick( states ),
		                   demos::last_server_tick( other, size ), demo );
	}

	bool share_gates( const std::uint8_t* other, std::size_t size, replay_demo_t& demo ) {
		std::vector< demos::gate_change_t > changes;
		const robot_t                       robot = demos::recorded_robot( other, size );
		if( !same_run( demos::last_server_tick( other, size ), demo.m_last_server ) ||
		    !demos::read_gate_changes( other, size, seen_by( robot ), changes ) )
			return false;

		demos::merge_changes( demo.m_gate_changes, changes );
		demo.m_gates = demos::gates_from( demo.m_gate_changes );
		// its own robot's bridges and funnels, which its demo always has in view.
		std::vector< demos::carrier_use_t > carriers;
		std::vector< demos::bridge_box_t >  bridges;
		if( demos::read_carriers( other, size, carriers, bridges ) ) {
			demos::take_carriers( demo.m_carriers, carriers, portal_owner( robot ) );
			demo.m_bridges.insert( demo.m_bridges.end( ), bridges.begin( ), bridges.end( ) );
		}
		std::vector< demos::laser_strike_t > strikes;
		demos::read_laser_strikes( other, size, strikes );
		demo.m_strikes.insert( demo.m_strikes.end( ), strikes.begin( ), strikes.end( ) );
		return true;
	}

	bool serves( const demos::gate_t& gate, const vector_t& position ) noexcept {
		const view_basis_t axes = view_basis( gate.m_angles );
		const vector_t     away{ position.m_x - gate.m_position.m_x, position.m_y - gate.m_position.m_y,
                             position.m_z - gate.m_position.m_z };
		return std::fabs( dot( away, axes.m_forward ) ) <= portal_surface_reach &&
		       std::fabs( dot( away, axes.m_left ) ) < portal_width &&
		       std::fabs( dot( away, axes.m_up ) ) < portal_height;
	}

	vector_t forward_of( const vector_t& angles ) noexcept {
		return view_basis( angles ).m_forward;
	}

	std::array< vector_t, 9 > portal_spots( const vector_t& place, const vector_t& angles ) noexcept {
		// a unit in from its edges.
		constexpr float           across{ portal_width * 0.5f - 1.0f }, up{ portal_height * 0.5f - 1.0f };
		const view_basis_t        axes = view_basis( angles );
		std::array< vector_t, 9 > spots{ };
		for( std::size_t index = 0; index < spots.size( ); ++index )
			spots[ index ] =
			    offset_by( offset_by( place, axes.m_left, across * ( static_cast< float >( index % 3 ) - 1.0f ) ),
			               axes.m_up, up * ( static_cast< float >( index / 3 ) - 1.0f ) );
		return spots;
	}

	bool place_clear( const demos::gate_t& gate, const std::vector< vector_t >& live,
	                  const std::function< bool( const vector_t& ) >& usable, vector_t& place ) {
		// a unit apart, so that rounding makes none of them touch.
		constexpr float    apart_by{ 1.0f };
		const view_basis_t axes = view_basis( gate.m_angles );
		// on a floor or a ceiling the other is turned any way.
		const bool  flat   = std::fabs( axes.m_forward.m_z ) >= 0.99f;
		const float turned = std::hypot( portal_width, portal_height ) * 0.5f;
		const float wide   = flat ? portal_width * 0.5f + turned : portal_width;
		const float high   = flat ? portal_height * 0.5f + turned : portal_height;
		const auto  clear  = [ & ]( const vector_t& at ) {
            return std::none_of( live.begin( ), live.end( ), [ & ]( const vector_t& one ) {
                const vector_t away = offset_by( one, at, -1.0f );
                return std::fabs( dot( away, axes.m_forward ) ) <= portal_surface_reach &&
                       std::fabs( dot( away, axes.m_left ) ) < wide && std::fabs( dot( away, axes.m_up ) ) < high;
            } );
		};
		place = gate.m_position;
		if( clear( place ) )
			return true;
		float best{ -1.0f };
		for( const vector_t& one : live ) {
			if( !serves( gate, one ) )
				continue;
			const vector_t away{ one.m_x - gate.m_position.m_x, one.m_y - gate.m_position.m_y,
			                     one.m_z - gate.m_position.m_z };
			for( const float side : { -1.0f, 1.0f } ) {
				for( const bool across : { true, false } ) {
					const vector_t& axis = across ? axes.m_left : axes.m_up;
					const float     move = dot( away, axis ) + side * ( ( across ? wide : high ) + apart_by );
					const vector_t  at   = offset_by( gate.m_position, axis, move );
					if( ( best < 0.0f || std::fabs( move ) < best ) && clear( at ) && usable( at ) ) {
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
		const view_basis_t axes = view_basis( gate.m_angles );
		const vector_t     away{ position.m_x - gate.m_position.m_x, position.m_y - gate.m_position.m_y,
                             position.m_z - gate.m_position.m_z };
		const float        slope = std::fabs( axes.m_forward.m_z );
		if( std::fabs( dot( away, axes.m_forward ) ) > portal_surface_reach )
			return false;
		if( slope >= 0.99f ) {
			shift = { away.m_x, away.m_y, 0.0f };
			return true;
		}
		if( slope > 0.01f || std::fabs( dot( away, axes.m_up ) ) >= portal_height )
			return false;
		const float along = dot( away, axes.m_left );
		shift             = { axes.m_left.m_x * along, axes.m_left.m_y * along, 0.0f };
		return true;
	}

	void guess_held_path( const std::vector< demos::demo_moment_t >& moments, demos::carried_t& carried ) {
		if( !carried.m_path.empty( ) )
			return;
		carried.m_guessed = true;
		for( const demos::demo_moment_t& moment : moments ) {
			if( moment.m_tick < carried.m_picked || moment.m_tick > carried.m_held )
				continue;
			const vector_t       forward = view_basis( moment.m_angles ).m_forward;
			demos::demo_moment_t point{ };
			point.m_tick         = moment.m_tick;
			point.m_command_tick = moment.m_tick;
			point.m_position     = { moment.m_position.m_x + forward.m_x * held_distance,
			                         moment.m_position.m_y + forward.m_y * held_distance,
			                         moment.m_position.m_z + eye_height + forward.m_z * held_distance };
			point.m_angles       = moment.m_angles;
			carried.m_path.push_back( point );
		}
	}

	std::int32_t portal_owner( robot_t robot ) noexcept {
		return robot == robot_t::blue ? 1 : robot == robot_t::orange ? 2 : 0;
	}

	bool grounded( const replay_demo_t& demo, std::size_t index ) noexcept {
		if( !demo.m_on_ground.empty( ) )
			return demo.m_on_ground[ static_cast< std::size_t >( demo.m_moments[ index ].m_tick ) ];
		const float z = moment_velocity( demo.m_moments, index ).m_z;
		return std::fabs( z ) <= standing_speed ||
		       ( index > 0 && moment_velocity( demo.m_moments, index - 1 ).m_z < 0.0f && z >= 0.0f );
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

	Replay::~Replay( ) {
		clear( );
	}

	void Replay::set_sources( const replay_sources_t& sources, const char* name ) {
		clear( );
		m_sources     = sources;
		m_name        = name;
		m_move_failed = m_failed = m_no_trace = false;
	}

	void Replay::set_slot( std::int32_t slot ) {
		if( slot != m_slot )
			release( );
		m_slot = slot;
	}

	void Replay::load( const std::string& path, std::int32_t slot, std::int32_t final_ticks, const std::string& other,
	                   const std::string& game_root ) {
		join_loader( );
		set_slot( slot );
		forget( );
		m_loader = std::thread( [ this, path, slot, final_ticks, other, game_root ] {
			std::string bytes;
			m_load_ok = read_file( path, bytes, max_demo_bytes ) &&
			            read_replay( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ), slot,
			                         final_ticks, m_load );
			// the partner's own robot (its ground), and the runner's: from
			// the runner's own demo of the same run, then as the partner's saw it.
			const robot_t        theirs = m_load.m_robot == robot_t::blue ? robot_t::orange : robot_t::blue;
			demos::robot_track_t runner, partner, seen, hosts;
			const bool           has_partner = m_load_ok &&
			                         demos::read_robot_track( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ),
			                                                  bytes.size( ), m_load.m_robot, partner );
			bool has_runner = m_load_ok &&
			                  demos::read_robot_track( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ),
			                                           bytes.size( ), theirs, runner );
			if( m_load_ok && !other.empty( ) && read_file( other, bytes, max_demo_bytes ) ) {
				share_timer( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ), m_load );
				demos::robot_track_t own;
				if( share_gates( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ), m_load ) &&
				    demos::read_robot_track( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ),
				                             theirs, own ) ) {
					demos::continue_track( own, runner );
					seen       = std::move( runner );
					runner     = std::move( own );
					has_runner = true;
				}
				// of the two, the guest is the one whose ground the host saw better.
				if( m_load.m_lag > 0 )
					demos::read_robot_track( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ),
					                         m_load.m_robot, hosts );
				share_outcomes( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ), m_load );
			}
			demos::map_io_t   io;
			const std::string map    = m_load_ok && !game_root.empty( ) ? demos::map_file( game_root, m_load.m_map )
			                                                            : std::string{ };
			const bool        has_io = !map.empty( ) && demos::read_map_io( map, io );
			if( has_partner )
				mark_trips( m_load.m_moments, partner.m_trips, m_load.m_gates );
			if( has_runner )
				mark_trips( runner, m_load.m_gates );
			m_load.m_deaths = partner.m_deaths;
			if( m_load_ok )
				strikes_on_held( m_load.m_strikes, m_load.m_held );
			demos::take_grounds( m_load.m_lag > 0 ? partner : runner, m_load.m_lag > 0 ? hosts : seen );
			time_presses( m_load, partner );
			if( has_partner )
				build_body( m_load, partner, has_runner ? &runner : nullptr );
			if( m_load_ok )
				build_links( m_load, has_io ? &io : nullptr, has_runner ? &runner : nullptr,
				             has_partner ? &partner : nullptr );
			// what the runner uses of the partner's, and what it does about it (Rule 5).
			std::vector< untied_t > untied;
			if( has_partner && has_runner )
				build_relations( m_load, has_io ? &io : nullptr, runner, partner, &untied );
			for( const untied_t& one : untied )
				console_detail( "[p2sr] %s: no tie for the runner's touch of its %s at run tick %d: %s\n", m_name,
				                thing_kind_name( one.m_touch.m_kind ), one.m_touch.m_first, one.m_why );
			m_loaded.store( true, std::memory_order_release );
		} );
	}

	bool Replay::take( ) {
		m_loader.join( );
		m_loaded.store( false, std::memory_order_relaxed );
		if( !m_load_ok ) {
			m_load = { };
			return false;
		}
		use( m_load, m_slot );
		m_load = { };
		return true;
	}

	void Replay::use( replay_demo_t& demo, std::int32_t slot ) {
		m_slot = slot;
		m_holds.clear( );
		std::swap( m_demo, demo );
		m_last_command = m_demo.m_commands.empty( ) ? 0 : m_demo.m_commands.back( ).m_tick;
		press_pairs( m_demo, m_pairs );
		m_states.assign( m_demo.m_links.size( ), { } );
		m_live.assign( m_demo.m_links.size( ), { } );
		m_tie_states.assign( m_demo.m_ties.size( ), { } );
		m_change_live.assign( m_demo.m_gate_changes.size( ), { } );
		m_gate_live.assign( m_demo.m_gates.size( ), { } );
		m_looked_up = false;
	}

	void Replay::join_loader( ) {
		if( m_loader.joinable( ) )
			m_loader.join( );
		m_loaded.store( false, std::memory_order_relaxed );
		m_load = { };
	}

	bool Replay::start( std::int32_t level_tick ) {
		m_start_tick = level_tick;
		m_last_tick  = -1;
		m_shot_from = m_shot_fire = m_shot_decided = -1;
		m_command_tick = m_given_tick = m_given_server = m_newest_server = -1;
		m_view_tick                                                      = -1;
		m_signal_tick                                                    = -1;
		m_next_signal                                                    = 0;
		m_drop_tick                                                      = -1;
		m_next_drop                                                      = 0;
		m_exact                                                          = m_exact_next;
		sweep_t probe{ };
		if( !m_exact && ( !m_sources.m_sweep || !m_sources.m_sweep( m_sources.m_context, { }, { }, { },
		                                                            { 1.0f, 1.0f, 1.0f }, nullptr, 0, -1, probe ) ) ) {
			m_exact = true;
			if( !m_no_trace && m_sources.m_problem )
				m_sources.m_problem( m_sources.m_context,
				                     "recorded partner: no hull trace on this OS, timing is Exact" );
			m_no_trace = true;
		}
		m_into                = 0.0;
		m_track_tick          = -1;
		m_rate                = 1.0;
		m_stop                = 0.0;
		m_waited              = 0;
		m_blocked_link        = -1;
		m_stand               = body_reason_t::none;
		m_fell                = body_reason_t::none;
		m_asked               = -1.0;
		m_looked_up           = false;
		m_keep_rest           = false;
		m_runner_before_known = false;
		std::fill( std::begin( m_ring_ticks ), std::end( m_ring_ticks ), -1 );
		clear_aside( );
		std::fill( m_states.begin( ), m_states.end( ), link_state_t{ } );
		std::fill( m_tie_states.begin( ), m_tie_states.end( ), tie_state_t{ } );
		for( test_hold_t& hold : m_holds )
			hold.m_state = { };
		m_idling       = false;
		m_idle_easing  = 0;
		m_placed_known = false;
		m_off_total    = 0.0;
		m_off_ticks = m_off_trips = 0;
		m_off_most                = 0.0f;
		for( partner_drop_t& drop : m_demo.m_drops ) {
			drop.m_ours    = -2;
			drop.m_checked = false;
		}
		for( partner_fall_t& fall : m_demo.m_falls )
			fall.m_ours = -1;
		m_seen_count  = 0;
		m_seen_looked = -1;
		for( press_pair_t& pair : m_pairs ) {
			pair.m_own_mover    = { };
			pair.m_other_mover  = { };
			pair.m_pressed_from = -1;
			pair.m_pressed_at   = -1;
			pair.m_presses      = 0;
		}
		report_outcomes( );
		reset_outcomes( 0 );
		m_next_outcome = 0;
		m_outcome_tick = -1;
		m_relayed.clear( );
		m_own_portals[ 0 ] = m_own_portals[ 1 ] = { };
		m_heard_tick                            = -1;
		m_outcomes_landed = m_outcomes_delivered = m_outcomes_missed = 0;
		m_outcomes_reported                                          = false;
		m_ended                                                      = false;
		if( !m_sources.m_place )
			return false;
		if( !m_source_set )
			m_source_set = m_slot >= 0 && m_sources.m_set_source &&
			               m_sources.m_set_source( m_sources.m_context, m_slot, &command_for, this );
		return m_source_set;
	}

	bool catch_hold( const replay_demo_t& demo, const partner_held_t& held, std::int32_t& tick,
	                 vector_t& place ) noexcept {
		const std::vector< demos::demo_moment_t >& flight = held.m_coming;
		if( flight.empty( ) || held.m_from <= demo.m_run_start || held.m_path.empty( ) ||
		    apart( flight.front( ).m_position, held.m_path.front( ).m_position ) < catch_travel )
			return false;
		tick = standing_tick( demo, std::max( flight.front( ).m_tick, held.m_from - demos::catch_window ),
		                      held.m_from - catch_lead );
		path_t object{ }, player{ };
		if( tick <= demo.m_run_start || !path_at( flight, tick, object ) || !path_at( demo.m_moments, tick, player ) ||
		    apart( player.m_position, object.m_position ) < catch_apart )
			return false;
		place = object.m_position;
		return true;
	}

	// standing, it looks where the run looked there, or at the other player
	// when they come near, turning slowly; once it goes on, its view eases
	// back to the run's.
	void Replay::idle( bool standing, std::int32_t tick, const player_state_t& player ) {
		if( !standing ) {
			if( m_idling )
				m_idle_easing = view_apart( m_idle_now, m_idle_run ) > idle_turn ? idle_ease : 0;
			else if( m_idle_easing > 0 )
				--m_idle_easing;
			m_idling = false;
			return;
		}
		if( !m_idling ) {
			if( !view_at( m_demo.m_commands, m_demo.m_moments, std::max( m_demo.m_lag, 0 ), tick, m_idle_run ) )
				return;
			m_idle_now    = m_idle_run;
			m_idling      = true;
			m_idle_easing = 0;
		}
		const bool watching = m_watched.m_known && apart( m_watched.m_position, player.m_position ) <= idle_watch_reach;
		m_idle_now          = turned_toward(
            m_idle_now, watching ? facing( player.m_position, m_watched.m_position ) : m_idle_run, idle_turn );
	}

	vector_t Replay::idle_view( const vector_t& run ) const noexcept {
		if( m_idling )
			return m_idle_now;
		if( m_idle_easing <= 0 )
			return run;
		return view_between( run, m_idle_now,
		                     static_cast< float >( m_idle_easing ) / static_cast< float >( idle_ease ) );
	}

	void Replay::timer_ticks( std::int32_t server_tick, std::int32_t ticks ) noexcept {
		if( !m_source_set || m_start_tick < 0 || ticks < 0 || m_demo.m_timer_start < 0 )
			return;
		// the run's start moves to where our timer has it, and the track with it.
		const std::int32_t moved = server_tick - ticks - m_start_tick;
		if( moved != 0 )
			m_given_tick = m_given_server = -1;
		m_start_tick += moved;
		if( m_track_tick >= 0 )
			m_into -= moved;
	}

	// the timeline starts over from there, as at the level's start: the
	// clocks and cursors of the run's commands, signals, drops and outcomes
	// kept counting from the old start, and after the move back skipped what
	// they had passed or held syncs off.
	void Replay::timer_started( std::int32_t tick ) {
		if( !m_source_set || m_start_tick < 0 )
			return;

		console_detail( "[p2sr] %s: our timer started at server tick %d, the run's at %d\n", m_name, tick,
		                m_demo.m_run_start );
		if( tick != m_start_tick )
			start( tick );
	}

	void Replay::report_off( ) {
		if( m_off_ticks > 0 )
			console_detail( "[p2sr] %s: off its run after each server tick: %.2f units on average over %u ticks, %.1f "
			                "at most at run tick %d; %u portal trips\n",
			                m_name, m_off_total / static_cast< double >( m_off_ticks ), m_off_ticks,
			                static_cast< double >( m_off_most ), m_off_at, m_off_trips );
		m_off_ticks = m_off_trips = 0;
	}

	void Replay::release( ) {
		report_off( );
		if( m_start_tick >= 0 && m_stand != body_reason_t::none )
			console_detail( "[p2sr] %s: its body still stands at track tick %d after %d ticks (%s)\n", m_name,
			                static_cast< std::int32_t >( std::floor( track( ) ) ), m_stood,
			                body_reason_name( m_stand ) );
		if( m_source_set && m_sources.m_set_source )
			m_sources.m_set_source( m_sources.m_context, m_slot, nullptr, nullptr );
		m_source_set = false;
		m_start_tick = -1;
		if( m_damage != 0 )
			m_sources.m_set_damage( m_sources.m_context, m_slot, m_damage );
		m_damage = 0;
	}

	void Replay::clear( ) {
		join_loader( );
		release( );
		forget( );
		m_slot = -1;
	}

	// the demo in play and what following it counted go.
	void Replay::forget( ) {
		report_outcomes( );
		m_demo         = { };
		m_last_command = 0;
		m_last_tick = m_signal_tick = m_drop_tick = m_command_tick = m_given_tick = m_given_server = m_newest_server =
		    m_view_tick                                                                            = -1;
		m_shot_from = m_shot_fire = m_shot_decided = -1;
		m_next_signal = m_next_drop = m_next_outcome = 0;
		m_outcome_tick                               = -1;
		m_relayed.clear( );
		m_own_portals[ 0 ] = m_own_portals[ 1 ] = { };
		m_heard_tick                            = -1;
		m_outcomes_landed = m_outcomes_delivered = m_outcomes_missed = 0;
		m_outcomes_reported                                          = false;
		m_ended                                                      = false;
		m_placed = m_jumps = 0;
		m_jumped           = false;
		m_holds.clear( );
		m_states.clear( );
		m_live.clear( );
		m_tie_states.clear( );
		m_change_live.clear( );
		m_gate_live.clear( );
		m_gate_indices.clear( );
		m_gate_entities.clear( );
		m_bridges.clear( );
		m_into         = 0.0;
		m_track_tick   = -1;
		m_rate         = 1.0;
		m_waited       = 0;
		m_blocked_link = -1;
		m_stand        = body_reason_t::none;
		m_fell         = body_reason_t::none;
		m_asked        = -1.0;
		clear_aside( );
	}

	follow_t Replay::follow( std::int32_t server_tick, const player_state_t& player ) {
		if( !ready( ) || m_start_tick < 0 || server_tick == m_last_tick )
			return follow_t::none;
		if( m_start_tick == starts_later && server_tick < m_demo.m_run_start )
			m_start_tick = m_demo.m_run_start;
		const std::int32_t ran = m_last_tick >= 0 ? std::max( server_tick - m_last_tick, 1 ) : 1;
		m_last_tick            = server_tick;
		if( server_tick < m_start_tick ) {
			// what a map lets fall before the run already lies as in the run then.
			if( m_start_tick != starts_later )
				fall( server_tick, ran );
			return follow_t::none;
		}
		if( !player.m_known )
			return follow_t::none;
		// nothing hurts it. a spawn sets it afresh.
		std::int64_t damage{ };
		if( m_sources.m_set_damage && m_sources.m_field &&
		    m_sources.m_field( m_sources.m_context, m_slot + 1, "m_takedamage", damage ) && damage != 0 &&
		    m_sources.m_set_damage( m_sources.m_context, m_slot, 0 ) )
			m_damage = static_cast< std::uint8_t >( damage );
		if( m_ended )
			return follow_t::none;
		m_player_at = player.m_position;
		if( !m_looked_up && !m_exact ) {
			look_up( m_keep_rest );
			look_up_body( m_keep_rest );
			m_looked_up = true;
		}

		fall( server_tick, ran );
		advance( server_tick, player );
		const std::int32_t tick = static_cast< std::int32_t >( std::floor( track( ) ) );
		if( tick > m_last_command ) {
			m_ended = true;
			report_off( );
			report_outcomes( );
			return follow_t::ended;
		}
		// off its track the game moves it, and nothing of its run plays.
		if( m_fell != body_reason_t::none )
			return follow_t::none;
		signal( tick );
		place_drops( tick );
		fly( tick );
		press_together( tick, server_tick );
		outcomes( tick, server_tick );

		// the server can run fewer of the player's commands in a frame than
		// it runs ticks, and more in the next: where the player is, the run
		// was after the player's newest command, not at the server's tick.
		// standing, it is at the track's place there; slowing, between its
		// ticks, as fast as the track plays.
		const std::int32_t at       = player_tick( server_tick );
		const bool         standing = m_into >= m_stop - 1e-9;
		path_t             path{ }, before{ };
		if( !( at == tick && track( ) > tick ? path_at( m_demo.m_moments, track( ), path )
		                                     : path_at( m_demo.m_moments, at, path ) ) )
			return follow_t::none;
		idle( standing, tick, player );
		if( standing ) {
			path.m_velocity = { };
		} else {
			const auto rate = static_cast< float >( m_rate );
			path.m_velocity = { path.m_velocity.m_x * rate, path.m_velocity.m_y * rate, path.m_velocity.m_z * rate };
			if( path_at( m_demo.m_moments, at - 1, before ) )
				give_rise( path, before );
		}
		const aside_at_t aside = aside_at( at );
		path.m_position        = offset_by( path.m_position, aside.m_off );
		path.m_velocity        = offset_by( path.m_velocity, aside.m_move, ticks_per_second );
		if( !place( player, path, ran, at ) )
			return fail( );
		// after it, so what it holds comes through a portal on the same tick.
		hold_objects( tick, path );
		return follow_t::none;
	}

	// as p2-practice plays a partner: each tick it is put where its run
	// had it, in Exact clear of the other player (else its body stops at
	// them). a step further than jump_reach a
	// tick is a teleport; every other is drawn smoothly. the game's own
	// movement stays on: from there it runs the run's command,
	// which takes it to the run's next place, crouches it, and touches the
	// triggers on its way, as the run's player did.
	bool Replay::place( const player_state_t& player, const path_t& path, std::int32_t ran, std::int32_t at ) {
		// how far that tick took it from its run (one on its run's place
		// before): a portal the run went through, where ours didn't, is
		// counted apart.
		if( m_placed_known ) {
			const float off = apart( player.m_position, path.m_position );
			if( off > jump_reach ) {
				++m_off_trips;
			} else {
				m_off_total += off;
				++m_off_ticks;
				if( off > m_off_most ) {
					m_off_most = off;
					m_off_at   = at;
				}
			}
		}
		const demos::runner_state_t* runner = demos::runner_at( m_demo.m_runner_states, at );
		const bool                   ducked = runner && runner->m_ducked;
		vector_t                     to     = path.m_position;
		if( m_gives_way && m_exact )
			to = clear_of( to, ducked, m_watched );
		else if( m_gives_way && robots_collide( ) )
			to = beside( to, ducked, m_watched );
		m_placed_known   = apart( to, path.m_position ) == 0.0f;
		const float away = apart( player.m_position, to );
		if( away <= jump_reach * static_cast< float >( ran ) )
			return m_sources.m_place( m_sources.m_context, m_slot, to, path.m_velocity );
		if( !m_sources.m_teleport( m_sources.m_context, m_slot, &to, nullptr, &path.m_velocity ) )
			return false;
		++m_jumps;
		m_jumped = true;
		console_detail( "[p2sr] %s: placed %.0f units away by a teleport at run tick %d, %u so far\n", m_name,
		                static_cast< double >( away ), at, m_jumps );
		return true;
	}

	follow_t Replay::fail( ) {
		if( !m_failed && m_sources.m_problem ) {
			char why[ 160 ];
			std::snprintf( why, sizeof( why ), "%s: the game refused to place it on its run, so it stopped", m_name );
			m_sources.m_problem( m_sources.m_context, why );
		}
		m_failed = true;
		m_ended  = true;
		release( );
		return follow_t::failed;
	}

	std::int32_t Replay::player_tick( std::int32_t server_tick ) const noexcept {
		const std::int32_t server = run_tick( server_tick );
		return m_command_tick >= m_demo.m_run_start && m_command_tick <= server && server - m_command_tick <= max_step
		           ? m_command_tick
		           : server;
	}

	// the client draws its player between the last two positions it got, a
	// server step behind the newest: the view goes with it, so the run's
	// turns are as smooth on the screen as its moves. where the run crossed
	// a portal since, the client already shows the player past it (the
	// crossing isn't drawn in between), and the view is the newest.
	double Replay::view( std::int32_t server_tick, float frame_time ) {
		if( !ready( ) || m_start_tick < 0 || m_ended )
			return -1.0;
		if( server_tick != m_view_tick ) {
			m_view_step  = m_view_tick >= 0 ? std::clamp( server_tick - m_view_tick, 1, max_step ) : 1;
			m_view_tick  = server_tick;
			m_view_since = 0.0f;
		}
		// this frame is drawn about a frame's time after the last.
		m_view_since += frame_time;

		const std::int32_t now   = player_tick( server_tick );
		double             drawn = drawn_tick( now, m_view_step, m_view_since );
		path_t             path{ };
		for( auto step = static_cast< std::int32_t >( std::floor( drawn ) ); step < now; ++step ) {
			if( path_at( m_demo.m_moments, step, path ) && path.m_portal ) {
				drawn = static_cast< double >( now );
				break;
			}
		}
		vector_t view{ };
		if( !view_at( m_demo.m_commands, m_demo.m_moments, std::max( m_demo.m_lag, 0 ), drawn, view ) )
			return -1.0;
		if( m_sources.m_set_view )
			m_sources.m_set_view( m_sources.m_context, m_slot, idle_view( view ) );
		return drawn;
	}

	void Replay::portal( const portal_placed_event_t& event ) {
		m_bridges_looked = -1;
		if( !ready( ) || m_start_tick < 0 || event.m_player != m_slot )
			return;

		const std::int32_t tick = run_tick( event.m_tick );
		// with its portal buttons exchanged, its portal 1 is the run's 2.
		const std::int32_t portal =
		    m_swap_portals && ( event.m_portal == 0 || event.m_portal == 1 ) ? 1 - event.m_portal : event.m_portal;
		console_detail( "[p2sr] %s: portal %d at %.1f %.1f %.1f, run tick %d\n", m_name, event.m_portal,
		                static_cast< double >( event.m_position.m_x ), static_cast< double >( event.m_position.m_y ),
		                static_cast< double >( event.m_position.m_z ), tick );
		if( portal == 0 || portal == 1 )
			m_own_portals[ portal ] = { event.m_position, true };
		// the run's portal it is: the same one, near its place, near its time.
		std::vector< partner_outcome_t >& list = m_demo.m_outcomes;
		for( std::size_t index = m_next_outcome; index < list.size( ) && list[ index ].m_tick - outcome_early <= tick;
		     ++index ) {
			partner_outcome_t& outcome = list[ index ];
			if( outcome.m_landed < 0 && outcome.m_delivered < 0 && !outcome.m_missed &&
			    portal_lands( outcome, portal, event.m_position, tick ) ) {
				land( outcome, event.m_tick, "" );
				return;
			}
		}
		for( std::size_t index = m_next_outcome; index < list.size( ) && list[ index ].m_tick - outcome_early <= tick;
		     ++index ) {
			partner_outcome_t& outcome = list[ index ];
			if( outcome.m_landed < 0 && outcome.m_delivered < 0 && !outcome.m_missed && !outcome.m_misplaced &&
			    misplaced( outcome, portal, event.m_position, tick ) ) {
				outcome.m_misplaced = true;
				console_detail(
				    "[p2sr] %s: its shot put %s %.0f units from the run's place; it is placed for it at run tick %d\n",
				    m_name, outcome.m_name, static_cast< double >( apart( event.m_position, outcome.m_position ) ),
				    outcome.m_tick );
				return;
			}
		}
	}

	// the run's pings, countdowns and taunts up to its tick, each once; back
	// in time (a savestate, a restart) they come again, and after a jump
	// ahead the skipped ones don't.
	void Replay::signal( std::int32_t tick ) {
		const std::vector< partner_signal_t >& signals = m_demo.m_signals;
		if( tick < m_signal_tick )
			m_next_signal = first_signal( signals, tick );
		m_signal_tick = tick;

		while( m_next_signal < signals.size( ) && signals[ m_next_signal ].m_tick <= tick ) {
			const partner_signal_t& played = signals[ m_next_signal++ ];
			if( tick - played.m_tick > signal_late_ticks )
				continue;
			m_sources.m_run( m_sources.m_context, played.m_command.c_str( ) );
			console_detail( "[p2sr] %s: signal at run tick %d: %.40s\n", m_name, played.m_tick,
			                played.m_command.c_str( ) );
		}
	}

	// what the run's player let go of goes where the run's went, each tick
	// from its drop to its rest. back in time (a savestate, a restart) the
	// drops from there come again, their objects looked for anew.
	void Replay::place_drops( std::int32_t tick ) {
		std::vector< partner_drop_t >& drops = m_demo.m_drops;
		if( !m_sources.m_entity || !m_sources.m_move || drops.empty( ) )
			return;
		if( tick < m_drop_tick ) {
			m_next_drop = first_drop( drops, tick );
			for( std::size_t index = m_next_drop; index < drops.size( ); ++index ) {
				drops[ index ].m_ours    = -2;
				drops[ index ].m_checked = false;
			}
		}
		m_drop_tick = tick;

		while( m_next_drop < drops.size( ) && drops[ m_next_drop ].m_checked )
			++m_next_drop;
		for( std::size_t index = m_next_drop; index < drops.size( ) && drops[ index ].m_from <= tick; ++index )
			place( drops[ index ], tick );
	}

	// one dropped object at one tick: found in our game at its first tick,
	// then moved onto the run's path, with the run's angles and the path's
	// velocity; still at its end. a while after that, where it rests is
	// compared with the run's.
	void Replay::place( partner_drop_t& drop, std::int32_t tick ) {
		if( drop.m_checked )
			return;
		// what it hands over stays in its hands until the runner takes it, and in theirs from then on.
		if( !m_exact && holds( 1 - m_slot, our_object( drop.m_entity ) ) )
			drop.m_checked = true;
		if( drop.m_checked || hands_over( drop.m_entity ) )
			return;
		path_t path{ };
		if( !path_at( drop.m_path, std::min( tick, drop.m_to ), path ) )
			return;

		if( drop.m_ours == -2 ) {
			drop.m_ours = match_entity( drop.m_entity, path.m_position, m_sources.m_entity, m_sources.m_context );
			server_entity_t ours{ };
			if( drop.m_ours >= 0 && m_sources.m_entity( m_sources.m_context, drop.m_ours, ours ) ) {
				++m_placed;
				console_detail( "[p2sr] %s: the dropped %s (the run's entity %d, ours %d, %.1f units off) goes on the "
				                "run's path from run tick %d to %d\n",
				                m_name, ours.m_class, drop.m_entity, drop.m_ours,
				                static_cast< double >( apart( ours.m_position, path.m_position ) ), drop.m_from,
				                drop.m_to );
			} else
				console_detail( "[p2sr] %s: nothing of ours near what the run dropped at run tick %d (its entity %d), "
				                "so it stays where it is\n",
				                m_name, drop.m_from, drop.m_entity );
		}

		server_entity_t ours{ };
		const bool      there = drop.m_ours >= 0 && m_sources.m_entity( m_sources.m_context, drop.m_ours, ours ) &&
		                   carriable( ours.m_class );
		if( tick >= drop.m_check ) {
			drop.m_checked = true;
			if( there )
				console_detail(
				    "[p2sr] %s: at run tick %d the dropped %s rests at %.1f %.1f %.1f, %.1f units from the run's at "
				    "%.1f %.1f %.1f\n",
				    m_name, tick, ours.m_class, static_cast< double >( ours.m_position.m_x ),
				    static_cast< double >( ours.m_position.m_y ), static_cast< double >( ours.m_position.m_z ),
				    static_cast< double >( apart( ours.m_position, path.m_position ) ),
				    static_cast< double >( path.m_position.m_x ), static_cast< double >( path.m_position.m_y ),
				    static_cast< double >( path.m_position.m_z ) );
			return;
		}
		if( !there || tick > drop.m_to )
			return;
		if( m_sources.m_move( m_sources.m_context, drop.m_ours, &path.m_position, &path.m_angles, &path.m_velocity ) )
			return;

		drop.m_ours = -1;
		if( !m_move_failed && m_sources.m_problem ) {
			char why[ 160 ];
			std::snprintf( why, sizeof( why ),
			               "%s: what it drops can't be moved in this game, so it lands where the inputs put it",
			               m_name );
			m_sources.m_problem( m_sources.m_context, why );
		}
		m_move_failed = true;
	}

	bool going_into( const player_state_t& other, const vector_t& portal ) noexcept {
		if( !other.m_known )
			return false;
		// a portal takes a player in once their middle is through it: a floor
		// portal's has their feet 36 units below it by then.
		vector_t middle = other.m_position;
		middle.m_z += 0.5f * player_height;
		const vector_t to       = { portal.m_x - middle.m_x, portal.m_y - middle.m_y, portal.m_z - middle.m_z };
		const float    distance = std::sqrt( to.m_x * to.m_x + to.m_y * to.m_y + to.m_z * to.m_z );
		if( distance < 1.0f || distance > shot_wait_reach )
			return false;
		const float closing =
		    ( other.m_velocity.m_x * to.m_x + other.m_velocity.m_y * to.m_y + other.m_velocity.m_z * to.m_z ) /
		    distance;
		return closing > 0.0f &&
		       closing * static_cast< float >( shot_wait_most ) / ticks_per_second >= distance - portal_mouth;
	}

	// one of our objects that can be carried is near where the run's was
	// at a catch's wait.
	bool Replay::coming( const vector_t& place, float reach ) const {
		server_entity_t found{ };
		if( !m_sources.m_entity )
			return false;
		for( std::int32_t index = 1; index < max_entity_index; ++index ) {
			if( m_sources.m_entity( m_sources.m_context, index, found ) && carriable( found.m_class ) &&
			    apart( found.m_position, place ) <= reach )
				return true;
		}
		return false;
	}

	// how long a shot of the run's tick waits, both of the pair placed in our
	// game: the last run's tick it may be fired on, -1 not at all. one with
	// the other player going into the portal it moves would take it from
	// under them (Doors' blue falling into orange's floor portal 2 at 562):
	// until they are through, shot_wait_most at most, and no longer than the
	// player's own next step through that portal allows. one going into the
	// portal that stays comes out of the new one, and the run had the shot
	// land first or after: it isn't fired to land before the run's portal
	// (Infinifling's blue comes out of orange's new portal 1 at 761, a tick
	// early if it lands at 760; on Lasers at 776 orange goes in after blue's
	// portal 2 lands at 777, so nothing waits).
	std::int32_t Replay::shot_until( std::uint32_t buttons, std::int32_t tick ) const noexcept {
		const own_portal_t& one = m_own_portals[ 0 ];
		const own_portal_t& two = m_own_portals[ 1 ];
		if( m_exact || !one.m_known || !two.m_known || ( buttons & ( button_attack | button_attack2 ) ) == 0 )
			return -1;
		const std::int32_t moved = ( buttons & button_attack ) != 0 ? 0 : 1;
		if( going_into( m_watched, m_own_portals[ moved ].m_position ) ) {
			std::int32_t until = tick + shot_wait_most;
			for( const partner_outcome_t& outcome : m_demo.m_outcomes ) {
				if( outcome.m_kind == outcome_kind_t::portal && outcome.m_portal == moved + 1 &&
				    outcome.m_needed >= 0 && outcome.m_tick >= tick && outcome.m_tick <= tick + outcome_late )
					until = std::min( until, outcome.m_needed - step_lead - 1 );
			}
			return until > tick ? until : -1;
		}
		if( !going_into( m_watched, m_own_portals[ 1 - moved ].m_position ) )
			return -1;
		for( const partner_outcome_t& outcome : m_demo.m_outcomes ) {
			if( outcome.m_kind == outcome_kind_t::portal && outcome.m_portal == moved + 1 && outcome.m_tick >= tick &&
			    outcome.m_tick <= tick + outcome_late )
				return outcome.m_tick - 1 > tick ? outcome.m_tick - 1 : -1;
		}
		return -1;
	}

	void Replay::shot_made( std::uint32_t buttons, std::int32_t tick ) noexcept {
		std::vector< partner_outcome_t >& list = m_demo.m_outcomes;
		for( std::size_t index = m_next_outcome;
		     index < list.size( ) && list[ index ].m_tick - outcome_early <= tick + 1; ++index ) {
			partner_outcome_t& outcome = list[ index ];
			if( outcome.m_kind == outcome_kind_t::portal &&
			    ( buttons & ( outcome.m_portal == 1 ? button_attack : button_attack2 ) ) != 0 )
				outcome.m_shot = tick;
		}
	}

	// a new shot with the other player going into its pair waits (off the
	// command's buttons) as shot_until has it, then is made with its own view.
	void Replay::wait_shot( const demos::usercmd_t& recorded, const demos::usercmd_t* before, std::int32_t tick,
	                        player_command_t& command ) {
		constexpr std::uint32_t shot = button_attack | button_attack2;
		if( m_shot_fire >= 0 && tick > m_shot_fire )
			m_shot_from = m_shot_fire = -1;
		if( tick > m_shot_decided ) {
			m_shot_decided = tick;
			if( m_shot_from < 0 ) {
				const std::uint32_t pressed = recorded.m_buttons & shot & ~( before ? before->m_buttons : 0u );
				const std::int32_t  until   = shot_until( pressed, tick );
				if( until > tick ) {
					m_shot_from      = tick;
					m_shot           = command;
					m_shot.m_buttons = pressed;
					console_detail( "[p2sr] %s: the other player is going into its portals at run tick %d, so its shot "
					                "waits (to %d at most)\n",
					                m_name, tick, until );
				} else
					shot_made( pressed, tick );
			} else if( const std::int32_t until = shot_until( m_shot.m_buttons, m_shot_from );
			           m_shot_fire < 0 && ( until < 0 || tick >= until ) ) {
				m_shot_fire = tick;
				shot_made( m_shot.m_buttons, tick );
				console_detail( "[p2sr] %s: its shot of run tick %d is made at %d\n", m_name, m_shot_from, tick );
			}
		}
		if( m_shot_from < 0 )
			return;
		if( tick == m_shot_fire ) {
			command.m_buttons |= m_shot.m_buttons;
			command.m_angles = m_shot.m_angles;
		} else if( tick >= m_shot_from )
			command.m_buttons &= ~shot;
	}

	// the command the player made for the run's tick the engine asks
	// about; nothing before the run or after it. a batch's older commands
	// come again.
	bool Replay::command_for( void* context, std::int32_t tick, player_command_t& command ) {
		auto&                                       replay   = *static_cast< Replay* >( context );
		const std::vector< demos::demo_usercmd_t >& commands = replay.m_demo.m_commands;
		if( commands.empty( ) || replay.m_start_tick < 0 )
			return false;
		replay.m_newest_server = std::max( replay.m_newest_server, tick );

		// off its track it makes itself small (no new overlap in the air, no
		// bounce on repulsion gel) and looks where it looked.
		if( replay.m_fell != body_reason_t::none ) {
			command           = { };
			command.m_angles  = replay.m_idle_now;
			command.m_buttons = button_duck;
			return true;
		}

		const std::int32_t run_tick = replay.run_tick( tick );
		if( run_tick < replay.m_demo.m_run_start || run_tick > replay.m_last_command )
			return false;

		// a server tick that passes no whole track tick (standing or slowing
		// into a link) is still, with the run's crouch there and its idle
		// view: each track tick's command runs once.
		// so is one whose track tick was given already, for a server tick after
		// which its body still couldn't take the step.
		if( run_tick == static_cast< std::int32_t >( std::floor( replay.track_at( tick - 1 ) ) ) ||
		    ( run_tick <= replay.m_given_tick && tick > replay.m_given_server ) ) {
			const demos::demo_usercmd_t* there = demos::usercmd_at( commands, run_tick );
			if( !there )
				return false;
			command               = { };
			command.m_angles      = replay.idle_view( there->m_command.m_angles );
			command.m_buttons     = there->m_command.m_buttons & button_duck;
			replay.m_command_tick = std::max( replay.m_command_tick, run_tick );
			return true;
		}

		const demos::demo_usercmd_t* recorded = demos::usercmd_at( commands, run_tick );
		if( !recorded )
			return false;
		replay.m_command_tick = std::max( replay.m_command_tick, run_tick );
		if( run_tick > replay.m_given_tick ) {
			replay.m_given_tick   = run_tick;
			replay.m_given_server = tick;
		}
		const demos::usercmd_t* before = recorded == commands.data( ) ? nullptr : &( recorded - 1 )->m_command;
		command_from( recorded->m_command, command );
		replay.use_ours( recorded->m_command, run_tick, command );
		replay.wait_shot( recorded->m_command, before, run_tick, command );
		replay.spare_portals( run_tick, command );
		// a shot or use aims as in the run and ends the easing back (#965: a
		// portal fired right after a wait landed elsewhere).
		if( ( command.m_buttons & ( button_attack | button_attack2 | button_use ) ) != 0 )
			replay.m_idle_easing = 0;
		else
			command.m_angles = replay.idle_view( command.m_angles );
		if( replay.m_swap_portals ) {
			const std::uint32_t shots = command.m_buttons & ( button_attack | button_attack2 );
			command.m_buttons         = ( command.m_buttons & ~( button_attack | button_attack2 ) ) |
			                    ( ( shots & button_attack ) ? button_attack2 : 0u ) |
			                    ( ( shots & button_attack2 ) ? button_attack : 0u );
		}
		return true;
	}
}
