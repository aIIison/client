#include "recorded_partner.h"

#include "console.h"
#include "demos/demos.h"
#include "files.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>

namespace p2sr::recorded_partner {
	namespace {
		// the setting stores the partner's robot (its key's meaning since
		// #797); its row reads from the player's side (#855): You play Blue
		// is a partner playing orange.
		constexpr setting_choice_t robots[]{
		    { "orange", "Blue (Atlas)" },
		    { "blue", "Orange (P-body)" },
		};

		// the largest demo read: hours of coop.
		constexpr std::size_t max_demo_bytes{ 256u * 1024u * 1024u };
		constexpr float       ticks_per_second{ 60.0f };
		// faster than the game lets a player move (sv_maxvelocity on each
		// axis): a portal, not a speed.
		constexpr float fastest{ 6100.0f };

		// the demo's pings, countdowns and taunts as the partner's console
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

		// a map the partner can play: coop, and its name fits.
		bool partner_map( const char* map ) noexcept {
			return map && std::strncmp( map, "mp_coop", 7 ) == 0 && std::strlen( map ) < max_map_name;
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

	std::int32_t run_tick_for( std::int32_t server_tick, std::int32_t level_start, std::int32_t run_start ) noexcept {
		return run_start + ( server_tick - level_start );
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
			path                               = { moment.m_position, moment.m_velocity, moment.m_angles, false };
			return true;
		}

		// the moments' ticks differ: after is the first past tick.
		const demos::demo_moment_t& from  = *( after - 1 );
		const demos::demo_moment_t& to    = *after;
		const float                 ticks = static_cast< float >( to.m_tick - from.m_tick );
		const vector_t              step{ to.m_position.m_x - from.m_position.m_x, to.m_position.m_y - from.m_position.m_y, to.m_position.m_z - from.m_position.m_z };
		const float                 per_second = ticks_per_second / ticks;
		if( std::hypot( step.m_x, step.m_y, step.m_z ) * per_second >= fastest ) {
			path = { from.m_position, from.m_velocity, from.m_angles, true };
			return true;
		}

		const float part = static_cast< float >( tick - from.m_tick ) / ticks;
		path             = { { from.m_position.m_x + step.m_x * part, from.m_position.m_y + step.m_y * part, from.m_position.m_z + step.m_z * part },
		                     { step.m_x * per_second, step.m_y * per_second, step.m_z * per_second },
		                     from.m_angles,
		                     false };
		return true;
	}

	bool drifted( const vector_t& position, const vector_t& recorded, std::int32_t reach ) noexcept {
		if( reach <= 0 )
			return true;

		const float x = position.m_x - recorded.m_x, y = position.m_y - recorded.m_y, z = position.m_z - recorded.m_z;
		return x * x + y * y + z * z > static_cast< float >( reach ) * static_cast< float >( reach );
	}

	vector_t steer_velocity( const vector_t& position, const path_t& path ) noexcept {
		constexpr float pull = ticks_per_second / static_cast< float >( steer_ticks );
		return { path.m_velocity.m_x + ( path.m_position.m_x - position.m_x ) * pull, path.m_velocity.m_y + ( path.m_position.m_y - position.m_y ) * pull,
		         path.m_velocity.m_z + ( path.m_position.m_z - position.m_z ) * pull };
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
		const char*      partner = slot == 0 ? R"(Entities.FindByClassname(null,"player"))" : R"(Entities.FindByClassname(Entities.FindByClassname(null,"player"),"player"))";
		std::snprintf( line, sizeof( line ),
		               "script {::p2sr_e<-%s} {::p2sr_s<-p2sr_e.EyePosition()} {::p2sr_a<-Vector(%.2f,%.2f,%.2f)} {::p2sr_b<-Vector(%.2f,%.2f,%.2f)} "
		               "{::p2sr_c<-Vector(%.2f,%.2f,%.2f)}\n",
		               partner, ahead[ 0 ], ahead[ 1 ], ahead[ 2 ], ahead[ 0 ] + right[ 0 ], ahead[ 1 ] + right[ 1 ], ahead[ 2 ] + right[ 2 ], ahead[ 0 ] + up[ 0 ],
		               ahead[ 1 ] + up[ 1 ], ahead[ 2 ] + up[ 2 ] );
		command = line;
		command += "script {::p2sr_p<-p2sr_s+p2sr_a*TraceLine(p2sr_s,p2sr_s+p2sr_a,p2sr_e)} "
		           "{::p2sr_n<-(p2sr_s+p2sr_b*TraceLine(p2sr_s,p2sr_s+p2sr_b,p2sr_e)-p2sr_p).Cross(p2sr_s+p2sr_c*TraceLine(p2sr_s,p2sr_s+p2sr_c,p2sr_e)-p2sr_p)}\n";
		// the ping goes back through a point_clientcommand aimed at the
		// partner: the client doesn't know signify, so it passes the line on
		// to the server as that splitscreen player's (a cmd2 the server sends
		// is refused, docs/re/coop.md).
		std::snprintf( line, sizeof( line ),
		               "script {if(p2sr_n.Norm()<0.001)::p2sr_n=Vector(0,0,1)} {if(p2sr_n.Dot(p2sr_a)>0)::p2sr_n=p2sr_n*-1} "
		               R"({::p2sr_q<-Entities.CreateByClassname("point_clientcommand")} )"
		               R"({EntFireByHandle(p2sr_q,"Command","signify %s -1 0 "+p2sr_p.x+" "+p2sr_p.y+" "+p2sr_p.z+" "+p2sr_n.x+" "+p2sr_n.y+" "+p2sr_n.z,0,p2sr_e,p2sr_e)} )"
		               R"({EntFireByHandle(p2sr_q,"Kill","",0.1,null,null)})",
		               signal.m_name );
		command += line;
		return true;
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
			// its rest is compared before the run's partner takes it again.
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

	std::int32_t match_entity( std::int32_t recorded, const vector_t& position, entity_fn_t entity, void* context ) {
		server_entity_t found{ };
		if( !entity )
			return -1;
		if( entity( context, recorded, found ) && carriable( found.m_class ) && apart( found.m_position, position ) <= match_reach )
			return recorded;

		std::int32_t nearest{ -1 };
		float        nearest_distance{ match_reach };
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

	RecordedPartner::~RecordedPartner( ) {
		remove( );
	}

	setting_id_t RecordedPartner::find_or_add( const setting_info_t& info ) {
		Config&            config  = *m_sources.m_config;
		const setting_id_t setting = config.find( info.m_name );
		return setting != invalid_setting ? setting : config.add( info );
	}

	bool RecordedPartner::install( const sources_t& sources ) {
		remove( );
		if( !sources.m_events || !sources.m_config || !sources.m_demo || !sources.m_set_source || !sources.m_teleport || !sources.m_run )
			return false;

		m_sources     = sources;
		m_move_failed = false;
		setting_info_t robot{ robot_setting, "client", "Practice", "You play",
		                      "Your robot when practising a coop map with a recorded partner; the partner plays the other one from its runner's demo.", setting_type_t::choice, 0.0, 0.0, 0.0,
		                      "orange" };
		robot.m_choices      = robots;
		robot.m_choice_count = std::size( robots );
		m_robot_setting      = find_or_add( robot );
		m_reach_setting      = find_or_add( { reach_setting, "client", "Practice", "Recorded partner pull-back",
		                                      "The distance, in units, beyond which the recorded partner moves back to its run at once; closer, it is steered back. 0 keeps it on the recorded positions.",
		                                      setting_type_t::integer, static_cast< double >( default_reach ), 0.0, 256.0, nullptr } );
		m_cue_setting        = find_or_add( { cue_setting, "client", "Practice", "Show partner pull-backs", "Say so on screen when the recorded partner is moved back to its run.",
		                                      setting_type_t::toggle, 1.0, 0.0, 1.0, nullptr } );
		m_pings_setting      = find_or_add( { pings_setting, "client", "Practice", "Partner pings and taunts",
		                                      "The recorded partner pings, counts down and taunts where its runner did in the run.", setting_type_t::toggle, 1.0, 0.0, 1.0, nullptr } );

		Events&    events = *m_sources.m_events;
		const bool ok     = m_robot_setting != invalid_setting && m_reach_setting != invalid_setting && m_cue_setting != invalid_setting && m_pings_setting != invalid_setting &&
		                events.add_listener< map_loaded_event_t >( &on_map_loaded, this ) && events.add_listener< level_start_event_t >( &on_level_start, this ) &&
		                events.add_listener< mode_changed_event_t >( &on_mode, this ) && events.add_listener< frame_event_t >( &on_frame, this ) &&
		                events.add_listener< portal_placed_event_t >( &on_portal, this );
		m_installed = ok;
		if( !ok )
			remove( );
		return ok;
	}

	void RecordedPartner::remove( ) {
		stop( );
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );
		m_installed = false;
		m_sources   = { };
	}

	void RecordedPartner::set_enabled( bool enabled ) {
		m_enabled = enabled;
		if( !enabled )
			stop( );
	}

	bool RecordedPartner::arm( const char* map ) {
		if( !m_installed || !m_enabled || !partner_map( map ) )
			return false;

		stop( );
		m_session = true;
		return arm_map( map );
	}

	// the partner for one map of the session, its run chosen as for the
	// first: the Board tab's, else the WR.
	bool RecordedPartner::arm_map( const char* map ) {
		drop( );
		copy_text( m_map, sizeof( m_map ), map );
		const char* robot = m_sources.m_config->text( m_robot_setting );
		m_robot           = robot && std::strcmp( robot, "blue" ) == 0 ? robot_t::blue : robot_t::orange;
		m_fetching        = true;
		fetch( );
		return true;
	}

	void RecordedPartner::stop( ) {
		drop( );
		unname( );
		m_session = m_session_started = m_left_to_menu = false;
	}

	// the partner in play goes; the session stays.
	void RecordedPartner::drop( ) {
		join_loader( );
		if( m_source_set && m_sources.m_set_source )
			m_sources.m_set_source( m_sources.m_context, robot_slot( m_robot ), nullptr, nullptr );
		m_source_set = false;
		m_map[ 0 ]   = '\0';
		m_fetching   = false;
		m_commands.clear( );
		m_moments.clear( );
		m_signals.clear( );
		m_next_signal = 0;
		m_signal_tick = -1;
		m_drops.clear( );
		m_next_drop   = 0;
		m_drop_tick   = -1;
		m_level_start = m_run_start = m_last_tick = -1;
		m_final_ticks = m_last_command = m_last_cue = 0;
		m_last_sync                                 = -1;
		m_ended                                     = false;
		m_runner[ 0 ]                               = '\0';
		m_pull_backs = m_syncs = m_placed = 0;
	}

	void RecordedPartner::join_loader( ) {
		if( m_loader.joinable( ) )
			m_loader.join( );
		m_loaded.store( false, std::memory_order_relaxed );
		m_load_commands.clear( );
		m_load_moments.clear( );
		m_load_signals.clear( );
		m_load_drops.clear( );
		m_load_run_start   = -1;
		m_load_lag         = -1;
		m_load_runner[ 0 ] = '\0';
	}

	// an orange partner is the second splitscreen player: the coop
	// scoreboard shows its runner's name once the level has that player. a
	// blue one is the first, whose name is the player's own Steam name
	// (docs/re/coop.md, "The second player's name").
	void RecordedPartner::name_partner( ) {
		if( !m_sources.m_name || m_level_start < 0 || m_commands.empty( ) )
			return;
		if( m_robot != robot_t::orange || !m_runner[ 0 ] ) {
			unname( );
			return;
		}
		m_named = m_sources.m_name( m_sources.m_context, m_runner ) || m_named;
	}

	void RecordedPartner::unname( ) {
		if( m_named && m_sources.m_name )
			m_sources.m_name( m_sources.m_context, nullptr );
		m_named = false;
	}

	void RecordedPartner::say( const char* text ) {
		console_print( "[p2sr] recorded_partner: %s\n", text );
		if( m_sources.m_toast )
			m_sources.m_toast( m_sources.m_context, text );
	}

	// asks the boards for the partner's demo until it is there; then reads
	// it on a thread of its own.
	void RecordedPartner::fetch( ) {
		char               path[ 512 ];
		std::int32_t       ticks{ };
		const demo_state_t state = m_sources.m_demo( m_sources.m_context, m_map, m_robot, path, sizeof( path ), &ticks );
		switch( state ) {
		case demo_state_t::unknown:
		case demo_state_t::downloading:
			return;
		case demo_state_t::no_demo:
			say( "The board run has no demo of the partner's robot, so there is no recorded partner" );
			m_fetching = false;
			unname( );
			return;
		case demo_state_t::failed:
			say( "The partner's demo couldn't be downloaded, so there is no recorded partner" );
			m_fetching = false;
			unname( );
			return;
		case demo_state_t::ready:
			break;
		}

		m_fetching    = false;
		m_final_ticks = ticks;
		m_load_path   = path;
		m_loader      = std::thread( [ this, slot = robot_slot( m_robot ) ] {
            std::string bytes;
            m_load_ok = read_file( m_load_path, bytes, max_demo_bytes );
            if( m_load_ok ) {
                const auto*                         data = reinterpret_cast< const std::uint8_t* >( bytes.data( ) );
                std::vector< demos::server_tick_t > ticks;
                demos::demo_header_t                header{ };
                if( demos::parse_header( data, bytes.size( ), header ) )
                    copy_text( m_load_runner, sizeof( m_load_runner ), header.m_client );
                demos::read_usercmds( data, bytes.size( ), m_load_commands );
                demos::read_moments( data, bytes.size( ), m_load_moments );
                demos::read_server_ticks( data, bytes.size( ), ticks );
                m_load_lag = demos::command_lag( m_load_commands, ticks );
                to_run_clock( m_load_commands, m_load_moments, std::max( m_load_lag, 0 ) );
                m_load_run_start = run_start_tick( ticks, m_final_ticks );
                m_load_ok        = !m_load_commands.empty( ) && !m_load_moments.empty( ) && m_load_run_start >= 0;
                load_signals( data, bytes.size( ), slot, m_load_commands, m_load_signals );
                std::vector< demos::carried_t > carried;
                demos::read_carried( data, bytes.size( ), carried );
                drops_from( carried, m_load_drops );
            }
            m_loaded.store( true, std::memory_order_release );
        } );
	}

	void RecordedPartner::take_loaded( ) {
		m_loader.join( );
		m_loaded.store( false, std::memory_order_relaxed );
		if( !m_load_ok ) {
			say( "The partner's demo couldn't be read, so there is no recorded partner" );
			drop( );
			unname( );
			return;
		}

		m_commands.swap( m_load_commands );
		m_moments.swap( m_load_moments );
		m_signals.swap( m_load_signals );
		m_drops.swap( m_load_drops );
		m_load_commands.clear( );
		m_load_moments.clear( );
		m_load_signals.clear( );
		m_load_drops.clear( );
		m_run_start    = m_load_run_start;
		m_last_command = m_commands.back( ).m_tick;
		copy_text( m_runner, sizeof( m_runner ), m_load_runner );
		console_print( "[p2sr] recorded_partner: %s plays %s from %s's demo of %zu commands, its run from server tick %d to %d, its first command at %d, "
		               "its commands %d ticks late%s, %zu pings and taunts, %zu drops\n",
		               m_map, m_robot == robot_t::blue ? "blue" : "orange", m_runner[ 0 ] ? m_runner : "a runner", m_commands.size( ), m_run_start, m_last_command,
		               m_commands.front( ).m_tick, std::max( m_load_lag, 0 ), m_load_lag < 0 ? " (no packet tells)" : "", m_signals.size( ), m_drops.size( ) );
		name_partner( );
	}

	// in a session every coop map arms the partner for it (the same map, a
	// restart, keeps it); any other map ends the session.
	void RecordedPartner::on_map_loaded( void* context, const map_loaded_event_t& event ) {
		auto& partner          = *static_cast< RecordedPartner* >( context );
		partner.m_left_to_menu = false;
		if( !partner.m_session )
			return;
		if( !partner_map( event.m_map ) ) {
			partner.stop( );
			return;
		}
		if( std::strcmp( event.m_map, partner.m_map ) == 0 )
			return;

		console_print( "[p2sr] recorded_partner: the session goes on to %s\n", event.m_map );
		partner.arm_map( event.m_map );
	}

	// the level's start is the timeline's: the run's start in the demo. the
	// player takes the other robot (a map load gives the first one back).
	void RecordedPartner::on_level_start( void* context, const level_start_event_t& event ) {
		auto& partner = *static_cast< RecordedPartner* >( context );
		if( !partner.armed( ) || !event.m_map || std::strcmp( event.m_map, partner.m_map ) != 0 )
			return;

		partner.m_session_started = true;
		partner.m_level_start     = event.m_tick;
		partner.m_last_tick       = -1;
		partner.m_last_sync       = -1;
		partner.m_signal_tick     = -1;
		partner.m_next_signal     = 0;
		partner.m_drop_tick       = -1;
		partner.m_next_drop       = 0;
		for( partner_drop_t& drop : partner.m_drops ) {
			drop.m_ours    = -2;
			drop.m_checked = false;
		}
		partner.m_ended = false;
		if( partner.m_robot == robot_t::blue )
			partner.m_sources.m_run( partner.m_sources.m_context, "p2sr_switch_robot" );
		if( !partner.m_source_set ) {
			partner.m_source_set = partner.m_sources.m_set_source( partner.m_sources.m_context, robot_slot( partner.m_robot ), &command_for, &partner );
			if( !partner.m_source_set ) {
				partner.say( "The partner's controls can't be taken over in this game, so there is no recorded partner" );
				partner.stop( );
				return;
			}
		}
		partner.name_partner( );
	}

	void RecordedPartner::on_mode( void* context, const mode_changed_event_t& event ) {
		auto& partner = *static_cast< RecordedPartner* >( context );
		if( event.m_mode != run_mode_t::practice )
			partner.stop( );
	}

	void RecordedPartner::on_frame( void* context, const frame_event_t& event ) {
		auto& partner = *static_cast< RecordedPartner* >( context );
		if( partner.m_session && event.m_state )
			partner.frame( *event.m_state );
	}

	// where the partner's portals land, to compare with the run's.
	void RecordedPartner::on_portal( void* context, const portal_placed_event_t& event ) {
		const auto& partner = *static_cast< const RecordedPartner* >( context );
		if( !partner.armed( ) || partner.m_level_start < 0 || event.m_player != robot_slot( partner.m_robot ) )
			return;

		console_print( "[p2sr] recorded_partner: portal %d at %.1f %.1f %.1f, run tick %d\n", event.m_portal, static_cast< double >( event.m_position.m_x ),
		               static_cast< double >( event.m_position.m_y ), static_cast< double >( event.m_position.m_z ),
		               run_tick_for( event.m_tick, partner.m_level_start, partner.m_run_start ) );
	}

	// the menu ends a session once a level of it started (a start from a
	// map passes the menu before its own load).
	void RecordedPartner::frame( const game_state_t& state ) {
		if( m_session_started && !state.m_map[ 0 ] && !state.m_loading ) {
			console_print( "[p2sr] recorded_partner: the session ended at the menu\n" );
			stop( );
			m_left_to_menu = true;
			return;
		}
		if( m_fetching )
			fetch( );
		if( m_loaded.load( std::memory_order_acquire ) )
			take_loaded( );
		if( armed( ) && !m_commands.empty( ) && m_level_start >= 0 && state.m_tick != m_last_tick )
			follow( state );
	}

	// once per server tick: steered back to the run within the pull-back
	// distance, moved back at once beyond it; at the run's end it stands
	// still. where the run crossed a portal it isn't steered: the portal
	// moves it, and one it missed leaves it beyond the distance.
	void RecordedPartner::follow( const game_state_t& state ) {
		m_last_tick = state.m_tick;
		if( m_ended || !state.m_partner.m_known )
			return;
		m_partner_at = state.m_partner.m_position;

		const std::int32_t tick = run_tick_for( state.m_tick, m_level_start, m_run_start );
		if( tick > m_last_command ) {
			m_ended = true;
			say( "The recorded partner's run has ended" );
			return;
		}
		signal( tick );
		place_drops( tick );

		path_t path{ };
		if( !path_at( m_moments, tick, path ) )
			return;
		const std::int32_t slot  = robot_slot( m_robot );
		const std::int32_t reach = m_sources.m_config->integer( m_reach_setting );
		if( !drifted( state.m_partner.m_position, path.m_position, reach ) ) {
			if( !path.m_portal ) {
				const vector_t velocity = steer_velocity( state.m_partner.m_position, path );
				m_sources.m_teleport( m_sources.m_context, slot, nullptr, nullptr, &velocity );
			}
			return;
		}
		if( !m_sources.m_teleport( m_sources.m_context, slot, &path.m_position, &path.m_angles, &path.m_velocity ) || reach <= 0 )
			return;

		++m_pull_backs;
		console_print( "[p2sr] recorded_partner: pulled back at run tick %d, %u so far\n", tick, m_pull_backs );
		if( m_sources.m_toast && m_sources.m_config->toggle( m_cue_setting ) && ( m_last_cue == 0 || state.m_tick - m_last_cue >= cue_ticks ) ) {
			m_last_cue = state.m_tick;
			m_sources.m_toast( m_sources.m_context, "Partner moved back to its run" );
		}
	}

	// the run's pings, countdowns and taunts up to its tick, each once; back
	// in time (a savestate, a restart) they come again, and after a jump
	// ahead the skipped ones don't.
	void RecordedPartner::signal( std::int32_t tick ) {
		if( tick < m_signal_tick )
			m_next_signal = first_signal( m_signals, tick );
		m_signal_tick = tick;

		const bool on = m_sources.m_config->toggle( m_pings_setting );
		while( m_next_signal < m_signals.size( ) && m_signals[ m_next_signal ].m_tick <= tick ) {
			const partner_signal_t& played = m_signals[ m_next_signal++ ];
			if( !on || tick - played.m_tick > signal_late_ticks )
				continue;
			m_sources.m_run( m_sources.m_context, played.m_command.c_str( ) );
			console_print( "[p2sr] recorded_partner: signal at run tick %d: %.40s\n", played.m_tick, played.m_command.c_str( ) );
		}
	}

	// what the run's partner let go of goes where the run's went, each tick
	// from its drop to its rest. back in time (a savestate, a restart) the
	// drops from there come again, their objects looked for anew.
	void RecordedPartner::place_drops( std::int32_t tick ) {
		if( !m_sources.m_entity || !m_sources.m_move || m_drops.empty( ) )
			return;
		if( tick < m_drop_tick ) {
			m_next_drop = first_drop( m_drops, tick );
			for( std::size_t index = m_next_drop; index < m_drops.size( ); ++index ) {
				m_drops[ index ].m_ours    = -2;
				m_drops[ index ].m_checked = false;
			}
		}
		m_drop_tick = tick;

		while( m_next_drop < m_drops.size( ) && m_drops[ m_next_drop ].m_checked )
			++m_next_drop;
		for( std::size_t index = m_next_drop; index < m_drops.size( ) && m_drops[ index ].m_from <= tick; ++index )
			place( m_drops[ index ], tick );
	}

	// one dropped object at one tick: found in our game at its first tick,
	// then moved onto the run's path, with the run's angles and the path's
	// velocity; still at its end. a while after that, where it rests is
	// compared with the run's.
	void RecordedPartner::place( partner_drop_t& drop, std::int32_t tick ) {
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
				console_print( "[p2sr] recorded_partner: the dropped %s (the run's entity %d, ours %d, %.1f units off) goes on the run's path from run tick %d to %d\n",
				               ours.m_class, drop.m_entity, drop.m_ours, static_cast< double >( apart( ours.m_position, path.m_position ) ), drop.m_from,
				               drop.m_to );
			} else
				console_print( "[p2sr] recorded_partner: nothing of ours near what the run dropped at run tick %d (its entity %d), so it stays where it is\n", drop.m_from,
				               drop.m_entity );
		}

		server_entity_t ours{ };
		const bool      there = drop.m_ours >= 0 && m_sources.m_entity( m_sources.m_context, drop.m_ours, ours ) && carriable( ours.m_class );
		if( tick >= drop.m_check ) {
			drop.m_checked = true;
			if( there )
				console_print( "[p2sr] recorded_partner: at run tick %d the dropped %s rests at %.1f %.1f %.1f, %.1f units from the run's at %.1f %.1f %.1f\n", tick, ours.m_class,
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
		if( !m_move_failed && m_sources.m_problem )
			m_sources.m_problem( m_sources.m_context, "recorded_partner: what the partner drops can't be moved in this game, so it lands where the inputs put it" );
		m_move_failed = true;
	}

	// before a recorded shot or use: where the run had the partner after the
	// command before it, with the command's own view.
	void RecordedPartner::sync( const demos::demo_usercmd_t& recorded ) {
		m_last_sync = recorded.m_tick;
		path_t path{ };
		if( !path_at( m_moments, recorded.m_tick - 1, path ) ||
		    !m_sources.m_teleport( m_sources.m_context, robot_slot( m_robot ), &path.m_position, &recorded.m_command.m_angles, &path.m_velocity ) )
			return;

		++m_syncs;
		console_print( "[p2sr] recorded_partner: put on its run for a shot or use at run tick %d (%.1f %.1f %.1f, %.1f units from where it was), %u so far\n",
		               recorded.m_tick, static_cast< double >( path.m_position.m_x ), static_cast< double >( path.m_position.m_y ),
		               static_cast< double >( path.m_position.m_z ), static_cast< double >( apart( m_partner_at, path.m_position ) ), m_syncs );
	}

	// the command the partner made for the run's tick the engine asks
	// about, after putting it on its run for a shot or use; nothing before
	// the run or after it. a batch's older commands come again, so each
	// command syncs once.
	bool RecordedPartner::command_for( void* context, std::int32_t tick, player_command_t& command ) {
		auto& partner = *static_cast< RecordedPartner* >( context );
		if( partner.m_commands.empty( ) || partner.m_level_start < 0 )
			return false;

		const std::int32_t run_tick = run_tick_for( tick, partner.m_level_start, partner.m_run_start );
		if( run_tick < partner.m_run_start || run_tick > partner.m_last_command )
			return false;

		const demos::demo_usercmd_t* recorded = demos::usercmd_at( partner.m_commands, run_tick );
		if( !recorded )
			return false;
		const demos::usercmd_t* before = recorded == partner.m_commands.data( ) ? nullptr : &( recorded - 1 )->m_command;
		if( recorded->m_tick > partner.m_last_sync && syncs( recorded->m_command, before ) )
			partner.sync( *recorded );
		command_from( recorded->m_command, command );
		return true;
	}
}
