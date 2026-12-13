#include "replay.h"

#include "console.h"
#include "demos/demos.h"
#include "files.h"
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
		constexpr float       ticks_per_second{ 60.0f };
		// faster than the game lets a player move (sv_maxvelocity on each
		// axis): a portal, not a speed.
		constexpr float fastest{ 6100.0f };
		// across a portal the player is on its run this near either side, in
		// units (#965).

		// which robot's demo saw a gate change.
		std::uint8_t seen_by( robot_t robot ) noexcept {
			return robot == robot_t::blue ? demos::seen_by_blue : robot == robot_t::orange ? demos::seen_by_orange
			                                                                               : 0;
		}

		// the demo's pings, countdowns and taunts as the player's console
		// lines, on the run's clock (a signal's tick is the server's, as the
		// commands'). a ping without a place looks along the run's view at its
		// tick.
		void load_signals( const std::uint8_t* data, std::size_t size, std::int32_t slot, const std::vector< demos::demo_usercmd_t >& commands,
		                   std::vector< partner_signal_t >& signals ) {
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

		// how far apart two places are, in units.
		float apart( const vector_t& one, const vector_t& other ) noexcept {
			return std::hypot( one.m_x - other.m_x, one.m_y - other.m_y, one.m_z - other.m_z );
		}
	}

	std::int32_t run_start_tick( const std::vector< demos::server_tick_t >& ticks, std::int32_t final_ticks ) noexcept {
		if( ticks.empty( ) )
			return -1;

		const std::int32_t first = ticks.front( ).m_server;
		if( final_ticks <= 0 )
			return first;
		return std::max( first, ticks.back( ).m_server - final_ticks );
	}

	std::int32_t run_tick_for( std::int32_t server_tick, std::int32_t start_tick, std::int32_t run_start ) noexcept {
		return run_start + ( server_tick - start_tick );
	}

	void to_run_clock( std::vector< demos::demo_usercmd_t >& commands, std::vector< demos::demo_moment_t >& moments, std::int32_t lag ) {
		std::size_t kept{ };
		for( const demos::demo_usercmd_t& command : commands ) {
			if( command.m_slot == 0 && command.m_command.m_tick > 0 )
				commands[ kept++ ] = { command.m_command.m_tick + lag, command.m_slot, command.m_command };
		}
		commands.resize( kept );
		std::stable_sort( commands.begin( ), commands.end( ), []( const demos::demo_usercmd_t& left, const demos::demo_usercmd_t& right ) {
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
		std::stable_sort( moments.begin( ), moments.end( ), []( const demos::demo_moment_t& left, const demos::demo_moment_t& right ) {
			return left.m_tick < right.m_tick;
		} );
	}

	bool path_at( const std::vector< demos::demo_moment_t >& moments, std::int32_t tick, path_t& path ) noexcept {
		if( moments.empty( ) )
			return false;

		const auto after = std::upper_bound( moments.begin( ), moments.end( ), tick, []( std::int32_t wanted, const demos::demo_moment_t& moment ) {
			return wanted < moment.m_tick;
		} );
		if( after == moments.begin( ) || after == moments.end( ) ) {
			const demos::demo_moment_t& moment = after == moments.begin( ) ? moments.front( ) : moments.back( );
			path                               = { moment.m_position, moment.m_velocity, moment.m_angles, false, {} };
			return true;
		}

		// the moments' ticks differ: after is the first past tick.
		const demos::demo_moment_t& from  = *( after - 1 );
		const demos::demo_moment_t& to    = *after;
		const float                 ticks = static_cast< float >( to.m_tick - from.m_tick );
		const vector_t              step{ to.m_position.m_x - from.m_position.m_x, to.m_position.m_y - from.m_position.m_y, to.m_position.m_z - from.m_position.m_z };
		const float                 per_second = ticks_per_second / ticks;
		if( std::hypot( step.m_x, step.m_y, step.m_z ) * per_second >= fastest ) {
			path = { from.m_position, from.m_velocity, from.m_angles, true, to.m_position };
			return true;
		}

		const float part = static_cast< float >( tick - from.m_tick ) / ticks;
		path             = { { from.m_position.m_x + step.m_x * part, from.m_position.m_y + step.m_y * part, from.m_position.m_z + step.m_z * part },
		                     { step.m_x * per_second, step.m_y * per_second, step.m_z * per_second },
		                     from.m_angles,
		                     false,
		                     {} };
		return true;
	}

	bool just_crossed( const std::vector< demos::demo_moment_t >& moments, std::int32_t tick, vector_t& near_side ) noexcept {
		auto out = std::upper_bound( moments.begin( ), moments.end( ), tick, []( std::int32_t wanted, const demos::demo_moment_t& moment ) {
			return wanted < moment.m_tick;
		} );
		for( ; out - moments.begin( ) >= 2 && tick - ( out - 1 )->m_tick <= crossing_late; --out ) {
			const demos::demo_moment_t& in    = *( out - 2 );
			const demos::demo_moment_t& past  = *( out - 1 );
			const float                 ticks = static_cast< float >( std::max( past.m_tick - in.m_tick, 1 ) );
			if( apart( past.m_position, in.m_position ) * ticks_per_second >= fastest * ticks ) {
				near_side = in.m_position;
				return true;
			}
		}
		return false;
	}

	bool sync_side( const path_t& path, const vector_t& player ) noexcept {
		return !path.m_portal || apart( player, path.m_position ) <= apart( player, path.m_through );
	}

	bool drifted( const vector_t& position, const vector_t& recorded, std::int32_t reach ) noexcept {
		if( reach <= 0 )
			return true;

		const float x = position.m_x - recorded.m_x, y = position.m_y - recorded.m_y, z = position.m_z - recorded.m_z;
		return x * x + y * y + z * z > static_cast< float >( reach ) * static_cast< float >( reach );
	}

	vector_t steer_velocity( const vector_t& position, const vector_t& velocity, const path_t& path, float steered_up ) noexcept {
		constexpr float pull = ticks_per_second / static_cast< float >( steer_ticks );
		return { path.m_velocity.m_x + ( path.m_position.m_x - position.m_x ) * pull, path.m_velocity.m_y + ( path.m_position.m_y - position.m_y ) * pull,
		         velocity.m_z - steered_up + ( path.m_position.m_z - position.m_z ) * pull };
	}

	bool syncs( const demos::usercmd_t& command, const demos::usercmd_t* before ) noexcept {
		const std::uint32_t held = before ? before->m_buttons : 0u;
		return ( command.m_buttons & ~held & sync_buttons ) != 0;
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

	bool view_at( const std::vector< demos::demo_usercmd_t >& commands, const std::vector< demos::demo_moment_t >& moments, std::int32_t moments_lag, std::int32_t tick,
	              vector_t& angles ) noexcept {
		const demos::demo_usercmd_t* command = demos::usercmd_at( commands, tick );
		if( !command )
			return false;

		const std::int32_t moment_tick = tick - moments_lag;
		const auto         moment      = std::lower_bound( moments.begin( ), moments.end( ), moment_tick, []( const demos::demo_moment_t& one, std::int32_t wanted ) {
            return one.m_tick < wanted;
        } );
		angles                         = moment != moments.end( ) && moment->m_tick == moment_tick ? moment->m_angles : command->m_command.m_angles;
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
		return { from.m_x + ( to.m_x - from.m_x ) * part, from.m_y + yaw * part, from.m_z + ( to.m_z - from.m_z ) * part };
	}

	bool view_at( const std::vector< demos::demo_usercmd_t >& commands, const std::vector< demos::demo_moment_t >& moments, std::int32_t moments_lag, double tick,
	              vector_t& angles ) noexcept {
		const auto whole = static_cast< std::int32_t >( std::floor( tick ) );
		vector_t   next{ };
		if( !view_at( commands, moments, moments_lag, whole, angles ) )
			return false;

		// between two packets a server step apart, the way from one's view to
		// the other's (#922): a command's angles between them are a tick off
		// the packets', so going through them held the view half the step.
		const double wanted = tick - static_cast< double >( moments_lag );
		const auto   after  = std::upper_bound( moments.begin( ), moments.end( ), wanted, []( double at, const demos::demo_moment_t& moment ) {
            return at < static_cast< double >( moment.m_tick );
        } );
		if( after != moments.begin( ) && after != moments.end( ) && after->m_tick - ( after - 1 )->m_tick <= max_step ) {
			const demos::demo_moment_t& from = *( after - 1 );
			path_t                      step{ };
			const double                part = ( wanted - static_cast< double >( from.m_tick ) ) / static_cast< double >( after->m_tick - from.m_tick );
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
		path.m_position = { path.m_position.m_x + ( next.m_position.m_x - path.m_position.m_x ) * part, path.m_position.m_y + ( next.m_position.m_y - path.m_position.m_y ) * part,
		                    path.m_position.m_z + ( next.m_position.m_z - path.m_position.m_z ) * part };
		return true;
	}

	double drawn_tick( std::int32_t newest, std::int32_t step, float since ) noexcept {
		const double into = std::min( static_cast< double >( since ) * static_cast< double >( ticks_per_second ), static_cast< double >( step ) );
		return static_cast< double >( newest - step ) + into;
	}

	bool signal_command( const demos::demo_signal_t& signal, std::int32_t slot, const vector_t& angles, std::string& command ) {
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
			std::snprintf( line, sizeof( line ), "cmd%d signify %s -1 %.2f %.2f %.2f %.2f %.3f %.3f %.3f", player, signal.m_name, static_cast< double >( signal.m_delay ),
			               static_cast< double >( signal.m_position.m_x ), static_cast< double >( signal.m_position.m_y ), static_cast< double >( signal.m_position.m_z ),
			               static_cast< double >( signal.m_normal.m_x ), static_cast< double >( signal.m_normal.m_y ), static_cast< double >( signal.m_normal.m_z ) );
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
		const double     pitch = static_cast< double >( angles.m_x ) * degrees, yaw = static_cast< double >( angles.m_y ) * degrees;
		const double     reach = static_cast< double >( point_reach );
		const double     ahead[ 3 ]{ std::cos( pitch ) * std::cos( yaw ) * reach, std::cos( pitch ) * std::sin( yaw ) * reach, -std::sin( pitch ) * reach };
		const double     right[ 3 ]{ -std::sin( yaw ) * side, std::cos( yaw ) * side, 0.0 };
		const double     up[ 3 ]{ std::sin( pitch ) * std::cos( yaw ) * side, std::sin( pitch ) * std::sin( yaw ) * side, std::cos( pitch ) * side };
		const char*      partner = player_script( slot );
		std::snprintf( line, sizeof( line ),
		               "cmd1 script {::p2sr_e<-%s} {::p2sr_s<-p2sr_e.EyePosition()} {::p2sr_a<-Vector(%.2f,%.2f,%.2f)} {::p2sr_b<-Vector(%.2f,%.2f,%.2f)} "
		               "{::p2sr_c<-Vector(%.2f,%.2f,%.2f)}\n",
		               partner, ahead[ 0 ], ahead[ 1 ], ahead[ 2 ], ahead[ 0 ] + right[ 0 ], ahead[ 1 ] + right[ 1 ], ahead[ 2 ] + right[ 2 ], ahead[ 0 ] + up[ 0 ],
		               ahead[ 1 ] + up[ 1 ], ahead[ 2 ] + up[ 2 ] );
		command = line;
		command += "cmd1 script {::p2sr_p<-p2sr_s+p2sr_a*TraceLine(p2sr_s,p2sr_s+p2sr_a,p2sr_e)} "
		           "{::p2sr_n<-(p2sr_s+p2sr_b*TraceLine(p2sr_s,p2sr_s+p2sr_b,p2sr_e)-p2sr_p).Cross(p2sr_s+p2sr_c*TraceLine(p2sr_s,p2sr_s+p2sr_c,p2sr_e)-p2sr_p)}\n";
		// the ping goes back through a point_clientcommand aimed at the
		// player: the client doesn't know signify, so it passes the line on
		// to the server as that splitscreen player's (a cmd2 the server sends
		// is refused, docs/re/coop.md).
		std::snprintf( line, sizeof( line ),
		               "cmd1 script {if(p2sr_n.Norm()<0.001)::p2sr_n=Vector(0,0,1)} {if(p2sr_n.Dot(p2sr_a)>0)::p2sr_n=p2sr_n*-1} "
		               R"({::p2sr_q<-Entities.CreateByClassname("point_clientcommand")} )"
		               R"({EntFireByHandle(p2sr_q,"Command","signify %s -1 0 "+p2sr_p.x+" "+p2sr_p.y+" "+p2sr_p.z+" "+p2sr_n.x+" "+p2sr_n.y+" "+p2sr_n.z,0,p2sr_e,p2sr_e)} )"
		               R"({EntFireByHandle(p2sr_q,"Kill","",0.1,null,null)})",
		               signal.m_name );
		command += line;
		return true;
	}

	const char* player_script( std::int32_t slot ) noexcept {
		return slot == 0 ? R"(Entities.FindByClassname(null,"player"))" : R"(Entities.FindByClassname(Entities.FindByClassname(null,"player"),"player"))";
	}

	std::size_t first_signal( const std::vector< partner_signal_t >& signals, std::int32_t tick ) noexcept {
		const auto found = std::lower_bound( signals.begin( ), signals.end( ), tick, []( const partner_signal_t& signal, std::int32_t wanted ) {
			return signal.m_tick < wanted;
		} );
		return static_cast< std::size_t >( found - signals.begin( ) );
	}

	bool carriable( const char* class_name ) noexcept {
		constexpr const char* classes[]{ "prop_weighted_cube", "prop_monster_box", "npc_portal_turret_floor", "prop_glass_futbol", "prop_exploding_futbol" };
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
			const auto from = std::lower_bound( one->m_path.begin( ), one->m_path.end( ), one->m_held, []( const demos::demo_moment_t& point, std::int32_t tick ) {
				return point.m_tick < tick;
			} );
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
			partner_held_t span{ one.m_entity, one.m_picked, one.m_dropped >= 0 ? one.m_dropped : std::numeric_limits< std::int32_t >::max( ), {} };
			span.m_moved  = one.m_moved;
			span.m_coming = one.m_coming;
			copy_text( span.m_name, sizeof( span.m_name ), one.m_name );
			for( const demos::demo_moment_t& point : one.m_path ) {
				if( point.m_tick <= one.m_held )
					span.m_path.push_back( point );
			}
			if( !span.m_path.empty( ) )
				held.push_back( std::move( span ) );
		}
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

	vector_t held_in_front( const path_t& then, const vector_t& object, const path_t& to ) noexcept {
		const view_basis_t from = view_basis( then.m_angles );
		const vector_t     offset{ object.m_x - then.m_position.m_x, object.m_y - then.m_position.m_y, object.m_z - then.m_position.m_z - eye_height };
		const float        forward = dot( offset, from.m_forward ), left = dot( offset, from.m_left ), up = dot( offset, from.m_up );
		const view_basis_t at = view_basis( to.m_angles );
		return { to.m_position.m_x + forward * at.m_forward.m_x + left * at.m_left.m_x + up * at.m_up.m_x,
		         to.m_position.m_y + forward * at.m_forward.m_y + left * at.m_left.m_y + up * at.m_up.m_y,
		         to.m_position.m_z + eye_height + forward * at.m_forward.m_z + left * at.m_left.m_z + up * at.m_up.m_z };
	}

	std::int32_t match_entity( std::int32_t recorded, const vector_t& position, entity_fn_t entity, void* context, float reach ) {
		server_entity_t found{ };
		if( !entity )
			return -1;
		if( entity( context, recorded, found ) && carriable( found.m_class ) && apart( found.m_position, position ) <= std::max( reach, own_reach ) )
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

	bool read_replay( const std::uint8_t* data, std::size_t size, std::int32_t slot, std::int32_t final_ticks, replay_demo_t& demo ) {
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
		to_run_clock( demo.m_commands, demo.m_moments, std::max( demo.m_lag, 0 ) );
		demo.m_timer_start = demos::timer_start_tick( demo.m_runner_states, 1.0f / ticks_per_second );
		demo.m_run_start   = demo.m_timer_start >= 0 ? demo.m_timer_start : run_start_tick( ticks, final_ticks );
		demo.m_last_server = ticks.empty( ) ? -1 : ticks.back( ).m_server;
		load_signals( data, size, slot, demo.m_commands, demo.m_signals );
		std::vector< demos::carried_t > carried;
		demos::read_carried( data, size, carried, &demo.m_taken );
		for( demos::carried_t& one : carried )
			guess_held_path( demo.m_moments, one );
		drops_from( carried, demo.m_drops );
		held_from( carried, demo.m_held );
		demos::read_gate_changes( data, size, seen_by( demo.m_robot ), demo.m_gate_changes );
		demo.m_gates = demos::gates_from( demo.m_gate_changes );
		demos::read_presses( data, size, demo.m_presses );
		outcomes_from( demo, nullptr, demo.m_outcomes );
		return !demo.m_commands.empty( ) && !demo.m_moments.empty( ) && demo.m_run_start >= 0;
	}

	bool same_run( std::int32_t last_command, std::int32_t other_last_command ) noexcept {
		return std::abs( last_command - other_last_command ) <= same_run_ticks;
	}

	bool take_timer( std::int32_t other_start, std::int32_t other_last, replay_demo_t& demo ) noexcept {
		if( demo.m_timer_start >= 0 || demo.m_last_server < 0 || other_start < 0 || !same_run( other_last, demo.m_last_server ) )
			return false;

		demo.m_timer_start  = other_start;
		demo.m_run_start    = other_start;
		demo.m_shared_timer = true;
		return true;
	}

	bool share_timer( const std::uint8_t* other, std::size_t size, replay_demo_t& demo ) {
		if( demo.m_timer_start >= 0 )
			return false;

		std::vector< demos::server_tick_t >  ticks;
		std::vector< demos::runner_state_t > states;
		demos::read_server_ticks( other, size, ticks );
		demos::read_runner( other, size, states );
		return !ticks.empty( ) && take_timer( demos::timer_start_tick( states, 1.0f / ticks_per_second ), ticks.back( ).m_server, demo );
	}

	bool share_gates( const std::uint8_t* other, std::size_t size, replay_demo_t& demo ) {
		std::vector< demos::server_tick_t > ticks;
		demos::read_server_ticks( other, size, ticks );
		std::vector< demos::gate_change_t > changes;
		if( ticks.empty( ) || demo.m_last_server < 0 || !same_run( ticks.back( ).m_server, demo.m_last_server ) ||
		    !demos::read_gate_changes( other, size, seen_by( demos::recorded_robot( other, size ) ), changes ) )
			return false;

		demos::merge_changes( demo.m_gate_changes, changes );
		demo.m_gates = demos::gates_from( demo.m_gate_changes );
		return true;
	}

	bool opens( const char* gate, demos::gate_kind_t kind, const char* target, const char* class_name, const char* input, const char* parameter ) noexcept {
		const auto is = []( const char* one, const char* other ) {
			return equal_without_case( one, other );
		};
		const std::size_t length = std::strlen( gate );
		const bool        whole  = is( target, gate );
		switch( kind ) {
		case demos::gate_kind_t::door:
			if( !whole && ( !starts_without_case( target, gate, length ) || target[ length ] != '-' ) )
				return false;
			return is( input, "Open" ) || is( input, "LockOpen" ) || ( is( input, "Disable" ) && is( class_name, "func_brush" ) ) ||
			       ( whole && is( input, "SetAnimation" ) && is( parameter, "open" ) );
		case demos::gate_kind_t::fizzler:
			return whole && is( input, "Disable" );
		case demos::gate_kind_t::mover:
			return whole && ( is( input, "Open" ) || is( input, "Close" ) || is( input, "SetPosition" ) );
		case demos::gate_kind_t::pickup:
			return whole && is( input, "Use" );
		case demos::gate_kind_t::portal:
		case demos::gate_kind_t::catches:
			break;
		}
		return false;
	}

	bool opens( const demos::gate_t& gate, const portal_placed_event_t& event, std::int32_t partner ) noexcept {
		return gate.m_kind == demos::gate_kind_t::portal && event.m_player != partner && event.m_portal + 1 == gate.m_portal &&
		       apart( event.m_position, gate.m_position ) <= portal_reach;
	}

	bool moved_to( const demos::gate_t& gate, const char* class_name, const char* input, const char* parameter ) {
		if( gate.m_kind != demos::gate_kind_t::portal || !equal_without_case( class_name, "prop_portal" ) || !equal_without_case( input, "NewLocation" ) || !parameter )
			return false;
		double      place[ 3 ]{ };
		const char* at = parameter;
		for( double& value : place ) {
			while( *at == ' ' )
				++at;
			const char* end = std::strchr( at, ' ' );
			if( !end || !parse_decimal( std::string( at, end ), value ) )
				return false;
			at = end;
		}
		const vector_t position{ static_cast< float >( place[ 0 ] ), static_cast< float >( place[ 1 ] ), static_cast< float >( place[ 2 ] ) };
		return apart( position, gate.m_position ) <= portal_reach;
	}

	std::int32_t hold_tick( const demos::gate_t& gate, const std::vector< demos::demo_moment_t >& moments ) noexcept {
		const vector_t& at = gate.m_position;
		if( at.m_x == 0.0f && at.m_y == 0.0f && at.m_z == 0.0f )
			return -1;
		const std::int32_t earliest = gate.m_open + hold_after_open;
		const auto         standing = []( const demos::demo_moment_t& moment ) {
            return std::fabs( moment.m_velocity.m_z ) <= standing_speed;
		};
		for( std::size_t index = 0; index < moments.size( ); ++index ) {
			const demos::demo_moment_t& moment = moments[ index ];
			if( moment.m_tick < gate.m_open || apart( moment.m_position, at ) > gate_reach )
				continue;
			// in the air there (#964: Lasers' orange hops up to airlock door
			// 1), the last moment before on the ground: waiting in the air
			// it would fall off its run.
			if( index > 0 && !( standing( moments[ index - 1 ] ) && standing( moment ) ) ) {
				for( std::size_t before = index; before-- > 0 && moments[ before ].m_tick >= earliest; ) {
					if( standing( moments[ before ] ) )
						return moments[ before ].m_tick;
				}
			}
			return std::max( moment.m_tick - 1, earliest );
		}
		return -1;
	}

	void guess_held_path( const std::vector< demos::demo_moment_t >& moments, demos::carried_t& carried ) {
		if( !carried.m_path.empty( ) )
			return;
		for( const demos::demo_moment_t& moment : moments ) {
			if( moment.m_tick < carried.m_picked || moment.m_tick > carried.m_held )
				continue;
			const vector_t       forward = view_basis( moment.m_angles ).m_forward;
			demos::demo_moment_t point{ };
			point.m_tick         = moment.m_tick;
			point.m_command_tick = moment.m_tick;
			point.m_position     = { moment.m_position.m_x + forward.m_x * held_distance, moment.m_position.m_y + forward.m_y * held_distance,
			                         moment.m_position.m_z + eye_height + forward.m_z * held_distance };
			point.m_angles       = moment.m_angles;
			carried.m_path.push_back( point );
		}
	}

	std::int32_t portal_owner( robot_t robot ) noexcept {
		return robot == robot_t::blue ? 1 : robot == robot_t::orange ? 2
		                                                             : 0;
	}

	namespace {
		// owner's portal up at tick nearest to at, within gate_reach; null
		// for none.
		const demos::gate_t* portal_near( const std::vector< demos::gate_t >& gates, std::int32_t owner, std::int32_t tick, const vector_t& at ) noexcept {
			const demos::gate_t* nearest = nullptr;
			float                best    = gate_reach;
			for( const demos::gate_t& gate : gates ) {
				if( gate.m_kind != demos::gate_kind_t::portal || gate.m_owner != owner || gate.m_open > tick || ( gate.m_close >= 0 && gate.m_close <= tick ) )
					continue;
				const float away = apart( gate.m_position, at );
				if( away <= best ) {
					best    = away;
					nearest = &gate;
				}
			}
			return nearest;
		}

		// a portal is fired this long before it is placed at most.
		constexpr std::int32_t shot_lead{ 30 };

		// the start of the press of the button that fired a portal (attack
		// the first, attack2 the second) placed at placed; placed itself when
		// the commands don't show one.
		std::int32_t shot_tick( const std::vector< demos::demo_usercmd_t >& commands, std::int32_t portal, std::int32_t placed ) noexcept {
			const std::uint32_t button = portal == 2 ? button_attack2 : button_attack;
			auto                at     = std::upper_bound( commands.begin( ), commands.end( ), placed, []( std::int32_t wanted, const demos::demo_usercmd_t& one ) {
                return wanted < one.m_tick;
            } );
			std::int32_t        shot   = placed;
			while( at != commands.begin( ) ) {
				--at;
				if( at->m_tick < placed - shot_lead )
					break;
				if( ( at->m_command.m_buttons & button ) != 0 )
					shot = at->m_tick;
				else if( shot != placed )
					break;
			}
			return shot;
		}

		// the last moment on the ground from earliest to latest, or latest;
		// -1 when latest is before earliest.
		std::int32_t standing_tick( const std::vector< demos::demo_moment_t >& moments, std::int32_t earliest, std::int32_t latest ) noexcept {
			if( latest < earliest )
				return -1;
			auto at = std::upper_bound( moments.begin( ), moments.end( ), latest, []( std::int32_t wanted, const demos::demo_moment_t& one ) {
				return wanted < one.m_tick;
			} );
			while( at != moments.begin( ) ) {
				--at;
				if( at->m_tick < earliest )
					break;
				if( std::fabs( at->m_velocity.m_z ) <= standing_speed )
					return at->m_tick;
			}
			return latest;
		}

		void add_hold( std::vector< run_hold_t >& holds, std::int32_t tick, const demos::gate_t& gate, std::int32_t after, bool step ) {
			if( tick >= 0 )
				holds.push_back( { tick, gate, std::clamp( after, 0, gate_settle ), step } );
		}
	}

	void run_holds( const replay_demo_t& demo, std::vector< run_hold_t >& holds ) {
		holds.clear( );
		const std::vector< demos::gate_t >&        gates   = demo.m_gates;
		const std::vector< demos::demo_moment_t >& moments = demo.m_moments;

		// doors, fizzlers and movers (#963, #964).
		for( const demos::gate_t& gate : gates ) {
			if( gate.m_kind == demos::gate_kind_t::portal || gate.m_open <= demo.m_run_start )
				continue;
			const std::int32_t tick = hold_tick( gate, moments );
			add_hold( holds, tick, gate, tick - gate.m_open, false );
		}

		// before a press the run made after the other player's (#1032).
		std::vector< press_pair_t > pairs;
		press_pairs( demo, pairs );
		for( const press_pair_t& pair : pairs ) {
			if( pair.m_theirs && pair.m_other.m_open <= pair.m_use )
				add_hold( holds, standing_tick( moments, pair.m_use - depends_window, pair.m_use - 1 ), pair.m_other, pair.m_use - pair.m_other.m_open, true );
		}

		const std::int32_t own   = portal_owner( demo.m_robot );
		const std::int32_t other = own == 1 ? 2 : own == 2 ? 1
		                                                   : 0;
		if( other == 0 ) {
			std::stable_sort( holds.begin( ), holds.end( ), []( const run_hold_t& left, const run_hold_t& right ) {
				return left.m_tick < right.m_tick;
			} );
			return;
		}

		// the other robot's portals the path went through: a jump between
		// two moments too fast to be walked, from by one of its portals to
		// by the other (#965).
		for( std::size_t index = 1; index < moments.size( ); ++index ) {
			const demos::demo_moment_t& from = moments[ index - 1 ];
			const demos::demo_moment_t& to   = moments[ index ];
			if( to.m_tick <= from.m_tick || from.m_tick <= demo.m_run_start ||
			    apart( from.m_position, to.m_position ) * ticks_per_second < fastest * static_cast< float >( to.m_tick - from.m_tick ) )
				continue;
			const demos::gate_t* entry = portal_near( gates, other, from.m_tick, from.m_position );
			const demos::gate_t* exit  = portal_near( gates, other, from.m_tick, to.m_position );
			if( !entry || !exit || entry == exit )
				continue;
			demos::gate_t both      = *entry;
			both.m_open             = std::max( entry->m_open, exit->m_open );
			const std::int32_t tick = std::min( hold_tick( both, moments ), from.m_tick );
			add_hold( holds, tick, *entry, 0, false );
			add_hold( holds, tick, *exit, 0, false );
		}

		// before each of its own portal shots, what the other robot did just
		// before: its portals and the named objects it picked up (#965,
		// Lasers' stairs: orange's shot finishes the laser's path once blue
		// took turret 2 out of it).
		for( const demos::gate_t& gate : gates ) {
			if( gate.m_kind != demos::gate_kind_t::portal || gate.m_owner != own || gate.m_open <= demo.m_run_start )
				continue;
			const std::int32_t shot = shot_tick( demo.m_commands, gate.m_portal, gate.m_open );
			for( const demos::gate_t& before : gates ) {
				if( before.m_kind == demos::gate_kind_t::portal && before.m_owner == other && before.m_open < shot && before.m_open >= shot - depends_window )
					add_hold( holds, standing_tick( moments, before.m_open + hold_after_open, shot - 1 ), before, shot - 1 - before.m_open, true );
			}
			for( std::size_t at = 0; at < demo.m_taken.size( ); ++at ) {
				const demos::taken_t& taken = demo.m_taken[ at ];
				if( !taken.m_name[ 0 ] || taken.m_tick >= shot || taken.m_tick < shot - depends_window )
					continue;
				// taken again since: the later pickup counts.
				const bool again = std::any_of( demo.m_taken.begin( ) + static_cast< std::ptrdiff_t >( at ) + 1, demo.m_taken.end( ), [ & ]( const demos::taken_t& later ) {
					return later.m_tick < shot && std::strcmp( later.m_name, taken.m_name ) == 0;
				} );
				if( again )
					continue;
				demos::gate_t picked{ };
				copy_text( picked.m_name, sizeof( picked.m_name ), taken.m_name );
				picked.m_kind  = demos::gate_kind_t::pickup;
				picked.m_open  = taken.m_tick;
				picked.m_close = -1;
				add_hold( holds, standing_tick( moments, taken.m_tick + hold_after_open, shot - 1 ), picked, shot - 1 - taken.m_tick, true );
			}
		}
		std::stable_sort( holds.begin( ), holds.end( ), []( const run_hold_t& left, const run_hold_t& right ) {
			return left.m_tick < right.m_tick;
		} );
	}

	Replay::~Replay( ) {
		clear( );
	}

	void Replay::set_sources( const replay_sources_t& sources, const char* name ) {
		clear( );
		m_sources     = sources;
		m_name        = name;
		m_move_failed = false;
	}

	void Replay::set_slot( std::int32_t slot ) {
		if( slot != m_slot )
			release( );
		m_slot = slot;
	}

	void Replay::load( const std::string& path, std::int32_t slot, std::int32_t final_ticks, const std::string& other ) {
		join_loader( );
		set_slot( slot );
		forget( );
		m_loader = std::thread( [ this, path, slot, final_ticks, other ] {
			std::string bytes;
			m_load_ok = read_file( path, bytes, max_demo_bytes ) &&
			            read_replay( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ), slot, final_ticks, m_load );
			if( m_load_ok && !other.empty( ) && read_file( other, bytes, max_demo_bytes ) ) {
				share_timer( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ), m_load );
				share_gates( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ), m_load );
				share_outcomes( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ), m_load );
			}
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
		for( const partner_held_t& held : m_demo.m_held ) {
			replay_hold_t wait{ };
			if( !catch_hold( m_demo, held, wait.m_tick, wait.m_gate.m_position ) )
				continue;
			wait.m_ticks       = -1;
			wait.m_gate.m_kind = demos::gate_kind_t::catches;
			std::snprintf( wait.m_gate.m_name, sizeof( wait.m_gate.m_name ), "its catch at run tick %d", held.m_from );
			insert_hold( wait );
		}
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
		m_last_sync  = -1;
		m_shot_from = m_shot_fire = m_shot_decided = -1;
		m_command_tick                             = -1;
		m_steered_up                               = 0.0f;
		m_view_tick                                = -1;
		m_signal_tick                              = -1;
		m_next_signal                              = 0;
		m_drop_tick                                = -1;
		m_next_drop                                = 0;
		m_shift                                    = 0;
		m_skipped                                  = 0;
		m_skip_from                                = -1;
		m_clock_tick                               = -1;
		m_idling                                   = false;
		m_idle_easing                              = 0;
		m_clearing                                 = false;
		m_aside                                    = false;
		m_run_pull_backs                           = 0;
		for( replay_hold_t& hold : m_holds ) {
			hold.m_opened  = -1;
			hold.m_waited  = 0;
			hold.m_open    = false;
			hold.m_waiting = false;
			hold.m_mover   = { };
		}
		for( partner_drop_t& drop : m_demo.m_drops ) {
			drop.m_ours    = -2;
			drop.m_checked = false;
		}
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
		if( !m_source_set )
			m_source_set = m_slot >= 0 && m_sources.m_set_source && m_sources.m_set_source( m_sources.m_context, m_slot, &command_for, this );
		return m_source_set;
	}

	void Replay::hold( std::int32_t tick, std::int32_t ticks ) {
		replay_hold_t hold{ };
		hold.m_tick  = tick;
		hold.m_ticks = ticks;
		insert_hold( hold );
	}

	void Replay::hold( std::int32_t tick, const demos::gate_t& gate, std::int32_t after ) {
		replay_hold_t hold{ };
		hold.m_tick  = tick;
		hold.m_ticks = -1;
		hold.m_after = std::max( after, 0 );
		hold.m_gate  = gate;
		hold.m_twin  = gate.m_kind == demos::gate_kind_t::mover && has_twin( m_demo, gate );
		insert_hold( hold );
	}

	void Replay::insert_hold( replay_hold_t hold ) {
		hold.m_opened = -1;
		const auto at = std::upper_bound( m_holds.begin( ), m_holds.end( ), hold.m_tick, []( std::int32_t wanted, const replay_hold_t& one ) {
			return wanted < one.m_tick;
		} );
		m_holds.insert( at, hold );
	}

	void Replay::gate_opened( const char* target, const char* class_name, const char* input, std::int32_t server_tick, const char* parameter ) {
		for( replay_hold_t& hold : m_holds ) {
			if( hold.m_open || hold.m_ticks >= 0 || hold.m_opened >= 0 ||
			    !( opens( hold.m_gate.m_name, hold.m_gate.m_kind, target, class_name, input, parameter ) || moved_to( hold.m_gate, class_name, input, parameter ) ) )
				continue;
			hold.m_opened = server_tick;
			console_detail( "[p2sr] %s: %s opened at server tick %d (%s on %s); the run waits for it at run tick %d, %d ticks after it opens\n", m_name, hold.m_gate.m_name,
			                server_tick, input, target, hold.m_tick, hold.m_after );
		}
	}

	bool too_near( const vector_t& one, const vector_t& other ) noexcept {
		return std::hypot( one.m_x - other.m_x, one.m_y - other.m_y ) < player_clearance && std::fabs( one.m_z - other.m_z ) < player_height;
	}

	bool clear_spot( const std::vector< demos::demo_moment_t >& moments, std::int32_t tick, const vector_t& other, vector_t& spot ) noexcept {
		auto moment = std::upper_bound( moments.begin( ), moments.end( ), tick, []( std::int32_t wanted, const demos::demo_moment_t& one ) {
			return wanted < one.m_tick;
		} );
		if( moment == moments.begin( ) )
			return false;
		const vector_t from = std::prev( moment )->m_position;
		for( auto after = moments.end( ); moment != moments.begin( ); after = moment ) {
			--moment;
			if( after != moments.end( ) ) {
				const auto ticks = static_cast< float >( std::max( after->m_tick - moment->m_tick, 1 ) );
				if( apart( after->m_position, moment->m_position ) * ticks_per_second >= fastest * ticks )
					return false;
			}
			if( apart( moment->m_position, from ) > clear_back_reach )
				return false;
			if( std::fabs( moment->m_velocity.m_z ) <= standing_speed && !too_near( moment->m_position, other ) ) {
				spot = moment->m_position;
				return true;
			}
		}
		return false;
	}

	namespace {
		// a gate the other player waits at: one they open, not a portal or a pickup.
		bool waited_at( demos::gate_kind_t kind ) noexcept {
			return kind == demos::gate_kind_t::door || kind == demos::gate_kind_t::fizzler || kind == demos::gate_kind_t::mover;
		}
	}

	const replay_hold_t* skip_hold( const std::vector< replay_hold_t >& holds, const std::vector< demos::demo_moment_t >& moments, std::int32_t from,
	                                const vector_t& player ) noexcept {
		for( const replay_hold_t& hold : holds ) {
			if( hold.m_tick <= from )
				continue;
			if( hold.m_ticks < 0 && waited_at( hold.m_gate.m_kind ) ) {
				path_t path{ };
				if( apart( player, hold.m_gate.m_position ) <= skip_reach || ( path_at( moments, hold.m_tick, path ) && apart( player, path.m_position ) <= skip_reach ) )
					return &hold;
			}
			if( !hold.m_open && ( hold.m_ticks >= 0 || hold.m_opened < 0 ) )
				return nullptr;
		}
		return nullptr;
	}

	bool catch_hold( const replay_demo_t& demo, const partner_held_t& held, std::int32_t& tick, vector_t& place ) noexcept {
		const std::vector< demos::demo_moment_t >& flight = held.m_coming;
		if( flight.empty( ) || held.m_from <= demo.m_run_start || held.m_path.empty( ) ||
		    apart( flight.front( ).m_position, held.m_path.front( ).m_position ) < catch_travel )
			return false;
		tick = standing_tick( demo.m_moments, std::max( flight.front( ).m_tick, held.m_from - demos::catch_window ), held.m_from - catch_lead );
		path_t object{ }, player{ };
		if( tick <= demo.m_run_start || !path_at( flight, tick, object ) || !path_at( demo.m_moments, tick, player ) ||
		    apart( player.m_position, object.m_position ) < catch_apart )
			return false;
		place = object.m_position;
		return true;
	}

	std::int32_t skip_landing( const replay_demo_t& demo, const std::vector< replay_hold_t >& holds, std::int32_t from, std::int32_t to ) noexcept {
		std::int32_t stop = to;
		// its own shots and uses.
		const std::vector< demos::demo_usercmd_t >& commands = demo.m_commands;
		const auto                                  after    = std::upper_bound( commands.begin( ), commands.end( ), from, []( std::int32_t wanted, const demos::demo_usercmd_t& one ) {
            return wanted < one.m_tick;
        } );
		for( auto command = after; command != commands.end( ) && command->m_tick <= stop; ++command ) {
			if( syncs( command->m_command, command == commands.begin( ) ? nullptr : &std::prev( command )->m_command ) ) {
				stop = command->m_tick - skip_lead;
				break;
			}
		}
		// a gate it may open itself.
		for( const demos::gate_t& gate : demo.m_gates ) {
			if( gate.m_open <= from || gate.m_open > stop + skip_lead || !waited_at( gate.m_kind ) )
				continue;
			const bool held = std::any_of( holds.begin( ), holds.end( ), [ & ]( const replay_hold_t& hold ) {
				return std::strcmp( hold.m_gate.m_name, gate.m_name ) == 0;
			} );
			if( !held )
				stop = std::min( stop, gate.m_open - skip_lead );
		}
		// what it picks up later: the world's clock doesn't skip, so an
		// object the run took while it had only just stopped moving (a
		// dropper's cube that the partner's own press made, #1026) would
		// still be on its way. the skip gains at most the time it lay still
		// before the pickup, less the lead.
		for( const partner_held_t& held : demo.m_held ) {
			if( held.m_from > from && held.m_moved > demo.m_run_start )
				stop = std::min( stop, from + ( held.m_from - held.m_moved ) - skip_lead );
		}
		// on the ground there.
		auto moment = std::upper_bound( demo.m_moments.begin( ), demo.m_moments.end( ), stop, []( std::int32_t wanted, const demos::demo_moment_t& one ) {
			return wanted < one.m_tick;
		} );
		while( moment != demo.m_moments.begin( ) ) {
			--moment;
			if( moment->m_tick - from < skip_least )
				return -1;
			if( std::fabs( moment->m_velocity.m_z ) <= standing_speed )
				return moment->m_tick;
		}
		return -1;
	}

	std::int32_t Replay::run_tick( std::int32_t server_tick ) const noexcept {
		return run_tick_for( server_tick, m_start_tick, m_demo.m_run_start ) - m_shift + m_skipped;
	}

	// a hold is waited at when the run gets to it from before (a run that
	// jumps past it, a savestate, doesn't go back to it).
	const replay_hold_t* Replay::hold_at( std::int32_t tick ) const noexcept {
		for( const replay_hold_t& hold : m_holds ) {
			if( hold.m_tick > tick )
				break;
			if( !hold.m_open && ( hold.m_waiting || m_clock_tick <= hold.m_tick ) )
				return &hold;
		}
		return nullptr;
	}

	const replay_hold_t* Replay::waiting_at( ) const noexcept {
		for( const replay_hold_t& hold : m_holds ) {
			if( hold.m_waiting && !hold.m_open )
				return &hold;
		}
		return nullptr;
	}

	std::int32_t Replay::held_tick( std::int32_t server_tick ) {
		const std::int32_t tick = run_tick( server_tick );
		for( replay_hold_t& hold : m_holds ) {
			if( hold.m_tick > tick )
				break;
			if( hold.m_open || ( !hold.m_waiting && m_clock_tick > hold.m_tick ) )
				continue;
			const bool catches = hold.m_gate.m_kind == demos::gate_kind_t::catches;
			if( catches && hold.m_opened < 0 && coming( hold.m_gate.m_position ) )
				hold.m_opened = server_tick - 1;
			const bool done = hold.m_ticks >= 0 ? hold.m_waited >= hold.m_ticks : hold.m_opened >= 0 && server_tick - hold.m_opened > hold.m_after;
			if( done ) {
				hold.m_open = true;
				if( hold.m_waiting )
					console_detail( "[p2sr] %s: goes on from run tick %d after waiting %d ticks there (%d in all)\n", m_name, hold.m_tick, hold.m_waited, m_shift );
				continue;
			}
			// the safety net: a gate that doesn't open in our game is given up on.
			if( hold.m_ticks < 0 && hold.m_waited > hold.m_after + ( catches ? catch_give_up : hold_give_up ) ) {
				hold.m_open = true;
				console_detail( "[p2sr] %s: gives up waiting for %s %s at run tick %d: it didn't open in %d ticks (the run got there %d ticks after it opened); goes on (%d "
				                "waited in all)\n",
				                m_name, demos::gate_kind_name( hold.m_gate.m_kind ), hold.m_gate.m_name, hold.m_tick, hold.m_waited, hold.m_after, m_shift );
				continue;
			}
			if( !hold.m_waiting ) {
				hold.m_waiting = true;
				console_detail( "[p2sr] %s: waits at run tick %d for %s\n", m_name, hold.m_tick, hold.m_gate.m_name[ 0 ] ? hold.m_gate.m_name : "its time" );
			}
			const std::int32_t more = tick - hold.m_tick;
			m_shift += more;
			hold.m_waited += more;
			m_clock_tick = hold.m_tick;
			return hold.m_tick;
		}
		m_clock_tick = tick;
		return tick;
	}

	// waiting, it looks where the run looked there, or at the other player
	// when they come near, turning slowly; once it goes on, its view eases
	// back to the run's.
	void Replay::idle( const replay_hold_t* held, const player_state_t& player ) {
		if( !held ) {
			if( m_idling )
				m_idle_easing = view_apart( m_idle_now, m_idle_run ) > idle_turn ? idle_ease : 0;
			else if( m_idle_easing > 0 )
				--m_idle_easing;
			m_idling = false;
			return;
		}
		if( !m_idling ) {
			if( !view_at( m_demo.m_commands, m_demo.m_moments, std::max( m_demo.m_lag, 0 ), held->m_tick, m_idle_run ) )
				return;
			m_idle_now    = m_idle_run;
			m_idling      = true;
			m_idle_easing = 0;
		}
		const bool watching = m_watched.m_known && apart( m_watched.m_position, player.m_position ) <= idle_watch_reach;
		m_idle_now          = turned_toward( m_idle_now, watching ? facing( player.m_position, m_watched.m_position ) : m_idle_run, idle_turn );
	}

	vector_t Replay::idle_view( const vector_t& run ) const noexcept {
		if( m_idling )
			return m_idle_now;
		if( m_idle_easing <= 0 )
			return run;
		return view_between( run, m_idle_now, static_cast< float >( m_idle_easing ) / static_cast< float >( idle_ease ) );
	}

	// the other player waiting skip_after ticks at a gate ahead: the run
	// jumps to where skip_landing says, the holds it passes are done with,
	// and the player is put there, still, with the run's view; not a
	// pull-back. their wait counts while the partner waits at a gate of its
	// own, and it skips once that opens. when it can't, it tries again
	// skip_after later.
	bool Replay::skip_ahead( std::int32_t server_tick, std::int32_t tick, const player_state_t& player ) {
		const replay_hold_t* ahead = m_skip && m_watched.m_known ? skip_hold( m_holds, m_demo.m_moments, tick, m_watched.m_position ) : nullptr;
		if( !ahead ) {
			m_skip_from = -1;
			return false;
		}
		if( m_skip_from < 0 || m_skip_hold != ahead->m_tick ) {
			m_skip_from = server_tick;
			m_skip_hold = ahead->m_tick;
			return false;
		}
		if( server_tick - m_skip_from < skip_after || hold_at( tick ) )
			return false;
		m_skip_from = server_tick;

		const std::int32_t to = skip_landing( m_demo, m_holds, tick, ahead->m_tick );
		path_t             path{ };
		if( to < 0 || !path_at( m_demo.m_moments, to, path ) || apart( player.m_position, path.m_position ) <= skip_reach )
			return false;
		const vector_t still{ };
		if( !m_sources.m_teleport( m_sources.m_context, m_slot, &path.m_position, &path.m_angles, &still ) )
			return false;
		const char* gate = ahead->m_gate.m_name;
		for( replay_hold_t& hold : m_holds ) {
			if( hold.m_tick > tick && hold.m_tick < to )
				hold.m_open = true;
		}
		m_skipped += to - tick;
		m_clock_tick = to;
		m_player_at  = path.m_position;
		m_steered_up = 0.0f;
		console_detail( "[p2sr] %s: the other player waits at %s ahead: it skips from run tick %d to %d (%d ticks, %d in all)\n", m_name, gate, tick, to, to - tick, m_skipped );
		return true;
	}

	void Replay::timer_ticks( std::int32_t server_tick, std::int32_t ticks ) noexcept {
		if( m_source_set && m_start_tick >= 0 && ticks >= 0 && m_demo.m_timer_start >= 0 ) {
			m_start_tick = server_tick - ticks;
		}
	}

	// the timeline starts over from there, as at the level's start: the
	// clocks and cursors of the run's commands, signals, drops and outcomes
	// kept counting from the old start, and after the move back skipped what
	// they had passed or held syncs off (#1108).
	void Replay::timer_started( std::int32_t tick ) {
		if( !m_source_set || m_start_tick < 0 || tick == m_start_tick )
			return;

		console_detail( "[p2sr] %s: our timer started at server tick %d, the run's at %d: the run plays from there (it played from %d)\n", m_name, tick,
		                m_demo.m_run_start, m_start_tick );
		start( tick );
	}

	void Replay::give_moves_back( ) {
		if( m_moves_off && m_sources.m_set_moves )
			m_sources.m_set_moves( m_sources.m_context, m_slot, true );
		m_moves_off = false;
	}

	void Replay::release( ) {
		give_moves_back( );
		if( m_source_set && m_sources.m_set_source )
			m_sources.m_set_source( m_sources.m_context, m_slot, nullptr, nullptr );
		m_source_set = false;
		m_start_tick = -1;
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
		m_last_tick = m_last_sync = m_signal_tick = m_drop_tick = m_command_tick = m_view_tick = -1;
		m_shot_from = m_shot_fire = m_shot_decided = -1;
		m_steered_up                               = 0.0f;
		m_next_signal = m_next_drop = m_next_outcome = 0;
		m_outcome_tick                               = -1;
		m_relayed.clear( );
		m_own_portals[ 0 ] = m_own_portals[ 1 ] = { };
		m_heard_tick                            = -1;
		m_outcomes_landed = m_outcomes_delivered = m_outcomes_missed = 0;
		m_outcomes_reported                                          = false;
		m_ended                                                      = false;
		m_pull_backs = m_syncs = m_placed = m_jumps = 0;
		m_holds.clear( );
		m_shift      = 0;
		m_skipped    = 0;
		m_skip_from  = -1;
		m_clock_tick = -1;
	}

	// steered back to the run within the pull-back distance, moved back at
	// once beyond it; at the run's end it stands still. where the run
	// crossed a portal it isn't steered: the portal moves it, and one it
	// missed leaves it beyond the distance.
	follow_t Replay::follow( std::int32_t server_tick, const player_state_t& player, std::int32_t reach, bool signals ) {
		if( !ready( ) || m_start_tick < 0 || server_tick == m_last_tick )
			return follow_t::none;
		const std::int32_t ran = m_last_tick >= 0 ? std::max( server_tick - m_last_tick, 1 ) : 0;
		m_last_tick            = server_tick;
		if( m_ended || !player.m_known ) {
			m_steered_up = 0.0f;
			return follow_t::none;
		}
		// through a portal of its own the player's velocity turns with it,
		// and what the last steer added up and down is in it no more.
		if( ran == 0 || apart( player.m_position, m_player_at ) * ticks_per_second >= fastest * static_cast< float >( ran ) )
			m_steered_up = 0.0f;
		m_player_at = player.m_position;

		const std::int32_t tick = held_tick( server_tick );
		if( tick > m_last_command ) {
			m_ended = true;
			give_moves_back( );
			report_outcomes( );
			return follow_t::ended;
		}
		if( skip_ahead( server_tick, tick, player ) )
			return follow_t::skipped;
		signal( tick, signals );
		place_drops( tick );
		fly( tick );
		press_together( tick, server_tick );
		watch_movers( tick, server_tick );
		outcomes( tick, server_tick );
		hold_objects( tick, player );

		// the server can run fewer of the player's commands in a frame than
		// it runs ticks, and more in the next: where the player is, the run
		// was after the player's newest command, not at the server's tick.
		const std::int32_t at = player_tick( server_tick );
		path_t             path{ };
		const float        steered_up = m_steered_up;
		m_steered_up                  = 0.0f;
		if( !path_at( m_demo.m_moments, at, path ) )
			return follow_t::none;
		// waiting, it stands at the run's place there, not going on with
		// the run's speed.
		const replay_hold_t* held = hold_at( tick );
		idle( held, player );
		if( held ) {
			path.m_velocity = { };
			path.m_portal   = false;
			// never in the other player: with them near where it waits, it
			// waits back along its run where it is clear of them, until they
			// are well away (#965).
			if( m_watched.m_known ) {
				const vector_t& standing = m_clearing ? m_clear_at : path.m_position;
				if( too_near( m_watched.m_position, standing ) ) {
					const bool was = m_clearing;
					m_clearing     = clear_spot( m_demo.m_moments, held->m_tick, m_watched.m_position, m_clear_at );
					if( m_clearing && !was )
						console_detail( "[p2sr] %s: the other player is at its spot at run tick %d; it waits %.0f units back along its run, clear of them\n", m_name,
						                held->m_tick, static_cast< double >( apart( m_clear_at, path.m_position ) ) );
				} else if( m_clearing && apart( m_watched.m_position, path.m_position ) >= 2.0f * player_clearance )
					m_clearing = false;
			}
			if( m_clearing ) {
				path.m_position = m_clear_at;
				m_aside         = true;
			}
		} else {
			m_clearing = false;
			m_aside    = false;
		}
		// placed: where its run is, every tick, with the run's velocity.
		if( placing( ) && place( player, path, ran, at ) )
			return follow_t::none;
		// already in the other player it can't walk out of them: it is put
		// where it waits clear of them, not counted as a pull-back.
		if( m_clearing && too_near( player.m_position, m_watched.m_position ) ) {
			const vector_t still{ };
			m_sources.m_teleport( m_sources.m_context, m_slot, &path.m_position, nullptr, &still );
			return follow_t::none;
		}
		// across a portal the player may be through it already, or not quite
		// at it: the run's packets come every few ticks, the player's moves
		// every tick (#965). near either side it is left to go through.
		// stepping clear of the other player and back it walks.
		// a tick or two behind the run out of one, it is still to go through.
		vector_t   near_side{ };
		const bool behind = !path.m_portal && !m_aside && reach > 0 && just_crossed( m_demo.m_moments, at, near_side ) &&
		                    !drifted( player.m_position, near_side, std::max( reach, portal_slack ) );
		const std::int32_t slack = m_aside && reach > 0         ? static_cast< std::int32_t >( clear_back_reach + player_clearance )
		                           : path.m_portal && reach > 0 ? std::max( reach, portal_slack )
		                                                        : reach;
		if( behind || !drifted( player.m_position, path.m_position, slack ) || ( path.m_portal && !drifted( player.m_position, path.m_through, slack ) ) ) {
			if( !path.m_portal && !behind ) {
				vector_t velocity = steer_velocity( player.m_position, player.m_velocity, path, steered_up );
				if( m_aside ) {
					const float across = std::hypot( velocity.m_x, velocity.m_y );
					if( across > clear_speed ) {
						velocity.m_x *= clear_speed / across;
						velocity.m_y *= clear_speed / across;
					}
				}
				if( m_sources.m_teleport( m_sources.m_context, m_slot, nullptr, nullptr, &velocity ) )
					m_steered_up = velocity.m_z - ( player.m_velocity.m_z - steered_up );
			}
			return follow_t::none;
		}
		if( !m_sources.m_teleport( m_sources.m_context, m_slot, &path.m_position, &path.m_angles, &path.m_velocity ) || reach <= 0 )
			return follow_t::none;

		++m_pull_backs;
		++m_run_pull_backs;
		m_pulled_by = apart( player.m_position, path.m_position );
		console_detail( "[p2sr] %s: pulled back %.0f units at run tick %d, %u so far\n", m_name, static_cast< double >( m_pulled_by ), at, m_pull_backs );
		return follow_t::pulled_back;
	}

	// as p2-practice plays a partner: the game's movement for the player
	// is off (its commands still run, for its view, shots and uses: the
	// server scales only the movement's frame time by it), and each tick it
	// is put where its run had it after its newest command. a step over a
	// portal or further than any run goes in a tick isn't drawn in between,
	// so it is a teleport; every other is drawn smoothly.
	bool Replay::place( const player_state_t& player, const path_t& path, std::int32_t ran, std::int32_t at ) {
		if( !m_moves_off ) {
			if( !m_sources.m_set_moves( m_sources.m_context, m_slot, false ) )
				return false;
			m_moves_off = true;
		}
		// across a portal the run is on its near side until its next moment.
		const vector_t& to   = path.m_position;
		const bool      jump = apart( player.m_position, to ) * ticks_per_second >= fastest * static_cast< float >( std::max( ran, 1 ) );
		if( !jump )
			return m_sources.m_place( m_sources.m_context, m_slot, to, path.m_velocity );
		if( !m_sources.m_teleport( m_sources.m_context, m_slot, &to, nullptr, &path.m_velocity ) )
			return false;
		++m_jumps;
		console_detail( "[p2sr] %s: placed %.0f units away by a teleport at run tick %d, %u so far\n", m_name, static_cast< double >( apart( player.m_position, to ) ), at,
		                m_jumps );
		return true;
	}

	std::int32_t Replay::player_tick( std::int32_t server_tick ) const noexcept {
		const std::int32_t server = run_tick( server_tick );
		return m_command_tick >= m_demo.m_run_start && m_command_tick <= server && server - m_command_tick <= max_step ? m_command_tick : server;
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
		if( !ready( ) || m_start_tick < 0 )
			return;
		if( event.m_player != m_slot ) {
			for( replay_hold_t& hold : m_holds ) {
				if( hold.m_open || hold.m_ticks >= 0 || hold.m_opened >= 0 || !opens( hold.m_gate, event, m_slot ) )
					continue;
				hold.m_opened = event.m_tick;
				console_detail( "[p2sr] %s: %s placed at server tick %d (%.1f %.1f %.1f); the run waits for it at run tick %d, %d ticks after it is placed\n", m_name,
				                hold.m_gate.m_name, event.m_tick, static_cast< double >( event.m_position.m_x ), static_cast< double >( event.m_position.m_y ),
				                static_cast< double >( event.m_position.m_z ), hold.m_tick, hold.m_after );
			}
			return;
		}

		const std::int32_t tick = run_tick( event.m_tick );
		console_detail( "[p2sr] %s: portal %d at %.1f %.1f %.1f, run tick %d\n", m_name, event.m_portal, static_cast< double >( event.m_position.m_x ),
		                static_cast< double >( event.m_position.m_y ), static_cast< double >( event.m_position.m_z ), tick );
		if( event.m_portal == 0 || event.m_portal == 1 )
			m_own_portals[ event.m_portal ] = { event.m_position, true };
		// the run's portal it is (#1004): the same one, near its place, near its time.
		std::vector< partner_outcome_t >& list = m_demo.m_outcomes;
		for( std::size_t index = m_next_outcome; index < list.size( ) && list[ index ].m_tick - outcome_early <= tick; ++index ) {
			partner_outcome_t& outcome = list[ index ];
			if( outcome.m_landed < 0 && outcome.m_delivered < 0 && !outcome.m_missed && portal_lands( outcome, event.m_portal, event.m_position, tick ) ) {
				land( outcome, event.m_tick, "" );
				return;
			}
		}
		for( std::size_t index = m_next_outcome; index < list.size( ) && list[ index ].m_tick - outcome_early <= tick; ++index ) {
			partner_outcome_t& outcome = list[ index ];
			if( outcome.m_landed < 0 && outcome.m_delivered < 0 && !outcome.m_missed && !outcome.m_misplaced && misplaced( outcome, event.m_portal, event.m_position, tick ) ) {
				outcome.m_misplaced = true;
				console_detail( "[p2sr] %s: its shot put %s %.0f units from the run's place; it is placed for it at run tick %d\n", m_name, outcome.m_name,
				                static_cast< double >( apart( event.m_position, outcome.m_position ) ), outcome.m_tick );
				return;
			}
		}
	}

	// the run's pings, countdowns and taunts up to its tick, each once; back
	// in time (a savestate, a restart) they come again, and after a jump
	// ahead the skipped ones don't.
	void Replay::signal( std::int32_t tick, bool on ) {
		const std::vector< partner_signal_t >& signals = m_demo.m_signals;
		if( tick < m_signal_tick )
			m_next_signal = first_signal( signals, tick );
		m_signal_tick = tick;

		while( m_next_signal < signals.size( ) && signals[ m_next_signal ].m_tick <= tick ) {
			const partner_signal_t& played = signals[ m_next_signal++ ];
			if( !on || tick - played.m_tick > signal_late_ticks )
				continue;
			m_sources.m_run( m_sources.m_context, played.m_command.c_str( ) );
			console_detail( "[p2sr] %s: signal at run tick %d: %.40s\n", m_name, played.m_tick, played.m_command.c_str( ) );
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
		path_t path{ };
		if( !path_at( drop.m_path, std::min( tick, drop.m_to ), path ) )
			return;

		if( drop.m_ours == -2 ) {
			drop.m_ours = match_entity( drop.m_entity, path.m_position, m_sources.m_entity, m_sources.m_context );
			server_entity_t ours{ };
			if( drop.m_ours >= 0 && m_sources.m_entity( m_sources.m_context, drop.m_ours, ours ) ) {
				++m_placed;
				console_detail( "[p2sr] %s: the dropped %s (the run's entity %d, ours %d, %.1f units off) goes on the run's path from run tick %d to %d\n", m_name,
				                ours.m_class, drop.m_entity, drop.m_ours, static_cast< double >( apart( ours.m_position, path.m_position ) ), drop.m_from, drop.m_to );
			} else
				console_detail( "[p2sr] %s: nothing of ours near what the run dropped at run tick %d (its entity %d), so it stays where it is\n", m_name, drop.m_from,
				                drop.m_entity );
		}

		server_entity_t ours{ };
		const bool      there = drop.m_ours >= 0 && m_sources.m_entity( m_sources.m_context, drop.m_ours, ours ) && carriable( ours.m_class );
		if( tick >= drop.m_check ) {
			drop.m_checked = true;
			if( there )
				console_detail( "[p2sr] %s: at run tick %d the dropped %s rests at %.1f %.1f %.1f, %.1f units from the run's at %.1f %.1f %.1f\n", m_name, tick, ours.m_class,
				                static_cast< double >( ours.m_position.m_x ), static_cast< double >( ours.m_position.m_y ), static_cast< double >( ours.m_position.m_z ),
				                static_cast< double >( apart( ours.m_position, path.m_position ) ), static_cast< double >( path.m_position.m_x ),
				                static_cast< double >( path.m_position.m_y ), static_cast< double >( path.m_position.m_z ) );
			return;
		}
		if( !there || tick > drop.m_to )
			return;
		if( m_sources.m_move( m_sources.m_context, drop.m_ours, &path.m_position, &path.m_angles, &path.m_velocity ) )
			return;

		drop.m_ours = -1;
		if( !m_move_failed && m_sources.m_problem ) {
			char why[ 160 ];
			std::snprintf( why, sizeof( why ), "%s: what it drops can't be moved in this game, so it lands where the inputs put it", m_name );
			m_sources.m_problem( m_sources.m_context, why );
		}
		m_move_failed = true;
	}

	bool sync_through( const std::vector< demos::demo_moment_t >& moments, std::int32_t tick, const vector_t& player, vector_t& near_side ) noexcept {
		return just_crossed( moments, tick, near_side ) && !drifted( player, near_side, portal_slack );
	}

	// before a recorded shot or use: where the run had the player after the
	// command before it, with the command's own view.
	void Replay::sync( const demos::demo_usercmd_t& recorded ) {
		m_last_sync = recorded.m_tick;
		path_t path{ };
		if( !path_at( m_demo.m_moments, recorded.m_tick - 1, path ) || apart( m_player_at, path.m_position ) <= sync_reach )
			return;
		if( !sync_side( path, m_player_at ) ) {
			console_detail( "[p2sr] %s: through the portal its run crosses at run tick %d already, so it is left there for the shot or use\n", m_name, recorded.m_tick );
			return;
		}
		vector_t   near_side{ };
		const bool through = !path.m_portal && sync_through( m_demo.m_moments, recorded.m_tick - 1, m_player_at, near_side );
		if( !m_sources.m_teleport( m_sources.m_context, m_slot, &path.m_position, &recorded.m_command.m_angles, &path.m_velocity ) )
			return;
		m_steered_up = 0.0f;

		++m_syncs;
		if( through )
			console_detail( "[p2sr] %s: at the portal its run came out of before run tick %d, it follows the run through it\n", m_name, recorded.m_tick );
		console_detail( "[p2sr] %s: put on its run for a shot or use at run tick %d (%.1f %.1f %.1f, %.1f units from where it was), %u so far\n", m_name, recorded.m_tick,
		                static_cast< double >( path.m_position.m_x ), static_cast< double >( path.m_position.m_y ), static_cast< double >( path.m_position.m_z ),
		                static_cast< double >( apart( m_player_at, through ? near_side : path.m_position ) ), m_syncs );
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
		const float closing = ( other.m_velocity.m_x * to.m_x + other.m_velocity.m_y * to.m_y + other.m_velocity.m_z * to.m_z ) / distance;
		return closing > 0.0f && closing * static_cast< float >( shot_wait_most ) / ticks_per_second >= distance - portal_mouth;
	}

	// one of our objects that can be carried is near where the run's was
	// at a catch's wait.
	bool Replay::coming( const vector_t& place ) const {
		server_entity_t found{ };
		if( !m_sources.m_entity )
			return false;
		for( std::int32_t index = 1; index < max_entity_index; ++index ) {
			if( m_sources.m_entity( m_sources.m_context, index, found ) && carriable( found.m_class ) && apart( found.m_position, place ) <= catch_reach )
				return true;
		}
		return false;
	}

	// how long a shot of the run's tick waits, both of the pair placed in our
	// game: the last run's tick it may be fired on, -1 not at all. one with
	// the other player going into the portal it moves would take it from
	// under them (Doors' blue falling into orange's floor portal 2 at 562):
	// until they are through, shot_wait_most at most. one going into the
	// portal that stays comes out of the new one, and the run had the shot
	// land first or after: it isn't fired to land before the run's portal
	// (Infinifling's blue comes out of orange's new portal 1 at 761, a tick
	// early if it lands at 760; on Lasers at 776 orange goes in after blue's
	// portal 2 lands at 777, so nothing waits).
	std::int32_t Replay::shot_until( std::uint32_t buttons, std::int32_t tick ) const noexcept {
		const own_portal_t& one = m_own_portals[ 0 ];
		const own_portal_t& two = m_own_portals[ 1 ];
		if( !one.m_known || !two.m_known || ( buttons & ( button_attack | button_attack2 ) ) == 0 )
			return -1;
		const std::int32_t moved = ( buttons & button_attack ) != 0 ? 0 : 1;
		if( going_into( m_watched, m_own_portals[ moved ].m_position ) )
			return tick + shot_wait_most;
		if( !going_into( m_watched, m_own_portals[ 1 - moved ].m_position ) )
			return -1;
		for( const partner_outcome_t& outcome : m_demo.m_outcomes ) {
			if( outcome.m_kind == outcome_kind_t::portal && outcome.m_portal == moved + 1 && outcome.m_tick >= tick && outcome.m_tick <= tick + outcome_late )
				return outcome.m_tick - 1 > tick ? outcome.m_tick - 1 : -1;
		}
		return -1;
	}

	// a new shot with the other player going into its pair waits (off the
	// command's shot buttons) as shot_until has it; then it is fired with
	// its own view.
	void Replay::wait_shot( const demos::usercmd_t& recorded, const demos::usercmd_t* before, std::int32_t tick, player_command_t& command ) {
		constexpr std::uint32_t shot = button_attack | button_attack2;
		if( tick > m_shot_decided ) {
			m_shot_decided = tick;
			if( m_shot_from < 0 ) {
				const std::uint32_t pressed = recorded.m_buttons & shot & ~( before ? before->m_buttons : 0u );
				if( pressed != 0 && shot_until( pressed, tick ) > tick ) {
					m_shot_from = tick;
					m_shot      = command;
					console_detail( "[p2sr] %s: the other player is going into its portals at run tick %d, so its shot waits (to %d at most)\n", m_name, tick,
					                shot_until( pressed, tick ) );
				}
			} else if( const std::int32_t until = shot_until( m_shot.m_buttons & shot, m_shot_from ); m_shot_fire < 0 && ( until < 0 || tick >= until ) ) {
				m_shot_fire = tick;
				console_detail( "[p2sr] %s: its shot of run tick %d is fired at %d\n", m_name, m_shot_from, tick );
			}
		}
		if( m_shot_from < 0 )
			return;
		if( m_shot_fire >= 0 && tick > m_shot_fire ) {
			m_shot_from = m_shot_fire = -1;
			return;
		}
		if( tick == m_shot_fire ) {
			command.m_buttons |= m_shot.m_buttons & shot;
			command.m_angles = m_shot.m_angles;
		} else if( tick >= m_shot_from )
			command.m_buttons &= ~shot;
	}

	// the command the player made for the run's tick the engine asks
	// about, after putting it on its run for a shot or use; nothing before
	// the run or after it. a batch's older commands come again, so each
	// command syncs once.
	bool Replay::command_for( void* context, std::int32_t tick, player_command_t& command ) {
		auto&                                       replay   = *static_cast< Replay* >( context );
		const std::vector< demos::demo_usercmd_t >& commands = replay.m_demo.m_commands;
		if( commands.empty( ) || replay.m_start_tick < 0 )
			return false;

		const std::int32_t run_tick = replay.run_tick( tick );
		if( run_tick < replay.m_demo.m_run_start || run_tick > replay.m_last_command )
			return false;

		// waiting: still, with the run's crouch where it waits and its idle
		// view.
		if( const replay_hold_t* hold = replay.hold_at( run_tick ) ) {
			const demos::demo_usercmd_t* there = demos::usercmd_at( commands, hold->m_tick );
			if( !there )
				return false;
			command               = { };
			command.m_angles      = replay.idle_view( there->m_command.m_angles );
			command.m_buttons     = there->m_command.m_buttons & button_duck;
			replay.m_command_tick = std::max( replay.m_command_tick, hold->m_tick );
			return true;
		}

		const demos::demo_usercmd_t* recorded = demos::usercmd_at( commands, run_tick );
		if( !recorded )
			return false;
		replay.m_command_tick          = std::max( replay.m_command_tick, run_tick );
		const demos::usercmd_t* before = recorded == commands.data( ) ? nullptr : &( recorded - 1 )->m_command;
		if( recorded->m_tick > replay.m_last_sync && syncs( recorded->m_command, before ) )
			replay.sync( *recorded );
		command_from( recorded->m_command, command );
		replay.wait_shot( recorded->m_command, before, run_tick, command );
		// a shot or use aims as in the run and ends the easing back (#965: a
		// portal fired right after a wait landed elsewhere).
		if( ( command.m_buttons & ( button_attack | button_attack2 | button_use ) ) != 0 )
			replay.m_idle_easing = 0;
		else
			command.m_angles = replay.idle_view( command.m_angles );
		return true;
	}
}
