#include "recorded_partner.h"

#include "console.h"
#include "files.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace p2sr::recorded_partner {
	namespace {
		constexpr setting_choice_t robots[]{
		    { "orange", "Orange (P-body)" },
		    { "blue", "Blue (Atlas)" },
		};

		// the largest demo read: hours of coop.
		constexpr std::size_t max_demo_bytes{ 256u * 1024u * 1024u };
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

	void to_run_clock( std::vector< demos::demo_usercmd_t >& commands, std::vector< demos::demo_moment_t >& moments ) {
		std::size_t kept{ };
		for( const demos::demo_usercmd_t& command : commands ) {
			if( command.m_slot == 0 && command.m_command.m_tick > 0 )
				commands[ kept++ ] = { command.m_command.m_tick, command.m_slot, command.m_command };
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

	const demos::demo_moment_t* moment_at( const std::vector< demos::demo_moment_t >& moments, std::int32_t tick ) noexcept {
		if( moments.empty( ) )
			return nullptr;

		const auto after = std::upper_bound( moments.begin( ), moments.end( ), tick, []( std::int32_t wanted, const demos::demo_moment_t& moment ) {
			return wanted < moment.m_tick;
		} );
		return after == moments.begin( ) ? &moments.front( ) : &*( after - 1 );
	}

	bool drifted( const vector_t& position, const vector_t& recorded, std::int32_t reach ) noexcept {
		if( reach <= 0 )
			return true;

		const float x = position.m_x - recorded.m_x, y = position.m_y - recorded.m_y, z = position.m_z - recorded.m_z;
		return x * x + y * y + z * z > static_cast< float >( reach ) * static_cast< float >( reach );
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

		m_sources = sources;
		setting_info_t robot{ robot_setting, "client", "Practice", "Recorded partner's robot",
		                      "Which robot the recorded partner plays when practising a coop map with one; you play the other.", setting_type_t::choice, 0.0, 0.0, 0.0, "orange" };
		robot.m_choices      = robots;
		robot.m_choice_count = std::size( robots );
		m_robot_setting      = find_or_add( robot );
		m_reach_setting      = find_or_add( { reach_setting, "client", "Practice", "Recorded partner pull-back",
		                                      "How far, in units, the recorded partner may stray from its run before it is moved back. 0 keeps it on the recorded positions.",
		                                      setting_type_t::integer, static_cast< double >( default_reach ), 0.0, 256.0, nullptr } );
		m_cue_setting        = find_or_add( { cue_setting, "client", "Practice", "Show partner pull-backs", "Say so on screen when the recorded partner is moved back to its run.",
		                                      setting_type_t::toggle, 1.0, 0.0, 1.0, nullptr } );

		Events&    events = *m_sources.m_events;
		const bool ok     = m_robot_setting != invalid_setting && m_reach_setting != invalid_setting && m_cue_setting != invalid_setting &&
		                events.add_listener< map_loaded_event_t >( &on_map_loaded, this ) && events.add_listener< level_start_event_t >( &on_level_start, this ) &&
		                events.add_listener< mode_changed_event_t >( &on_mode, this ) && events.add_listener< frame_event_t >( &on_frame, this );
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
		if( !m_installed || !m_enabled || !map || std::strncmp( map, "mp_coop", 7 ) != 0 || std::strlen( map ) >= sizeof( m_map ) )
			return false;

		stop( );
		copy_text( m_map, sizeof( m_map ), map );
		const char* robot = m_sources.m_config->text( m_robot_setting );
		m_robot           = robot && std::strcmp( robot, "blue" ) == 0 ? robot_t::blue : robot_t::orange;
		m_fetching        = true;
		fetch( );
		return true;
	}

	void RecordedPartner::stop( ) {
		join_loader( );
		if( m_source_set && m_sources.m_set_source )
			m_sources.m_set_source( m_sources.m_context, robot_slot( m_robot ), nullptr, nullptr );
		m_source_set = false;
		m_map[ 0 ]   = '\0';
		m_fetching   = false;
		m_commands.clear( );
		m_moments.clear( );
		m_level_start = m_run_start = m_last_tick = -1;
		m_final_ticks = m_last_command = m_last_cue = 0;
		m_ended                                     = false;
		m_pull_backs                                = 0;
	}

	void RecordedPartner::join_loader( ) {
		if( m_loader.joinable( ) )
			m_loader.join( );
		m_loaded.store( false, std::memory_order_relaxed );
		m_load_commands.clear( );
		m_load_moments.clear( );
		m_load_run_start = -1;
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
			return;
		case demo_state_t::failed:
			say( "The partner's demo couldn't be downloaded, so there is no recorded partner" );
			m_fetching = false;
			return;
		case demo_state_t::ready:
			break;
		}

		m_fetching    = false;
		m_final_ticks = ticks;
		m_load_path   = path;
		m_loader      = std::thread( [ this ] {
            std::string bytes;
            m_load_ok = read_file( m_load_path, bytes, max_demo_bytes );
            if( m_load_ok ) {
                const auto*                         data = reinterpret_cast< const std::uint8_t* >( bytes.data( ) );
                std::vector< demos::server_tick_t > ticks;
                demos::read_usercmds( data, bytes.size( ), m_load_commands );
                demos::read_moments( data, bytes.size( ), m_load_moments );
                demos::read_server_ticks( data, bytes.size( ), ticks );
                to_run_clock( m_load_commands, m_load_moments );
                m_load_run_start = run_start_tick( ticks, m_final_ticks );
                m_load_ok        = !m_load_commands.empty( ) && !m_load_moments.empty( ) && m_load_run_start >= 0;
            }
            m_loaded.store( true, std::memory_order_release );
        } );
	}

	void RecordedPartner::take_loaded( ) {
		m_loader.join( );
		m_loaded.store( false, std::memory_order_relaxed );
		if( !m_load_ok ) {
			say( "The partner's demo couldn't be read, so there is no recorded partner" );
			stop( );
			return;
		}

		m_commands.swap( m_load_commands );
		m_moments.swap( m_load_moments );
		m_load_commands.clear( );
		m_load_moments.clear( );
		m_run_start    = m_load_run_start;
		m_last_command = m_commands.back( ).m_tick;
		console_print( "[p2sr] recorded_partner: %s plays %s from a demo of %zu commands, its run from server tick %d to %d, its first command at %d\n", m_map,
		               m_robot == robot_t::blue ? "blue" : "orange", m_commands.size( ), m_run_start, m_last_command, m_commands.front( ).m_tick );
	}

	void RecordedPartner::on_map_loaded( void* context, const map_loaded_event_t& event ) {
		auto& partner = *static_cast< RecordedPartner* >( context );
		if( partner.armed( ) && ( !event.m_map || std::strcmp( event.m_map, partner.m_map ) != 0 ) )
			partner.stop( );
	}

	// the level's start is the timeline's: the run's start in the demo. the
	// player takes the other robot (a map load gives the first one back).
	void RecordedPartner::on_level_start( void* context, const level_start_event_t& event ) {
		auto& partner = *static_cast< RecordedPartner* >( context );
		if( !partner.armed( ) || !event.m_map || std::strcmp( event.m_map, partner.m_map ) != 0 )
			return;

		partner.m_level_start = event.m_tick;
		partner.m_last_tick   = -1;
		partner.m_ended       = false;
		if( partner.m_robot == robot_t::blue )
			partner.m_sources.m_run( partner.m_sources.m_context, "p2sr_switch_robot" );
		if( !partner.m_source_set ) {
			partner.m_source_set = partner.m_sources.m_set_source( partner.m_sources.m_context, robot_slot( partner.m_robot ), &command_for, &partner );
			if( !partner.m_source_set ) {
				partner.say( "The partner's controls can't be taken over in this game, so there is no recorded partner" );
				partner.stop( );
			}
		}
	}

	void RecordedPartner::on_mode( void* context, const mode_changed_event_t& event ) {
		auto& partner = *static_cast< RecordedPartner* >( context );
		if( event.m_mode != run_mode_t::practice )
			partner.stop( );
	}

	void RecordedPartner::on_frame( void* context, const frame_event_t& event ) {
		auto& partner = *static_cast< RecordedPartner* >( context );
		if( partner.armed( ) && event.m_state )
			partner.frame( *event.m_state );
	}

	void RecordedPartner::frame( const game_state_t& state ) {
		if( m_fetching )
			fetch( );
		if( m_loaded.load( std::memory_order_acquire ) )
			take_loaded( );
		if( armed( ) && !m_commands.empty( ) && m_level_start >= 0 && state.m_tick != m_last_tick )
			follow( state );
	}

	// once per server tick: back to the demo's position when the partner
	// strayed too far; at the run's end it stands still.
	void RecordedPartner::follow( const game_state_t& state ) {
		m_last_tick = state.m_tick;
		if( m_ended || !state.m_partner.m_known )
			return;

		const std::int32_t tick = run_tick_for( state.m_tick, m_level_start, m_run_start );
		if( tick > m_last_command ) {
			m_ended = true;
			say( "The recorded partner's run has ended" );
			return;
		}

		const demos::demo_moment_t* moment = moment_at( m_moments, tick );
		const std::int32_t          reach  = m_sources.m_config->integer( m_reach_setting );
		if( !moment || !drifted( state.m_partner.m_position, moment->m_position, reach ) )
			return;
		if( !m_sources.m_teleport( m_sources.m_context, robot_slot( m_robot ), &moment->m_position, &moment->m_angles, &moment->m_velocity ) || reach <= 0 )
			return;

		++m_pull_backs;
		console_print( "[p2sr] recorded_partner: pulled back at run tick %d, %u so far\n", tick, m_pull_backs );
		if( m_sources.m_toast && m_sources.m_config->toggle( m_cue_setting ) && ( m_last_cue == 0 || state.m_tick - m_last_cue >= cue_ticks ) ) {
			m_last_cue = state.m_tick;
			m_sources.m_toast( m_sources.m_context, "Partner moved back to its run" );
		}
	}

	// the command the partner made for the run's tick the engine asks
	// about; nothing before the run or after it.
	bool RecordedPartner::command_for( void* context, std::int32_t tick, player_command_t& command ) {
		const auto& partner = *static_cast< const RecordedPartner* >( context );
		if( partner.m_commands.empty( ) || partner.m_level_start < 0 )
			return false;

		const std::int32_t run_tick = run_tick_for( tick, partner.m_level_start, partner.m_run_start );
		if( run_tick < partner.m_run_start || run_tick > partner.m_last_command )
			return false;

		const demos::demo_usercmd_t* recorded = demos::usercmd_at( partner.m_commands, run_tick );
		if( !recorded )
			return false;
		command_from( recorded->m_command, command );
		return true;
	}
}
