#include "recorded_partner.h"

#include "console.h"
#include "text.h"
#include "display_format.h"
#include "files.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iterator>

namespace p2sr::recorded_partner {
	namespace {
		// the setting stores the partner's robot (its key's meaning since
		// #797); its row reads from the player's side (#855): You play Blue
		// is a partner playing orange.
		constexpr setting_choice_t robots[]{
		    { "orange", "Blue (Atlas)" },
		    { "blue", "Orange (P-body)" },
		};

		// a map the partner can play: coop, and its name fits.
		bool partner_map( const char* map ) noexcept {
			return map && std::strncmp( map, "mp_coop", 7 ) == 0 && std::strlen( map ) < max_map_name;
		}
	}

	RecordedPartner::~RecordedPartner( ) {
		remove( );
	}

	setting_info_t wait_setting_info( ) noexcept {
		return { wait_setting,
		         "client",
		         "Practice",
		         "Wait for me",
		         "The recorded partner waits for you where its run needed you: at doors, airlocks, fizzlers and moving parts, for your portals and for what you pick up. "
		         "Off, it keeps to its run's time.",
		         setting_type_t::toggle,
		         0.0,
		         0.0,
		         1.0,
		         nullptr };
	}

	setting_info_t skip_setting_info( ) noexcept {
		return { skip_setting,
		         "client",
		         "Practice",
		         "Skip ahead to me",
		         "When you wait at a door, fizzler or moving part the recorded partner hasn't got to, it skips ahead along its run to wait there, never past a closed gate. "
		         "Works with Wait for me.",
		         setting_type_t::toggle,
		         0.0,
		         0.0,
		         1.0,
		         nullptr };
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
		m_replay.set_sources( { sources.m_set_source, sources.m_teleport, sources.m_run, sources.m_entity, sources.m_move, sources.m_problem, sources.m_context, sources.m_set_view, sources.m_place, sources.m_set_moves },
		                      "recorded_partner" );
		setting_info_t robot{ robot_setting, "client", "Practice", "You play",
		                      "Your robot when practising a coop map with a recorded partner; the partner plays the other one from its runner's demo.", setting_type_t::choice, 0.0, 0.0, 0.0,
		                      "orange" };
		robot.m_choices      = robots;
		robot.m_choice_count = std::size( robots );
		m_robot_setting      = find_or_add( robot );
		m_reach_setting      = find_or_add( { reach_setting, "client", "Practice", "Recorded partner pull-back",
		                                      "The recorded partner is placed on its run every tick. Only where the game can't place it: the distance, in units, beyond which it moves back to its run at once; closer, it is steered back. 0 keeps it on the recorded positions.",
		                                      setting_type_t::integer, static_cast< double >( default_reach ), 0.0, 256.0, nullptr } );
		m_cue_setting        = find_or_add( { cue_setting, "client", "Practice", "Show partner pull-backs", "Only where the game can't place the recorded partner on its run: say so on screen when it is moved a long way back to its run. Short moves are only counted, in the line at the run's end.",
		                                      setting_type_t::toggle, 1.0, 0.0, 1.0, nullptr } );
		m_pings_setting      = find_or_add( { pings_setting, "client", "Practice", "Partner pings and taunts",
		                                      "The recorded partner pings, counts down and taunts where its runner did in the run.", setting_type_t::toggle, 1.0, 0.0, 1.0, nullptr } );
		m_wait_setting       = find_or_add( wait_setting_info( ) );
		m_skip_setting       = find_or_add( skip_setting_info( ) );
		m_row_setting        = find_or_add( { row_setting, "client", "Practice", "Recorded partner",
		                                      "Replays a board run's partner as the other robot while on. Switching it on starts this coop chamber again with it.",
		                                      setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr } );
		m_gates_folder       = sources.m_gates_folder ? sources.m_gates_folder : "";

		Events&    events = *m_sources.m_events;
		const bool ok     = m_robot_setting != invalid_setting && m_reach_setting != invalid_setting && m_cue_setting != invalid_setting && m_pings_setting != invalid_setting &&
		                m_wait_setting != invalid_setting && m_skip_setting != invalid_setting && m_row_setting != invalid_setting &&
		                events.add_listener< map_loaded_event_t >( &on_map_loaded, this ) && events.add_listener< level_start_event_t >( &on_level_start, this ) &&
		                events.add_listener< mode_changed_event_t >( &on_mode, this ) && events.add_listener< frame_event_t >( &on_frame, this ) &&
		                events.add_listener< portal_placed_event_t >( &on_portal, this ) && events.add_listener< cm_timer_start_event_t >( &on_timer_start, this ) &&
		                events.add_listener< entity_input_event_t >( &on_input, this ) && events.add_listener< cm_timer_stop_event_t >( &on_timer_stop, this );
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
		m_replay.set_sources( { }, "recorded_partner" );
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
		m_replay.set_slot( robot_slot( m_robot ) );
		fetch( );
		return true;
	}

	void RecordedPartner::stop( ) {
		report_view( );
		drop( );
		unname( );
		m_session = m_session_started = m_left_to_menu = false;
	}

	// the partner in play goes; the session stays.
	void RecordedPartner::drop( ) {
		m_replay.clear( );
		m_map[ 0 ] = '\0';
		m_fetching = false;
		m_demo_path.clear( );
		m_last_cue = 0;
		m_map_gates.clear( );
		m_cued = nullptr;
	}

	bool RecordedPartner::run_clock( const char* map, std::int32_t& run_start, std::int32_t& last_command ) const noexcept {
		if( !map || !m_replay.ready( ) || std::strcmp( map, m_map ) != 0 )
			return false;

		run_start    = m_replay.demo( ).m_run_start;
		last_command = m_replay.last_command( );
		return true;
	}

	// an orange partner is the second splitscreen player: the coop
	// scoreboard shows its runner's name once the level has that player. a
	// blue one is the first, whose name is the player's own Steam name
	// (docs/re/coop.md, "The second player's name").
	void RecordedPartner::name_partner( ) {
		if( !m_sources.m_name || m_replay.start_tick( ) < 0 || !m_replay.ready( ) )
			return;
		const char* runner = m_replay.demo( ).m_runner;
		if( m_robot != robot_t::orange || !runner[ 0 ] ) {
			unname( );
			return;
		}
		m_named = m_sources.m_name( m_sources.m_context, runner ) || m_named;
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
		char path[ 512 ];
		if( !m_demo_path.empty( ) ) {
			fetch_other( );
			return;
		}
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

		m_demo_path  = path;
		m_demo_ticks = ticks;
		fetch_other( );
	}

	// the other robot's demo of the run, for the run's timer when the
	// partner's hasn't it (#954): a guest's demo can begin after the timer
	// started. without it the partner plays all the same, placed by the
	// run's time.
	void RecordedPartner::fetch_other( ) {
		char               path[ 512 ];
		const robot_t      other = m_robot == robot_t::blue ? robot_t::orange : robot_t::blue;
		const demo_state_t state = m_sources.m_demo( m_sources.m_context, m_map, other, path, sizeof( path ), nullptr );
		if( state == demo_state_t::unknown || state == demo_state_t::downloading )
			return;

		const bool usable = state == demo_state_t::ready && m_demo_path != path;
		m_fetching        = false;
		m_replay.load( m_demo_path, robot_slot( m_robot ), m_demo_ticks, usable ? std::string{ path } : std::string{ } );
		m_demo_path.clear( );
	}

	void RecordedPartner::take_loaded( ) {
		if( !m_replay.take( ) ) {
			say( "The partner's demo couldn't be read, so there is no recorded partner" );
			drop( );
			unname( );
			return;
		}

		const replay_demo_t& demo = m_replay.demo( );
		console_detail( "[p2sr] recorded_partner: %s plays %s from %s's demo of %zu commands, its run from server tick %d (%s) to %d, its first command at %d, "
		                "its commands %d ticks late%s, %zu pings and taunts, %zu drops, its board time %d ticks\n",
		                m_map, m_robot == robot_t::blue ? "blue" : "orange", demo.m_runner[ 0 ] ? demo.m_runner : "a runner", demo.m_commands.size( ), demo.m_run_start,
		                demo.m_shared_timer ? "the timer's start in the other robot's demo" : demo.m_timer_start >= 0 ? "its timer's start"
		                                                                                                              : "placed by the run's time",
		                m_replay.last_command( ), demo.m_commands.front( ).m_tick, std::max( demo.m_lag, 0 ), demo.m_lag < 0 ? " (no packet tells)" : "", demo.m_signals.size( ),
		                demo.m_drops.size( ), m_demo_ticks );
		read_map_gates( );
		hold_at_gates( );
		name_partner( );
	}

	// the map's gate list, when there is one: once a map, as its demo is
	// taken.
	void RecordedPartner::read_map_gates( ) {
		m_map_gates.clear( );
		if( m_gates_folder.empty( ) )
			return;
		const std::string path = m_gates_folder + "/" + m_map + map_gates_extension;
		std::string       text, error;
		std::error_code   missing;
		if( !std::filesystem::is_regular_file( std::filesystem::u8path( path ), missing ) )
			return;
		if( !read_file( path, text ) || !recorded_partner::read_map_gates( text, m_map_gates, error ) ) {
			console_print( "[p2sr] recorded_partner: the gate list %s couldn't be read (%s), so it isn't used\n", path.c_str( ), error.empty( ) ? "no access" : error.c_str( ) );
			m_map_gates.clear( );
			return;
		}
		console_detail( "[p2sr] recorded_partner: %zu gates from %s\n", m_map_gates.size( ), path.c_str( ) );
	}

	// once a wait has gone on for wait_cue_ticks, a notice says what the
	// partner waits for: once a wait.
	void RecordedPartner::cue_wait( ) {
		const replay_hold_t* hold = m_replay.waiting_at( );
		if( !hold || hold == m_cued || hold->m_waited < wait_cue_ticks )
			return;
		m_cued = hold;
		char text[ 160 ];
		wait_cue( hold->m_gate, m_map_gates, text, sizeof( text ) );
		say( text );
	}

	// the partner waits for the player where its run did (#963 to #965):
	// at the gates the player opens, the player's portals its path went
	// through, and before its own portal shots for what the player did
	// just before (run_holds).
	void RecordedPartner::hold_at_gates( ) {
		m_cued  = nullptr;
		m_waits = m_sources.m_config->toggle( m_wait_setting );
		if( !m_waits ) {
			console_detail( "[p2sr] recorded_partner: Wait for me is off, so it keeps to its run's time\n" );
			return;
		}
		const replay_demo_t&      demo = m_replay.demo( );
		std::vector< run_hold_t > holds;
		run_holds( demo, holds );
		apply_map_gates( m_map_gates, demo, holds );
		for( const run_hold_t& hold : holds ) {
			m_replay.hold( hold.m_tick, hold.m_gate, hold.m_after );
			console_detail( "[p2sr] recorded_partner: waits at run tick %d (%d into the run)%s until %s %s is open; in the run it opened at %d\n", hold.m_tick,
			                hold.m_tick - demo.m_run_start, hold.m_step ? " before its portal shot or press" : "", demos::gate_kind_name( hold.m_gate.m_kind ), hold.m_gate.m_name,
			                hold.m_gate.m_open );
		}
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

		console_detail( "[p2sr] recorded_partner: the session goes on to %s\n", event.m_map );
		partner.arm_map( event.m_map );
	}

	// the level's start is the timeline's: the run's start in the demo. the
	// player takes the other robot (a map load gives the first one back).
	void RecordedPartner::on_level_start( void* context, const level_start_event_t& event ) {
		auto& partner = *static_cast< RecordedPartner* >( context );
		if( !partner.armed( ) || !event.m_map || std::strcmp( event.m_map, partner.m_map ) != 0 )
			return;

		partner.m_session_started = true;
		partner.m_end_said        = false;
		partner.m_cued            = nullptr;
		if( partner.m_robot == robot_t::blue )
			partner.m_sources.m_run( partner.m_sources.m_context, "p2sr_switch_robot" );
		if( !partner.m_replay.start( event.m_tick ) ) {
			partner.say( "The partner's controls can't be taken over in this game, so there is no recorded partner" );
			partner.stop( );
			return;
		}
		partner.name_partner( );
	}

	// the run's time is ours: it starts where our timer starts (#916).
	void RecordedPartner::on_timer_start( void* context, const cm_timer_start_event_t& event ) {
		auto& partner = *static_cast< RecordedPartner* >( context );
		if( partner.armed( ) )
			partner.m_replay.timer_started( event.m_tick );
	}

	void RecordedPartner::on_mode( void* context, const mode_changed_event_t& event ) {
		auto& partner = *static_cast< RecordedPartner* >( context );
		if( event.m_mode != run_mode_t::practice )
			partner.stop( );
	}

	void RecordedPartner::on_frame( void* context, const frame_event_t& event ) {
		auto& partner = *static_cast< RecordedPartner* >( context );
		if( partner.m_session && event.m_state )
			partner.frame( *event.m_state, event.m_frame_time );
	}

	// the chamber is done: how long the partner waited for the player and
	// how often it was moved back to its run, when it was, if its run's end
	// didn't say so already (the run's demo goes on a little past the
	// finish).
	void RecordedPartner::on_timer_stop( void* context, const cm_timer_stop_event_t& event ) {
		auto& partner = *static_cast< RecordedPartner* >( context );
		if( partner.armed( ) && event.m_finished && !partner.m_end_said && ( partner.m_replay.waited( ) > 0 || partner.m_replay.run_pull_backs( ) > 0 ) )
			partner.say_end( "The run is done" );
	}

	void RecordedPartner::say_end( const char* first ) {
		const std::int32_t  waited = m_replay.waited( );
		const std::uint32_t pulled = m_replay.run_pull_backs( );
		if( m_end_said || ( waited <= 0 && pulled == 0 ) ) {
			say( first );
			return;
		}
		m_end_said = true;
		char        time[ 32 ];
		char        text[ 160 ];
		std::size_t at = static_cast< std::size_t >( std::snprintf( text, sizeof( text ), "%s. The recorded partner", first ) );
		if( waited > 0 && at < sizeof( text ) ) {
			display::format_time( waited, time, sizeof( time ) );
			at += static_cast< std::size_t >( std::snprintf( text + at, sizeof( text ) - at, " waited %s for you%s", time, pulled > 0 ? " and" : "" ) );
		}
		if( pulled > 0 && at < sizeof( text ) )
			std::snprintf( text + at, sizeof( text ) - at, " was moved back to its run %u time%s", pulled, pulled == 1 ? "" : "s" );
		say( text );
	}

	bool RecordedPartner::test_hold( std::int32_t into, std::int32_t ticks ) {
		if( !armed( ) || !m_replay.ready( ) || into < 0 || ticks <= 0 ) {
			console_print( "[p2sr] recorded_partner: can't wait %d ticks at %d into its run: no partner's demo in play\n", ticks, into );
			return false;
		}
		const std::int32_t tick = m_replay.demo( ).m_run_start + into;
		m_replay.hold( tick, ticks );
		console_print( "[p2sr] recorded_partner: waits %d ticks at run tick %d (%d into the run), for a test\n", ticks, tick, into );
		return true;
	}

	// a gate the partner waits for opened in our game, or one of its run's
	// outcomes happened there (#1004).
	void RecordedPartner::on_input( void* context, const entity_input_event_t& event ) {
		auto& partner = *static_cast< RecordedPartner* >( context );
		if( !partner.armed( ) || !event.m_target_name || !event.m_class_name || !event.m_input_name )
			return;
		const char* parameter = event.m_parameter ? event.m_parameter : "";
		partner.m_replay.gate_opened( event.m_target_name, event.m_class_name, event.m_input_name, event.m_tick, parameter );
		partner.m_replay.heard( event.m_target_name, event.m_input_name, parameter, event.m_tick );
	}

	// where the partner's portals land, to compare with the run's; the
	// player's open the portal gates it waits for (#965).
	void RecordedPartner::on_portal( void* context, const portal_placed_event_t& event ) {
		auto& partner = *static_cast< RecordedPartner* >( context );
		if( partner.armed( ) )
			partner.m_replay.portal( event );
	}

	// the menu ends a session once a level of it started (a start from a
	// map passes the menu before its own load). once per server tick the
	// partner follows its run: a big pull-back is shown, at most every
	// cue_ticks, a skip ahead (#967) and the run's end are said.
	void RecordedPartner::frame( const game_state_t& state, float frame_time ) {
		if( m_session_started && !state.m_map[ 0 ] && !state.m_loading ) {
			console_detail( "[p2sr] recorded_partner: the session ended at the menu\n" );
			stop( );
			m_left_to_menu = true;
			return;
		}
		if( m_fetching )
			fetch( );
		if( m_replay.done( ) )
			take_loaded( );
		if( !armed( ) )
			return;

		if( m_sources.m_timer_ticks )
			m_replay.timer_ticks( state.m_tick, m_sources.m_timer_ticks( m_sources.m_context ) );
		const Config& config = *m_sources.m_config;
		// Wait for me turned on or off while it plays: the holds go, or come
		// back for what is still ahead.
		if( m_replay.ready( ) && config.toggle( m_wait_setting ) != m_waits ) {
			m_replay.clear_holds( );
			hold_at_gates( );
		}
		m_replay.watch( state.m_player );
		m_replay.set_skip( config.toggle( m_skip_setting ) );
		const follow_t did = m_replay.follow( state.m_tick, state.m_partner, config.integer( m_reach_setting ), config.toggle( m_pings_setting ) );
		check_view( state, m_replay.view( state.m_tick, frame_time ) );
		cue_wait( );
		if( did == follow_t::ended ) {
			say_end( "The recorded partner's run has ended" );
			report_view( );
		} else if( did == follow_t::skipped )
			say( "Partner skipped ahead to you" );
		else if( did == follow_t::pulled_back && m_replay.pulled_by( ) >= big_pull_back && m_sources.m_toast && config.toggle( m_cue_setting ) &&
		         ( m_last_cue == 0 || state.m_tick - m_last_cue >= cue_ticks ) ) {
			m_last_cue = state.m_tick;
			m_sources.m_toast( m_sources.m_context, "Partner moved back to its run" );
		}
	}

	// test mode (#931), once a server tick while the run plays: the
	// partner's view on the server (its newest command's) and as the server
	// sent it, against the run's at the partner's tick; the client's own
	// view of it against the run's where the client draws it.
	void RecordedPartner::check_view( const game_state_t& state, double drawn ) {
		if( !m_sources.m_client_view || drawn < 0.0 || state.m_tick == m_view_checked )
			return;
		m_view_checked                 = state.m_tick;
		const replay_demo_t& demo      = m_replay.demo( );
		const std::int32_t   player    = slot( );
		const double         player_at = static_cast< double >( m_replay.player_tick( state.m_tick ) );
		vector_t             angles{ };
		if( state.m_partner.m_known )
			recorded_partner::check_view( m_views[ 0 ], demo, state.m_partner.m_angles, player_at );
		if( m_sources.m_client_view( m_sources.m_context, player, angles ) )
			recorded_partner::check_view( m_views[ 1 ], demo, angles, drawn );
		if( m_sources.m_sent_eye_angles && m_sources.m_sent_eye_angles( m_sources.m_context, player, angles ) )
			recorded_partner::check_view( m_views[ 2 ], demo, angles, player_at );
	}

	// the checks' lines, once.
	void RecordedPartner::report_view( ) {
		if( m_view_checked < 0 )
			return;
		print_view_check( "recorded_partner", "its view on the server", m_views[ 0 ] );
		print_view_check( "recorded_partner", "the client's view of it", m_views[ 1 ] );
		print_view_check( "recorded_partner", "the eye angles the server sent for it", m_views[ 2 ] );
		m_view_checked = -1;
		for( view_check_t& check : m_views )
			check = view_check_t{ };
	}
}
