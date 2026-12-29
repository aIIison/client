#include "replay.h"

#include "console.h"
#include "demos/demos.h"
#include "falls.h"
#include "files.h"
#include "level_end.h"
#include "maths.h"
#include "press_ticks.h"
#include "text.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <utility>

// reads a run's demos into what a replay plays: the commands and moments on the run's clock, the signals,
// drops, falls, gates and outcomes. Replay::load does it on a thread of its own.
namespace p2sr::recorded_partner {
	namespace {
		// which robot's demo saw a gate change.
		std::uint8_t seen_by( robot_t robot ) noexcept {
			switch( robot ) {
			case robot_t::blue:
				return demos::seen_by_blue;
			case robot_t::orange:
				return demos::seen_by_orange;
			default:
				return 0;
			}
		}

		// the demo's pings, countdowns and taunts as the player's console lines, on
		// the run's clock (a signal's tick is the server's, as the commands').
		void load_signals( const std::uint8_t* data, std::size_t size, std::int32_t slot,
		                   const std::vector< demos::demo_usercmd_t >& commands,
		                   std::vector< partner_signal_t >&            signals ) {
			std::vector< demos::demo_signal_t > read;
			demos::read_signals( data, size, read );

			for( const demos::demo_signal_t& one : read ) {
				vector_t angles{ };

				// a ping without a place looks along the run's view at its tick.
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
	}

	// -- the run's clock --

	std::int32_t run_start_tick( const std::vector< demos::server_tick_t >& ticks, std::int32_t final_ticks,
	                             bool guest ) noexcept {
		if( ticks.empty( ) )
			return -1;

		const std::int32_t first = ticks.front( ).m_server;

		if( final_ticks <= 0 )
			return first;

		// as far before the demo's end as the run and its tail are long.
		const std::int32_t start = ticks.back( ).m_server - demo_tail - final_ticks;

		// a guest that recorded on after its run: its demo starts with the run.
		if( guest && start > first + same_run_ticks )
			return first;

		return std::max( first, start );
	}

	void to_run_clock( std::vector< demos::demo_usercmd_t >& commands, std::vector< demos::demo_moment_t >& moments,
	                   std::int32_t lag ) {
		// the player's own commands, on the tick the server ran them.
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

		// each moment on the tick of the command before it.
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

	// -- its portal trips --

	namespace {
		// the pair the step from one moment to the next is shorter through; null when it isn't.
		struct trip_pair_t {
			const demos::gate_t* m_entry{ };
			const demos::gate_t* m_exit{ };
		};

		template < typename moment_t >
		trip_pair_t pair_between( const std::vector< demos::gate_t >& gates, const moment_t& from,
		                          const moment_t& to ) noexcept {
			trip_pair_t pair{ };

			// placed between two packets, a portal is only up at the later.
			for( const std::int32_t tick : { from.m_tick, to.m_tick } ) {
				if( !pair.m_entry )
					use_distance( gates, tick, raised( from.m_position, middle_height ),
					              raised( to.m_position, middle_height ), &pair.m_entry, &pair.m_exit );
			}

			return pair;
		}

		// marks the robot's own trips: the count also goes up for the other robot's (Buttons), so only a step no
		// player makes, or one that is shorter through a pair, is one.
		template < typename moment_t, typename mark_t >
		void mark_each_trip( std::vector< moment_t >& moments, const std::vector< std::int32_t >& trips,
		                     const std::vector< demos::gate_t >& gates, mark_t mark ) {
			for( const std::int32_t trip : trips ) {
				for( std::size_t index = 1; index < moments.size( ); ++index ) {
					const moment_t& from = moments[ index - 1 ];
					moment_t&       to   = moments[ index ];

					// the trip's tick is its entity packet's, a tick or so from the moments', or the packet after them.
					const bool next_shows = index + 1 < moments.size( ) && moments[ index + 1 ].m_tick >= trip;
					const bool past       = to.m_tick < trip - max_step && !next_shows;

					if( past || from.m_tick > trip + max_step || to.m_tick <= from.m_tick )
						continue;

					const trip_pair_t pair = pair_between( gates, from, to );
					const float       most = jump_reach * static_cast< float >( to.m_tick - from.m_tick );

					if( pair.m_entry || apart( to.m_position, from.m_position ) > most )
						mark( from, to, pair );
				}
			}
		}

		void mark_moment( const demos::demo_moment_t&, demos::demo_moment_t& to, const trip_pair_t& ) noexcept {
			to.m_portal = true;
		}

		// a track's also says where the feet went in and came out.
		void mark_track_moment( const demos::track_moment_t& from, demos::track_moment_t& to,
		                        const trip_pair_t& pair ) noexcept {
			to.m_trip  = true;
			to.m_entry = pair.m_entry ? raised( pair.m_entry->m_position, -middle_height ) : from.m_position;
			to.m_exit  = pair.m_exit ? raised( pair.m_exit->m_position, -middle_height ) : to.m_position;
		}
	}

	void mark_trips( std::vector< demos::demo_moment_t >& moments, const std::vector< std::int32_t >& trips,
	                 const std::vector< demos::gate_t >& gates ) noexcept {
		mark_each_trip( moments, trips, gates, mark_moment );
	}

	void mark_trips( demos::robot_track_t& track, const std::vector< demos::gate_t >& gates ) noexcept {
		mark_each_trip( track.m_moments, track.m_trips, gates, mark_track_moment );
	}

	// -- its signals --

	namespace {
		// a ping where it was in the demo.
		std::string ping_command( const demos::demo_signal_t& signal, int player ) {
			char line[ 512 ];
			std::snprintf( line, sizeof( line ), "cmd%d signify %s -1 %.2f %.2f %.2f %.2f %.3f %.3f %.3f", player,
			               signal.m_name, static_cast< double >( signal.m_delay ),
			               static_cast< double >( signal.m_position.m_x ),
			               static_cast< double >( signal.m_position.m_y ),
			               static_cast< double >( signal.m_position.m_z ), static_cast< double >( signal.m_normal.m_x ),
			               static_cast< double >( signal.m_normal.m_y ), static_cast< double >( signal.m_normal.m_z ) );

			return line;
		}

		// a ping at what the partner of slot looks at now.
		std::string point_command( const demos::demo_signal_t& signal, std::int32_t slot, const vector_t& angles ) {
			// three rays from the eye: along the view, and a little to its side
			// and above, for the surface's normal (facing the eye).
			constexpr double radians = radians_per_degree_v< double >;
			constexpr double side    = 16.0;
			const double     pitch   = static_cast< double >( angles.m_x ) * radians;
			const double     yaw     = static_cast< double >( angles.m_y ) * radians;
			const double     reach   = static_cast< double >( point_reach );

			const double ahead[ 3 ]{ std::cos( pitch ) * std::cos( yaw ) * reach,
			                         std::cos( pitch ) * std::sin( yaw ) * reach, -std::sin( pitch ) * reach };
			const double right[ 3 ]{ -std::sin( yaw ) * side, std::cos( yaw ) * side, 0.0 };
			const double up[ 3 ]{ std::sin( pitch ) * std::cos( yaw ) * side, std::sin( pitch ) * std::sin( yaw ) * side,
			                      std::cos( pitch ) * side };
			const char*  partner = player_script( slot );
			char         line[ 512 ];

			// the player, its eye and the rays. a script statement ends at '}', not ';', which the console takes for
			// its own.
			std::snprintf( line, sizeof( line ),
			               "cmd1 script {::p2sr_e<-%s} {::p2sr_s<-p2sr_e.EyePosition()} {::p2sr_a<-Vector(%.2f,%.2f,%.2f)} "
			               "{::p2sr_b<-Vector(%.2f,%.2f,%.2f)} "
			               "{::p2sr_c<-Vector(%.2f,%.2f,%.2f)}\n",
			               partner, ahead[ 0 ], ahead[ 1 ], ahead[ 2 ], ahead[ 0 ] + right[ 0 ], ahead[ 1 ] + right[ 1 ],
			               ahead[ 2 ] + right[ 2 ], ahead[ 0 ] + up[ 0 ], ahead[ 1 ] + up[ 1 ], ahead[ 2 ] + up[ 2 ] );
			std::string command = line;

			// where they meet the world, and the normal there.
			command += "cmd1 script {::p2sr_p<-p2sr_s+p2sr_a*TraceLine(p2sr_s,p2sr_s+p2sr_a,p2sr_e)} "
			           "{::p2sr_n<-(p2sr_s+p2sr_b*TraceLine(p2sr_s,p2sr_s+p2sr_b,p2sr_e)-p2sr_p).Cross(p2sr_s+p2sr_c*"
			           "TraceLine(p2sr_s,p2sr_s+p2sr_c,p2sr_e)-p2sr_p)}\n";

			// the ping goes back through a point_clientcommand aimed at the player: the client doesn't know signify,
			// so it passes the line on to the server as that splitscreen player's.
			// (a cmd2 the server sends is refused, docs/re/coop.md.)
			std::snprintf(
			    line, sizeof( line ),
			    "cmd1 script {if(p2sr_n.Norm()<0.001)::p2sr_n=Vector(0,0,1)} {if(p2sr_n.Dot(p2sr_a)>0)::p2sr_n=p2sr_n*-1} "
			    R"({::p2sr_q<-Entities.CreateByClassname("point_clientcommand")} )"
			    R"({EntFireByHandle(p2sr_q,"Command","signify %s -1 0 "+p2sr_p.x+" "+p2sr_p.y+" "+p2sr_p.z+" "+p2sr_n.x+" "+p2sr_n.y+" "+p2sr_n.z,0,p2sr_e,p2sr_e)} )"
			    R"({EntFireByHandle(p2sr_q,"Kill","",0.1,null,null)})",
			    signal.m_name );
			command += line;

			return command;
		}
	}

	bool signal_command( const demos::demo_signal_t& signal, std::int32_t slot, const vector_t& angles,
	                     std::string& command ) {
		command.clear( );

		if( ( slot != 0 && slot != 1 ) || !demos::signal_name( signal.m_name ) )
			return false;

		const int player = slot + 1;

		switch( signal.m_kind ) {
		case demos::signal_kind_t::taunt:
			command = "cmd" + std::to_string( player ) + " taunt " + signal.m_name;
			break;
		case demos::signal_kind_t::ping:
			command = ping_command( signal, player );
			break;
		case demos::signal_kind_t::point:
			command = point_command( signal, slot, angles );
			break;
		}

		return true;
	}

	// -- a demo's bytes --

	bool read_replay( const std::uint8_t* data, std::size_t size, std::int32_t slot, std::int32_t final_ticks,
	                  replay_demo_t& demo ) {
		// who recorded it, and where.
		sdk::demoheader_t header{ };

		if( demos::parse_header( data, size, header ) ) {
			copy_text( demo.m_runner, sizeof( demo.m_runner ), header.clientname );
			copy_text( demo.m_map, sizeof( demo.m_map ), header.mapname );
		}

		demo.m_robot = demos::recorded_robot( data, size );

		// the player's commands, places and state.
		std::vector< demos::server_tick_t > ticks;
		demos::read_usercmds( data, size, demo.m_commands );
		demos::read_moments( data, size, demo.m_moments );
		demos::read_server_ticks( data, size, ticks );
		demos::read_runner( data, size, demo.m_runner_states );
		demo.m_lag = demos::command_lag( demo.m_commands, ticks );

		// a guest's: its packets tell when the server ran them.
		if( demo.m_lag > 0 ) {
			demos::read_server_ticks( data, size, demo.m_packets, true );
			demos::take_server_ticks( demo.m_moments, demo.m_packets );
		}

		to_run_clock( demo.m_commands, demo.m_moments, std::max( demo.m_lag, 0 ) );

		// where the run starts.
		demo.m_timer_start = demos::timer_start_tick( demo.m_runner_states, 1.0f / ticks_per_second );
		demo.m_timer_seen  = demos::timer_last_tick( demo.m_runner_states );
		demo.m_run_start   = demo.m_timer_start >= 0 ? demo.m_timer_start
		                                             : run_start_tick( ticks, final_ticks, demo.m_lag > 0 );
		demo.m_last_server = demos::last_server_tick( data, size );

		load_signals( data, size, slot, demo.m_commands, demo.m_signals );

		// the objects it held, dropped and saw fall.
		std::vector< demos::carried_t > carried;
		demos::read_carried( data, size, carried, &demo.m_taken, &demo.m_objects );
		falls_from( demo.m_objects, { }, demo.m_falls );

		for( demos::carried_t& one : carried )
			guess_held_path( demo.m_moments, one );

		drops_from( carried, demo.m_drops );
		held_from( carried, demo.m_held );

		// the world: its doors and portals, bridges, lasers and buttons.
		demos::read_gate_changes( data, size, seen_by( demo.m_robot ), demo.m_gate_changes );
		demo.m_gates = demos::gates_from( demo.m_gate_changes );
		demos::read_carriers( data, size, demo.m_carriers, demo.m_bridges );
		demos::read_laser_strikes( data, size, demo.m_strikes );
		demos::read_presses( data, size, demo.m_presses );

		outcomes_from( demo, nullptr, demo.m_outcomes );

		return !demo.m_commands.empty( ) && !demo.m_moments.empty( ) && demo.m_run_start >= 0;
	}

	// -- the other robot's demo --

	bool same_run( std::int32_t last_command, std::int32_t other_last_command ) noexcept {
		return last_command >= 0 && other_last_command >= 0 &&
		       std::abs( last_command - other_last_command ) <= same_run_ticks;
	}

	bool take_timer( std::int32_t other_start, std::int32_t other_seen, std::int32_t other_last,
	                 replay_demo_t& demo ) noexcept {
		if( other_start < 0 || other_start == demo.m_timer_start || other_seen <= demo.m_timer_seen )
			return false;

		if( !same_run( other_last, demo.m_last_server ) )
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

		// and its lasers' strikes.
		std::vector< demos::laser_strike_t > strikes;
		demos::read_laser_strikes( other, size, strikes );
		demo.m_strikes.insert( demo.m_strikes.end( ), strikes.begin( ), strikes.end( ) );

		return true;
	}

	namespace {
		// what the demos of a run show of its two robots.
		struct run_tracks_t {
			demos::robot_track_t m_partner;
			demos::robot_track_t m_runner;     // by the runner's own demo when there is one
			demos::robot_track_t m_seen;       // then: the runner as the partner's demo saw them
			demos::robot_track_t m_host_view;  // a guest's robot as the host's demo saw it
			bool                 m_has_partner{ };
			bool                 m_has_runner{ };
		};

		const std::uint8_t* data_of( const std::string& bytes ) noexcept {
			return reinterpret_cast< const std::uint8_t* >( bytes.data( ) );
		}

		// the other robot's demo of the run: its timer, gates and outcomes, and
		// its own track of the runner.
		void take_other( const std::string& other, robot_t runner, replay_demo_t& demo, run_tracks_t& tracks ) {
			share_timer( data_of( other ), other.size( ), demo );

			// its own track of the runner is the better one.
			demos::robot_track_t own;

			if( share_gates( data_of( other ), other.size( ), demo ) &&
			    demos::read_robot_track( data_of( other ), other.size( ), runner, own ) ) {
				demos::continue_track( own, tracks.m_runner );
				tracks.m_seen       = std::move( tracks.m_runner );
				tracks.m_runner     = std::move( own );
				tracks.m_has_runner = true;
			}

			// of the two, the guest is the one whose ground the host saw better.
			if( demo.m_lag > 0 )
				demos::read_robot_track( data_of( other ), other.size( ), demo.m_robot, tracks.m_host_view );

			share_outcomes( data_of( other ), other.size( ), demo );
		}

		// what only both tracks tell of the demo: its trips, deaths and presses.
		void take_tracks( replay_demo_t& demo, run_tracks_t& tracks ) {
			const bool guest = demo.m_lag > 0;

			if( tracks.m_has_partner )
				mark_trips( demo.m_moments, tracks.m_partner.m_trips, demo.m_gates );

			if( tracks.m_has_runner )
				mark_trips( tracks.m_runner, demo.m_gates );

			demo.m_deaths        = tracks.m_partner.m_deaths;
			demo.m_runner_deaths = tracks.m_runner.m_deaths;
			strikes_on_held( demo.m_strikes, demo.m_held );
			demos::take_grounds( guest ? tracks.m_partner : tracks.m_runner,
			                     guest ? tracks.m_host_view : tracks.m_seen );
			time_presses( demo, tracks.m_partner );
			turn_views( demo );
		}
	}

	bool read_run_demo( const run_files_t& files, std::int32_t slot, const char* name, replay_demo_t& demo ) {
		std::string bytes;

		if( !read_file( files.m_path, bytes, max_demo_bytes ) ||
		    !read_replay( data_of( bytes ), bytes.size( ), slot, files.m_ticks, demo ) )
			return false;

		// both robots, as this demo shows them.
		const robot_t runner = demo.m_robot == robot_t::blue ? robot_t::orange : robot_t::blue;
		run_tracks_t  tracks;

		tracks.m_has_partner = demos::read_robot_track( data_of( bytes ), bytes.size( ), demo.m_robot,
		                                                tracks.m_partner );
		tracks.m_has_runner  = demos::read_robot_track( data_of( bytes ), bytes.size( ), runner, tracks.m_runner );

		if( !files.m_other.empty( ) && read_file( files.m_other, bytes, max_demo_bytes ) )
			take_other( bytes, runner, demo, tracks );

		// the map's own file, for what its entities link.
		const std::string& root = files.m_game_root;
		const std::string  map  = root.empty( ) ? std::string{ } : demos::map_file( root, demo.m_map );

		demos::map_io_t        map_io;
		const demos::map_io_t* io = !map.empty( ) && demos::read_map_io( map, map_io ) ? &map_io : nullptr;

		take_tracks( demo, tracks );

		if( io )
			find_only_ones( *io, demo.m_held );

		// what the partner needs of the world, and of the runner.
		const demos::robot_track_t* runner_track  = tracks.m_has_runner ? &tracks.m_runner : nullptr;
		const demos::robot_track_t* partner_track = tracks.m_has_partner ? &tracks.m_partner : nullptr;

		if( partner_track )
			build_body( demo, *partner_track, runner_track );

		if( files.m_ways ) {
			build_ways( demo, partner_track, runner_track, io );
			console_detail( "[p2sr] %s: the ground to walk back over: %zu places, %zu boxes in its way, %zu bytes\n", name,
			                demo.m_ways.m_places.size( ), demo.m_ways.m_boxes.size( ), bytes_of( demo.m_ways ) );
		}

		build_links( demo, io, runner_track, partner_track );

		// what the runner uses of the partner's, and what it does about it (Rule 5).
		std::vector< untied_t > untied;

		if( tracks.m_has_partner && tracks.m_has_runner )
			build_relations( demo, io, tracks.m_runner, tracks.m_partner, &untied );

		for( const untied_t& one : untied )
			console_detail( "[p2sr] %s: no tie for the runner's touch of its %s at run tick %d: %s\n", name,
			                thing_kind_name( one.m_touch.m_kind ), one.m_touch.m_first, one.m_why );

		return true;
	}

	// -- on a thread of its own --

	void Replay::load( const run_files_t& files, std::int32_t slot ) {
		join_loader( );
		set_slot( slot );
		forget( );

		run_files_t wanted = files;
		wanted.m_ways      = m_recovers;
		m_load.m_thread    = std::thread( &Replay::load_on_thread, this, wanted, slot );
	}

	void Replay::load_on_thread( const run_files_t& files, std::int32_t slot ) {
		m_load.m_worked = read_run_demo( files, slot, m_name, m_load.m_demo );
		m_load.m_done.store( true, std::memory_order_release );
	}

	bool Replay::take( ) {
		m_load.m_thread.join( );
		m_load.m_done.store( false, std::memory_order_relaxed );

		if( !m_load.m_worked ) {
			m_load.m_demo = { };

			return false;
		}

		use( m_load.m_demo, m_slot );
		m_load.m_demo = { };

		return true;
	}

	void Replay::use( replay_demo_t& demo, std::int32_t slot ) {
		m_slot = slot;
		m_holds.clear( );
		std::swap( m_demo, demo );
		m_last_command = m_demo.m_commands.empty( ) ? 0 : m_demo.m_commands.back( ).m_tick;

		if( const std::int32_t lift = last_in_lift( m_demo.m_moments ); lift >= 0 )
			m_last_command = std::min( m_last_command, lift );

		press_pairs( m_demo, m_pairs );
		find_waits( m_demo );

		// a state for each thing it reads of our game.
		m_states.assign( m_demo.m_links.size( ), { } );
		m_game.m_live.assign( m_demo.m_links.size( ), { } );
		m_tie_states.assign( m_demo.m_ties.size( ), { } );
		m_game.m_use_live.assign( m_demo.m_uses.size( ), { } );
		m_game.m_change_live.assign( m_demo.m_gate_changes.size( ), { } );
		m_game.m_gate_live.assign( m_demo.m_gates.size( ), { } );
		m_game.m_looked_up = false;
		reserve_search( m_demo.m_ways, m_search );
	}

	void Replay::join_loader( ) {
		if( m_load.m_thread.joinable( ) )
			m_load.m_thread.join( );

		m_load.m_done.store( false, std::memory_order_relaxed );
		m_load.m_demo = { };
	}
}
